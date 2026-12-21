#include "asset_file_system.h"

#include <SDL3/SDL_system.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <jni.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdio>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <roo/exception.h>
#include <roo/io/file_system.h>
#include <roo/io/read_stream.h>

namespace Pixils::Android
{
  namespace
  {
    void check_jni(JNIEnv* env, const char* message)
    {
      if (env->ExceptionCheck())
      {
        env->ExceptionClear();
        throw Roo::IOException(message);
      }
    }

    class Assets
    {
     public:
      Assets(JNIEnv* env, jobject manager)
      {
        if (env->GetJavaVM(&vm) != JNI_OK)
        {
          throw Roo::IOException("Could not access Android Java VM.");
        }
        java_manager = env->NewGlobalRef(manager);
        if (!java_manager)
        {
          throw Roo::IOException("Could not retain Android asset manager.");
        }
        native_manager = AAssetManager_fromJava(env, java_manager);
        if (!native_manager)
        {
          env->DeleteGlobalRef(java_manager);
          throw Roo::IOException("Could not open Android asset manager.");
        }
        jclass type = env->GetObjectClass(java_manager);
        list_method = type ? env->GetMethodID(type, "list", "(Ljava/lang/String;)[Ljava/lang/String;")
                           : nullptr;
        if (type) env->DeleteLocalRef(type);
        if (!list_method)
        {
          env->ExceptionClear();
          env->DeleteGlobalRef(java_manager);
          throw Roo::IOException("Could not access Android asset directory listing.");
        }
      }

      ~Assets()
      {
        JNIEnv* env = nullptr;
        bool attached = false;
        if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
        {
          if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
          attached = true;
        }
        env->DeleteGlobalRef(java_manager);
        if (attached) vm->DetachCurrentThread();
      }

      AAssetManager* native() const { return native_manager; }

      std::vector<std::string> list(const std::string& path) const
      {
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!env) throw Roo::IOException("Could not access Android JNI environment.");
        jstring name = env->NewStringUTF(path.c_str());
        if (!name)
        {
          check_jni(env, "Could not encode Android asset path.");
          throw Roo::IOException("Could not encode Android asset path.");
        }
        auto items = static_cast<jobjectArray>(env->CallObjectMethod(java_manager, list_method,
                                                                      name));
        env->DeleteLocalRef(name);
        check_jni(env, "Could not list Android assets.");
        std::vector<std::string> result;
        if (!items) return result;
        const jsize count = env->GetArrayLength(items);
        result.reserve(static_cast<std::size_t>(count));
        for (jsize index = 0; index < count; ++index)
        {
          auto item = static_cast<jstring>(env->GetObjectArrayElement(items, index));
          const char* chars = env->GetStringUTFChars(item, nullptr);
          if (!chars)
          {
            env->DeleteLocalRef(item);
            env->DeleteLocalRef(items);
            check_jni(env, "Could not decode Android asset name.");
            throw Roo::IOException("Could not decode Android asset name.");
          }
          result.emplace_back(chars);
          env->ReleaseStringUTFChars(item, chars);
          env->DeleteLocalRef(item);
        }
        env->DeleteLocalRef(items);
        return result;
      }

     private:
      JavaVM* vm = nullptr;
      jobject java_manager = nullptr;
      AAssetManager* native_manager = nullptr;
      jmethodID list_method = nullptr;
    };

    class AssetReadStream : public Roo::ReadStream
    {
     public:
      AssetReadStream(std::shared_ptr<Assets> assets, AAsset* asset)
        : assets(std::move(assets)), asset(asset)
      {
      }

      ~AssetReadStream() override { AAsset_close(asset); }

      std::size_t read(std::span<std::byte> buffer) override
      {
        const auto count = std::min(buffer.size(), static_cast<std::size_t>(INT_MAX));
        const int result = AAsset_read(asset, buffer.data(), count);
        if (result < 0) throw Roo::IOException("Could not read Android asset.");
        return static_cast<std::size_t>(result);
      }

      std::optional<std::uint64_t> seek(std::int64_t offset,
                                        Roo::SeekOrigin origin) override
      {
        const int whence = origin == Roo::SeekOrigin::START ? SEEK_SET
                         : origin == Roo::SeekOrigin::CURRENT ? SEEK_CUR
                                                               : SEEK_END;
        const auto position = AAsset_seek64(asset, offset, whence);
        if (position < 0) return std::nullopt;
        return static_cast<std::uint64_t>(position);
      }

