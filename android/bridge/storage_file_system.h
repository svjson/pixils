#ifndef PIXILS_ANDROID_STORAGE_FILE_SYSTEM_H
#define PIXILS_ANDROID_STORAGE_FILE_SYSTEM_H

#include <functional>
#include <memory>

namespace Roo
{
  class FileSystem;
}

namespace Pixils::Android
{
  /** Create filesystems rooted in the current application's private storage. */
  std::function<std::unique_ptr<Roo::FileSystem>()> storage_file_system_factory();
}

#endif
