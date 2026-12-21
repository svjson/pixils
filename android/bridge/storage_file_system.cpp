#include "storage_file_system.h"

#include <SDL3/SDL_system.h>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include <roo/exception.h>
#include <roo/io/dir_root_file_system.h>

namespace Pixils::Android
{
  namespace
  {
    class StorageFileSystem : public Roo::DirRootFileSystem
    {
     public:
      StorageFileSystem(std::string files, std::string cache)
        : Roo::DirRootFileSystem(files), files(std::move(files)), cache(std::move(cache))
      {
      }

      std::string current_directory() override { return files; }
      std::string home_directory() override { return files; }
      std::string tmp_dir() override { return cache; }

     private:
      std::string files;
      std::string cache;
    };
  } // namespace

  std::function<std::unique_ptr<Roo::FileSystem>()> storage_file_system_factory()
  {
    const char* files_path = SDL_GetAndroidInternalStoragePath();
    const char* cache_path = SDL_GetAndroidCachePath();
    if (!files_path)
    {
      throw Roo::IOException("Android application storage is unavailable.");
    }
    const std::string files = std::filesystem::path(files_path).lexically_normal().string();
    const std::string cache = cache_path
      ? std::filesystem::path(cache_path).lexically_normal().string()
      : (std::filesystem::path(files) / "cache").string();
    return [files, cache]() { return std::make_unique<StorageFileSystem>(files, cache); };
  }
} // namespace Pixils::Android