      std::optional<std::uint64_t> size() const override
      {
        return static_cast<std::uint64_t>(AAsset_getLength64(asset));
      }

     private:
      std::shared_ptr<Assets> assets;
      AAsset* asset;
    };

    class AssetFileSystem : public Roo::FileSystem
    {
     public:
      explicit AssetFileSystem(std::shared_ptr<Assets> assets) : assets(std::move(assets)) {}

      const std::string read(const std::string& path) override
      {
        auto stream = open_read(path);
        std::string result;
        std::array<std::byte, 8192> chunk{};
        while (const auto count = stream->read(chunk))
        {
          result.append(reinterpret_cast<const char*>(chunk.data()), count);
        }
        return result;
      }

      std::unique_ptr<Roo::ReadStream> open_read(const std::string& path) override
      {
        AAsset* asset = AAssetManager_open(assets->native(), path.c_str(), AASSET_MODE_RANDOM);
        if (!asset) throw Roo::IOException("Android asset is missing: '" + path + "'");
        return std::make_unique<AssetReadStream>(assets, asset);
      }

      Roo::FileSystemStat stat(const std::string& path) override
      {
        if (path.empty() || path == ".")
        {
          return Roo::FileSystemStat{true, Roo::FileSystemEntryType::DIRECTORY};
        }
        AAsset* asset = AAssetManager_open(assets->native(), path.c_str(), AASSET_MODE_UNKNOWN);
        if (asset)
        {
          const auto size = static_cast<std::uintmax_t>(AAsset_getLength64(asset));
          AAsset_close(asset);
          return Roo::FileSystemStat{true, Roo::FileSystemEntryType::FILE, size};
        }
        if (!assets->list(path).empty())
        {
          return Roo::FileSystemStat{true, Roo::FileSystemEntryType::DIRECTORY};
        }
        return {};
      }

      std::vector<Roo::DirectoryEntry> list_directory(const std::string& path) override
      {
        const std::string directory = path == "." ? "" : path;
        auto names = assets->list(directory);
        if (names.empty() && !stat(directory).exists)
        {
          throw Roo::IOException("Android asset directory is missing: '" + path + "'");
        }
        std::vector<Roo::DirectoryEntry> result;
        result.reserve(names.size());
        for (const auto& name : names)
        {
          const std::string child = directory.empty() ? name : directory + "/" + name;
          const auto entry = stat(child);
          result.push_back({name, child, entry.type, name.starts_with('.'), false});
        }
        return result;
      }

      bool is_symlink(const std::string&) override { return false; }

      std::string absolute_path(const std::string& path) override
      {
        throw Roo::IOException("Android asset has no physical path: '" + path + "'");
      }

     private:
      std::shared_ptr<Assets> assets;
    };
  } // namespace

  std::function<std::unique_ptr<Roo::FileSystem>()> asset_file_system_factory()
  {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity)
    {
      throw Roo::IOException("Could not access Android activity.");
    }
    jclass type = env->GetObjectClass(activity);
    jmethodID get_assets = type ? env->GetMethodID(type, "getAssets",
                                     "()Landroid/content/res/AssetManager;") : nullptr;
    if (type) env->DeleteLocalRef(type);
    if (!get_assets)
    {
      env->DeleteLocalRef(activity);
      env->ExceptionClear();
      throw Roo::IOException("Could not access Android activity assets.");
    }
    jobject manager = env->CallObjectMethod(activity, get_assets);
    env->DeleteLocalRef(activity);
    check_jni(env, "Could not acquire Android asset manager.");
    if (!manager) throw Roo::IOException("Android asset manager is unavailable.");
    std::shared_ptr<Assets> assets;
    try
    {
      assets = std::make_shared<Assets>(env, manager);
    }
    catch (...)
    {
      env->DeleteLocalRef(manager);
      throw;
    }
    env->DeleteLocalRef(manager);
    return [assets]() { return std::make_unique<AssetFileSystem>(assets); };
  }
} // namespace Pixils::Android
