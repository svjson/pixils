#ifndef PIXILS_TEST__PREPARED_RESOURCE_FILE_SYSTEM_H
#define PIXILS_TEST__PREPARED_RESOURCE_FILE_SYSTEM_H

#include <memory>
#include <roo/io/dir_root_file_system.h>
#include <roo/io/embedded_file_system.h>
#include <sdl3_mock/mock_resources.h>
#include <span>
#include <string>

/** Serve SDL mock resource names through Roo's binary stream API. */
class PreparedResourceFileSystem final : public Roo::DirRootFileSystem
{
 public:
  PreparedResourceFileSystem()
    : Roo::DirRootFileSystem(".")
  {
  }

  std::unique_ptr<Roo::ReadStream> open_read(const std::string& path) override
  {
    std::string name = path;
    if (!prepared(name)) name = "./" + path;
    if (!prepared(name)) return Roo::DirRootFileSystem::open_read(path);

    const Roo::EmbeddedFile file{name, name};
    Roo::EmbeddedFileSystem fs(std::span(&file, 1));
    return fs.open_read(name);
  }

 private:
  static bool prepared(const std::string& name)
  {
    return SDL3Mock::prepared_surfaces.count(name) ||
           SDL3Mock::prepared_wave_audio.count(name);
  }
};

#endif
