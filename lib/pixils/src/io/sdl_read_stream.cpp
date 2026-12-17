#include <pixils/io/sdl_read_stream.h>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_iostream.h>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <roo/io/read_stream.h>
#include <span>

namespace Pixils::IO
{
  namespace
  {
    Sint64 SDLCALL stream_size(void* userdata)
    {
      try
      {
        const auto size = static_cast<Roo::ReadStream*>(userdata)->size();
        if (!size) return -1;
        if (*size > static_cast<std::uint64_t>(std::numeric_limits<Sint64>::max()))
        {
          SDL_SetError("Read stream size exceeds SDL range");
          return -1;
        }
        return static_cast<Sint64>(*size);
      }
      catch (const std::exception& e)
      {
        SDL_SetError("%s", e.what());
        return -1;
      }
    }

    Sint64 SDLCALL stream_seek(void* userdata, Sint64 offset, SDL_IOWhence whence)
    {
      try
      {
        const auto origin = whence == SDL_IO_SEEK_SET   ? Roo::SeekOrigin::START
                            : whence == SDL_IO_SEEK_CUR ? Roo::SeekOrigin::CURRENT
                                                        : Roo::SeekOrigin::END;
        const auto position = static_cast<Roo::ReadStream*>(userdata)->seek(offset, origin);
        if (!position)
        {
          SDL_SetError("Read stream does not support seeking");
          return -1;
        }
        if (*position > static_cast<std::uint64_t>(std::numeric_limits<Sint64>::max()))
        {
          SDL_SetError("Read stream position exceeds SDL range");
          return -1;
        }
        return static_cast<Sint64>(*position);
      }
      catch (const std::exception& e)
      {
        SDL_SetError("%s", e.what());
        return -1;
      }
    }

    size_t SDLCALL stream_read(void* userdata, void* ptr, size_t size, SDL_IOStatus* status)
    {
      try
      {
        const auto count = static_cast<Roo::ReadStream*>(userdata)->read(
          std::span<std::byte>(static_cast<std::byte*>(ptr), size));
        *status = count == 0 ? SDL_IO_STATUS_EOF : SDL_IO_STATUS_READY;
        return count;
      }
      catch (const std::exception& e)
      {
        SDL_SetError("%s", e.what());
        *status = SDL_IO_STATUS_ERROR;
        return 0;
      }
    }

    bool SDLCALL stream_close(void* userdata)
    {
      delete static_cast<Roo::ReadStream*>(userdata);
      return true;
    }
  } // namespace

  SDL_IOStream* open_sdl_read_stream(std::unique_ptr<Roo::ReadStream> stream)
  {
    SDL_IOStreamInterface interface;
    SDL_INIT_INTERFACE(&interface);
    interface.size = stream_size;
    interface.seek = stream_seek;
    interface.read = stream_read;
    interface.close = stream_close;

    SDL_IOStream* io = SDL_OpenIO(&interface, stream.get());
    if (io) stream.release();
    return io;
  }
} // namespace Pixils::IO
