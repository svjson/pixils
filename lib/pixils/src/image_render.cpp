#include <pixils/context.h>
#include <pixils/image_render.h>
#include <pixils/sdl_render.h>

#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <stdexcept>

namespace Pixils
{
  namespace
  {
    constexpr double RADIANS_TO_DEGREES = 180.0 / std::numbers::pi;

    struct TargetGuard
    {
      RenderContext& rc;
      SDL_Texture* previous;
      std::optional<Rect> clip;

      TargetGuard(RenderContext& context, SDL_Texture* target)
        : rc(context)
        , previous(context.current_render_target)
        , clip(context.current_clip_rect)
      {
        rc.set_render_target(target);
        rc.set_clip_rect(std::nullopt);
      }

      ~TargetGuard()
      {
        rc.set_render_target(previous);
        rc.set_clip_rect(clip);
      }
    };

    struct TextureStateGuard
    {
      SDL_Texture* texture;
      std::optional<SDL_ScaleMode> previous_sampling = std::nullopt;

      explicit TextureStateGuard(SDL_Texture* value,
                                 std::optional<SDL_ScaleMode> sampling = std::nullopt)
        : texture(value)
      {
        if (texture && sampling)
        {
          SDL_ScaleMode previous;
          if (!SDL_GetTextureScaleMode(texture, &previous) ||
              !SDL_SetTextureScaleMode(texture, *sampling))
          {
            throw std::runtime_error("Failed to set image sampling");
          }
          previous_sampling = previous;
        }
      }

      ~TextureStateGuard()
      {
        if (texture)
        {
          if (previous_sampling) SDL_SetTextureScaleMode(texture, *previous_sampling);
          SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
          SDL_SetTextureAlphaMod(texture, 255);
          SDL_SetTextureColorMod(texture, 255, 255, 255);
        }
      }
    };

    Rect intersection(Rect left, Rect right)
    {
      const int x = std::max(left.x, right.x);
      const int y = std::max(left.y, right.y);
      const int far_x = std::min(left.x + left.w, right.x + right.w);
      const int far_y = std::min(left.y + left.h, right.y + right.h);
      return Rect{x, y, std::max(0, far_x - x), std::max(0, far_y - y)};
    }

    Rect translated(Rect rect, int x, int y)
    {
      rect.x += x;
      rect.y += y;
      return rect;
    }

    SDL_Rect translated(SDL_Rect rect, int x, int y)
    {
      rect.x += x;
      rect.y += y;
      return rect;
    }

    int repeat_start(int anchor, int size, int minimum)
    {
      if (size <= 0) return anchor;
      const double steps =
        std::floor(static_cast<double>(minimum - anchor) / static_cast<double>(size));
      return anchor + static_cast<int>(steps) * size;
    }

    void draw_copy(SDL_Renderer* renderer,
                   SDL_Texture* texture,
                   const SDL_Rect* source,
                   const SDL_Rect& dest,
                   float rotation,
                   SDL_FlipMode flip)
    {
      if (rotation == 0.0f && flip == SDL_FLIP_NONE)
      {
        render_texture(renderer, texture, source, &dest);
      }
      else
      {
        render_texture_rotated(renderer,
                               texture,
                               source,
                               &dest,
                               static_cast<double>(rotation) * RADIANS_TO_DEGREES,
                               nullptr,
                               flip);
      }
    }

    void draw_tiles(SDL_Renderer* renderer,
                    SDL_Texture* texture,
                    const SDL_Rect* source,
                    const SDL_Rect& target,
                    const Rect& bounds,
                    bool repeat_x,
                    bool repeat_y,
                    float rotation,
                    SDL_FlipMode flip)
    {
      if (!texture || target.w <= 0 || target.h <= 0) return;

      const int start_x = repeat_x ? repeat_start(target.x, target.w, bounds.x) : target.x;
      const int start_y = repeat_y ? repeat_start(target.y, target.h, bounds.y) : target.y;
      const int end_x = repeat_x ? bounds.x + bounds.w : target.x + 1;
      const int end_y = repeat_y ? bounds.y + bounds.h : target.y + 1;

      for (int y = start_y; y < end_y; y += target.h)
      {
        for (int x = start_x; x < end_x; x += target.w)
        {
          draw_copy(renderer,
                    texture,
                    source,
                    SDL_Rect{x, y, target.w, target.h},
                    rotation,
                    flip);
        }
      }
    }

