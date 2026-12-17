
#include "pixils/asset/loader.h"
#include <pixils/io/sdl_read_stream.h>

#include <pixils/runtime/mode.h>
#include <pixils/sdl_render.h>

#include <SDL3_image/SDL_image.h>
#include <SDL3_mixer/SDL_mixer.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>
#include <filesystem>
#include <optional>
#include <roo/exception.h>
#include <roo/io/file_system.h>

namespace Pixils::Asset
{
  namespace
  {
    std::string resolve_asset_path(const std::string& base_path,
                                   const std::string& file_name)
    {
      return (std::filesystem::path(base_path) / file_name).string();
    }

    SDL_Surface* apply_transparency_color(SDL_Surface* surface,
                                          const std::optional<Color>& transparency_color)
    {
      if (!surface || !transparency_color) return surface;

      SDL_Surface* rgba_surface = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
      if (!rgba_surface)
      {
        const Color& color = *transparency_color;
        const SDL_PixelFormatDetails* format = SDL_GetPixelFormatDetails(surface->format);
        if (!format) return surface;

        Uint32 color_key = SDL_MapRGB(format, nullptr, color.r, color.g, color.b);
        SDL_SetSurfaceColorKey(surface, true, color_key);
        return surface;
      }

      SDL_DestroySurface(surface);

      const Color& color = *transparency_color;
      const SDL_PixelFormatDetails* format =
        SDL_GetPixelFormatDetails(rgba_surface->format);
      if (!format || !rgba_surface->pixels) return rgba_surface;
      if (!SDL_LockSurface(rgba_surface)) return rgba_surface;

      auto* pixels = static_cast<Uint32*>(rgba_surface->pixels);
      const int stride = rgba_surface->pitch / static_cast<int>(sizeof(Uint32));

      for (int y = 0; y < rgba_surface->h; y++)
      {
        for (int x = 0; x < rgba_surface->w; x++)
        {
          Uint32& pixel = pixels[(y * stride) + x];
          Uint8 r, g, b;
          SDL_GetRGBA(pixel, format, nullptr, &r, &g, &b, nullptr);
          if (r == color.r && g == color.g && b == color.b)
          {
            pixel = SDL_MapRGBA(format, nullptr, r, g, b, 0);
          }
        }
      }

      SDL_UnlockSurface(rgba_surface);
      return rgba_surface;
    }
  } // namespace

  Loader::Loader(RenderContext& ctx,
                 std::string base_path,
                 Roo::FileSystem* file_system)
    : ctx(ctx)
    , base_path(std::move(base_path))
    , file_system(file_system)
  {
  }

  void Loader::use_file_system(Roo::FileSystem& selected)
  {
    file_system = &selected;
  }

  void Loader::load_image_asset(Bundle& bundle,
                                const Runtime::ImageDependency& dependency)
  {
    SDL_Texture* texture = nullptr;
    std::string resolved = resolve_asset_path(base_path, dependency.file_name);
    SDL_Surface* img_surface = nullptr;
    if (file_system)
    {
      try
      {
        if (SDL_IOStream* io = IO::open_sdl_read_stream(file_system->open_read(resolved)))
        {
          img_surface = IMG_Load_IO(io, true);
        }
      }
      catch (const Roo::IOException&)
      {
      }
    }
    if (img_surface)
    {
      img_surface = apply_transparency_color(img_surface, dependency.transparency_color);
      texture = create_texture(img_surface);
      bundle.image_sources.emplace(dependency.resource_id, img_surface);
    }
    else
    {
      texture = create_texture_nearest(ctx.renderer,
                                       SDL_PIXELFORMAT_RGBA8888,
                                       SDL_TEXTUREACCESS_STATIC,
                                       16,
                                       16);
    }

    bundle.images.emplace(dependency.resource_id, texture);
  }

  Bundle Loader::load_bundle_assets(const Runtime::ResourceDependencies& deps)
  {
    Bundle bundle;

    for (auto& img_dep : deps.images)
    {
      load_image_asset(bundle, img_dep);
    }

    for (auto& sound_dep : deps.sounds)
    {
      bundle.sounds.emplace(sound_dep.resource_id,
                            load_sound_from_file(sound_dep.file_name));
    }

    for (auto& music_dep : deps.music)
    {
      bundle.music.emplace(music_dep.resource_id,
                           load_music_from_file(music_dep.file_name));
    }

    for (auto& font_dep : deps.fonts)
    {
      bundle.fonts.emplace(font_dep.resource_id,
                           resolve_asset_path(base_path, font_dep.file_name));
    }

    return bundle;
  }

  SDL_Texture* Loader::create_texture(SDL_Surface* surface)
  {
    if (!surface) return nullptr;

    SDL_Texture* texture = create_texture_from_surface_nearest(ctx.renderer, surface);
    if (texture) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    return texture;
  }

  SDL_Surface* Loader::load_surface_from_memory(const unsigned char* data, std::size_t size)
  {
    SDL_IOStream* rw = SDL_IOFromConstMem(data, size);
    if (!rw) return nullptr;

    return IMG_Load_IO(rw, true);
  }

  SDL_Texture* Loader::load_texture_from_memory(const unsigned char* data, std::size_t size)
  {
    SDL_Surface* surface = load_surface_from_memory(data, size);
    if (!surface) return nullptr;

    SDL_Texture* texture = create_texture(surface);
    SDL_DestroySurface(surface);
    return texture;
  }

  MIX_Audio* Loader::load_sound_from_file(const std::string& file_name)
  {
    if (!ctx.audio_mixer) return nullptr;
    std::string resolved = resolve_asset_path(base_path, file_name);
    if (!file_system) return nullptr;
    try
    {
      SDL_IOStream* io = IO::open_sdl_read_stream(file_system->open_read(resolved));
      return io ? MIX_LoadAudio_IO(ctx.audio_mixer, io, true, true) : nullptr;
    }
    catch (const Roo::IOException&)
    {
      return nullptr;
    }
  }

  MIX_Audio* Loader::load_music_from_file(const std::string& file_name)
  {
    if (!ctx.audio_mixer) return nullptr;
    std::string resolved = resolve_asset_path(base_path, file_name);
    if (!file_system) return nullptr;
    try
    {
      SDL_IOStream* io = IO::open_sdl_read_stream(file_system->open_read(resolved));
      return io ? MIX_LoadAudio_IO(ctx.audio_mixer, io, false, true) : nullptr;
    }
    catch (const Roo::IOException&)
    {
      return nullptr;
    }
  }
} // namespace Pixils::Asset
