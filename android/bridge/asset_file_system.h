#ifndef PIXILS_ANDROID_ASSET_FILE_SYSTEM_H
#define PIXILS_ANDROID_ASSET_FILE_SYSTEM_H

#include <functional>
#include <memory>

namespace Roo
{
  class FileSystem;
}

namespace Pixils::Android
{
  /** Create filesystems backed by the current Android application's APK assets. */
  std::function<std::unique_ptr<Roo::FileSystem>()> asset_file_system_factory();
}

#endif