    SDL_BlendMode alpha_blend(ImageMaskPolarity polarity)
    {
      const SDL_BlendFactor factor = polarity == ImageMaskPolarity::KEEP
                                       ? SDL_BLENDFACTOR_SRC_ALPHA
                                       : SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
      return SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO,
                                        SDL_BLENDFACTOR_ONE,
                                        SDL_BLENDOPERATION_ADD,
                                        SDL_BLENDFACTOR_ZERO,
                                        factor,
                                        SDL_BLENDOPERATION_ADD);
    }

    Rect rotated_bounds(const ImageDrawSpec& spec)
    {
      if (spec.repeat_x || spec.repeat_y || spec.rotation == 0.0f) return spec.bounds;
      const double c = std::abs(std::cos(spec.rotation));
      const double s = std::abs(std::sin(spec.rotation));
      const int width = static_cast<int>(std::ceil(spec.dest.w * c + spec.dest.h * s));
      const int height = static_cast<int>(std::ceil(spec.dest.w * s + spec.dest.h * c));
      return Rect{spec.dest.x + (spec.dest.w - width) / 2,
                  spec.dest.y + (spec.dest.h - height) / 2,
                  width,
                  height};
    }

    Rect visible_bounds(RenderContext& rc, const ImageDrawSpec& spec)
    {
      Rect visible = rotated_bounds(spec);
      if (spec.entry_clip) visible = intersection(visible, *spec.entry_clip);
      if (rc.current_clip_rect) visible = intersection(visible, *rc.current_clip_rect);
      if (rc.current_render_target)
      {
        int width = 0;
        int height = 0;
        get_texture_size(rc.current_render_target, &width, &height);
        visible = intersection(visible, Rect{0, 0, width, height});
      }
      else if (rc.buffer_dim.w > 0 && rc.buffer_dim.h > 0)
      {
        visible = intersection(visible, Rect{0, 0, rc.buffer_dim.w, rc.buffer_dim.h});
      }
      return visible;
    }

    using TexturePtr = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
    using SurfacePtr = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;

