#ifndef PIXILS__IO__SDL_READ_STREAM_H
#define PIXILS__IO__SDL_READ_STREAM_H

#include <memory>

struct SDL_IOStream;
namespace Roo
{
  class ReadStream;
}

namespace Pixils::IO
{
  /** Transfer an owned Roo read stream to an SDL IO stream. */
  SDL_IOStream* open_sdl_read_stream(std::unique_ptr<Roo::ReadStream> stream);
} // namespace Pixils::IO

#endif