    TexturePtr make_target(RenderContext& rc, int width, int height)
    {
      TexturePtr texture(create_texture_nearest(rc.renderer,
                                                SDL_PIXELFORMAT_RGBA8888,
                                                SDL_TEXTUREACCESS_TARGET,
                                                width,
                                                height),
                         SDL_DestroyTexture);
      if (!texture) throw std::runtime_error("Failed to create image mask target");
      SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND);
      return texture;
    }

    void clear_target(RenderContext& rc)
    {
      Uint8 red = 255;
      Uint8 green = 255;
      Uint8 blue = 255;
      Uint8 alpha = 255;
      SDL_GetRenderDrawColor(rc.renderer, &red, &green, &blue, &alpha);
      SDL_SetRenderDrawColor(rc.renderer, 0, 0, 0, 0);
      SDL_RenderClear(rc.renderer);
      SDL_SetRenderDrawColor(rc.renderer, red, green, blue, alpha);
    }

    void draw_mask_coverage(RenderContext& rc,
                            const ImageMaskSpec& mask,
                            const Rect& area,
                            int origin_x,
                            int origin_y)
    {
      if (!mask.texture) return;
      TextureStateGuard state(mask.texture);
      SDL_SetTextureBlendMode(mask.texture, SDL_BLENDMODE_NONE);
      SDL_SetTextureAlphaMod(mask.texture, mask.alpha);
      const SDL_Rect* source = mask.source ? &*mask.source : nullptr;
      const SDL_Rect target = translated(mask.target, -origin_x, -origin_y);
      const Rect translated_area = translated(area, -origin_x, -origin_y);
      if (mask.clip)
      {
        const Rect clip =
          intersection(translated_area, translated(*mask.clip, -origin_x, -origin_y));
        rc.set_clip_rect(clip);
      }
      draw_tiles(rc.renderer,
                 mask.texture,
                 source,
                 target,
                 translated_area,
                 mask.repeat_x,
                 mask.repeat_y,
                 mask.rotation,
                 mask.flip);
      if (mask.clip) rc.set_clip_rect(std::nullopt);
    }

    TexturePtr software_mask(RenderContext& rc,
                             SDL_Texture* pattern,
                             SDL_Texture* coverage,
                             ImageMaskPolarity polarity)
    {
      SurfacePtr content(nullptr, SDL_DestroySurface);
      SurfacePtr mask(nullptr, SDL_DestroySurface);
      {
        TargetGuard target(rc, pattern);
        content.reset(SDL_RenderReadPixels(rc.renderer, nullptr));
      }
      {
        TargetGuard target(rc, coverage);
        mask.reset(SDL_RenderReadPixels(rc.renderer, nullptr));
      }
      if (!content || !mask)
      {
        throw std::runtime_error("Renderer cannot read image mask targets");
      }
      SurfacePtr rgba(SDL_ConvertSurface(content.get(), SDL_PIXELFORMAT_RGBA32),
                      SDL_DestroySurface);
      SurfacePtr mask_rgba(SDL_ConvertSurface(mask.get(), SDL_PIXELFORMAT_RGBA32),
                           SDL_DestroySurface);
      if (!rgba || !mask_rgba)
      {
        throw std::runtime_error("Renderer cannot convert image mask targets");
      }

      for (int y = 0; y < rgba->h; ++y)
      {
        auto* pixels = static_cast<std::uint8_t*>(rgba->pixels) + y * rgba->pitch;
        const auto* mask_pixels =
          static_cast<const std::uint8_t*>(mask_rgba->pixels) + y * mask_rgba->pitch;
        for (int x = 0; x < rgba->w; ++x)
        {
          pixels[x * 4 + 3] =
            masked_alpha(pixels[x * 4 + 3], mask_pixels[x * 4 + 3], polarity);
        }
      }

      TexturePtr result(SDL_CreateTextureFromSurface(rc.renderer, rgba.get()),
                        SDL_DestroyTexture);
      if (!result) throw std::runtime_error("Renderer cannot upload masked image");
      SDL_SetTextureScaleMode(result.get(), SDL_SCALEMODE_NEAREST);
      SDL_SetTextureBlendMode(result.get(), SDL_BLENDMODE_BLEND);
      return result;
    }

    TexturePtr apply_mask(RenderContext& rc,
                          SDL_Texture* pattern,
                          SDL_Texture* coverage,
                          ImageMaskPolarity polarity)
    {
      TextureStateGuard state(coverage);
      if (!SDL_SetTextureBlendMode(coverage, alpha_blend(polarity)))
      {
        return software_mask(rc, pattern, coverage, polarity);
      }
      TargetGuard target(rc, pattern);
      SDL_RenderTexture(rc.renderer, coverage, nullptr, nullptr);
      return TexturePtr(nullptr, SDL_DestroyTexture);
    }

    void draw_pattern(RenderContext& rc,
                      SDL_Texture* texture,
                      const ImageDrawSpec& spec,
                      const Rect& bounds,
                      bool copy_scope)
    {
      if (!texture) return;
      TextureStateGuard state(texture, spec.sampling);
      SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
      SDL_SetTextureAlphaMod(texture, spec.alpha);
      if (spec.mask_color)
      {
        SDL_SetTextureColorMod(texture,
                               spec.mask_color->r,
                               spec.mask_color->g,
                               spec.mask_color->b);
      }
      const SDL_Rect* source = spec.source ? &*spec.source : nullptr;
      const SDL_Rect target = copy_scope ? SDL_Rect{0, 0, spec.dest.w, spec.dest.h}
                                         : translated(spec.dest, -bounds.x, -bounds.y);
      const Rect area{0, 0, bounds.w, bounds.h};
      draw_tiles(rc.renderer,
                 texture,
                 source,
                 target,
                 area,
                 !copy_scope && spec.repeat_x,
                 !copy_scope && spec.repeat_y,
                 copy_scope ? 0.0f : spec.rotation,
                 copy_scope ? SDL_FLIP_NONE : spec.flip);
    }
  } // namespace

  Uint8 masked_alpha(Uint8 content, Uint8 mask, ImageMaskPolarity polarity)
  {
    const unsigned int factor = polarity == ImageMaskPolarity::KEEP ? mask : 255 - mask;
    return static_cast<Uint8>((static_cast<unsigned int>(content) * factor + 127) / 255);
  }

  SDL_Surface* read_render_target_surface(SDL_Renderer* renderer, Dimension size)
  {
    SDL_Rect read_rect{0, 0, size.w, size.h};
    SDL_Surface* readback = SDL_RenderReadPixels(renderer, &read_rect);
    if (!readback) return nullptr;

    SDL_Surface* converted = SDL_ConvertSurface(readback, SDL_PIXELFORMAT_RGBA8888);
    SDL_DestroySurface(readback);
    return converted;
  }

  SDL_Surface* read_image_surface(RenderContext& rc, SDL_Texture* texture)
  {
    if (!rc.renderer || !texture) return nullptr;

    int width = 0;
    int height = 0;
    if (!get_texture_size(texture, &width, &height)) return nullptr;

    TargetGuard target(rc, texture);
    return read_render_target_surface(rc.renderer, {width, height});
  }

  void render_image_spec(RenderContext& rc, SDL_Texture* texture, const ImageDrawSpec& spec)
  {
    TextureStateGuard state(texture, spec.sampling);
    const SDL_Rect* source = spec.source ? &*spec.source : nullptr;
    const std::optional<Rect> previous_clip = rc.current_clip_rect;
    if (spec.entry_clip) rc.set_clip_rect(spec.bounds);
    if (spec.blend_mode != SDL_BLENDMODE_BLEND)
    {
      SDL_SetTextureBlendMode(texture, spec.blend_mode);
    }
    if (spec.mask_color)
    {
      SDL_SetTextureColorMod(texture,
                             spec.mask_color->r,
                             spec.mask_color->g,
                             spec.mask_color->b);
    }
    SDL_SetTextureAlphaMod(texture, spec.alpha);
    try
    {
      draw_tiles(rc.renderer,
                 texture,
                 source,
                 spec.dest,
                 spec.bounds,
                 spec.repeat_x,
                 spec.repeat_y,
                 spec.rotation,
                 spec.flip);
    }
    catch (...)
    {
      if (spec.entry_clip) rc.set_clip_rect(previous_clip);
      throw;
    }
    if (spec.entry_clip) rc.set_clip_rect(previous_clip);
  }

  void render_masked_image(RenderContext& rc,
                           SDL_Texture* texture,
                           const ImageDrawSpec& spec,
                           const ImageMaskSpec& mask)
  {
    const bool copy_scope = mask.scope == ImageMaskScope::COPY;
    const Rect visible =
      copy_scope ? Rect{0, 0, spec.dest.w, spec.dest.h} : visible_bounds(rc, spec);
    if (visible.w <= 0 || visible.h <= 0) return;

    TexturePtr pattern = make_target(rc, visible.w, visible.h);
    TexturePtr coverage = make_target(rc, visible.w, visible.h);

    {
      TargetGuard target(rc, pattern.get());
      clear_target(rc);
      draw_pattern(rc, texture, spec, visible, copy_scope);
    }
    {
      TargetGuard target(rc, coverage.get());
      clear_target(rc);
      draw_mask_coverage(
        rc,
        mask,
        Rect{copy_scope ? 0 : visible.x, copy_scope ? 0 : visible.y, visible.w, visible.h},
        copy_scope ? 0 : visible.x,
        copy_scope ? 0 : visible.y);
    }
    TexturePtr fallback = apply_mask(rc, pattern.get(), coverage.get(), mask.polarity);
    SDL_Texture* output_texture = fallback ? fallback.get() : pattern.get();

    ImageDrawSpec output = spec;
    output.source = std::nullopt;
    output.mask_color = std::nullopt;
    output.alpha = 255;
    if (copy_scope)
    {
      render_image_spec(rc, output_texture, output);
    }
    else
    {
      output.dest = SDL_Rect{visible.x, visible.y, visible.w, visible.h};
      output.bounds = visible;
      output.repeat_x = false;
      output.repeat_y = false;
      output.rotation = 0.0f;
      output.flip = SDL_FLIP_NONE;
      render_image_spec(rc, output_texture, output);
    }
  }
} // namespace Pixils
