#ifndef PIXILS_IMAGE_RENDER_H
#define PIXILS_IMAGE_RENDER_H

#include <pixils/geom.h>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_surface.h>
#include <optional>

typedef struct SDL_Texture SDL_Texture;
typedef struct SDL_Renderer SDL_Renderer;

namespace Pixils
{
  struct RenderContext;

  struct ImageDrawSpec
  {
    SDL_Rect dest{};
    std::optional<SDL_Rect> source = std::nullopt;
    Rect bounds{};
    std::optional<Rect> entry_clip = std::nullopt;
    bool repeat_x = false;
    bool repeat_y = false;
    float rotation = 0.0f;
    SDL_FlipMode flip = SDL_FLIP_NONE;
    Uint8 alpha = 255;
    std::optional<Color> mask_color = std::nullopt;
    SDL_BlendMode blend_mode = SDL_BLENDMODE_BLEND;
    std::optional<SDL_ScaleMode> sampling = std::nullopt;

    bool geometry_supported() const
    {
      return !entry_clip && !repeat_x && !repeat_y && rotation == 0.0f && dest.w > 0 &&
             dest.h > 0;
    }
  };

  enum class ImageMaskScope
  {
    COPY,
    PROJECTION
  };

  enum class ImageMaskPolarity
  {
    KEEP,
    REMOVE
  };

  struct ImageMaskSpec
  {
    SDL_Texture* texture = nullptr;
    std::optional<SDL_Rect> source = std::nullopt;
    SDL_Rect target{};
    std::optional<Rect> clip = std::nullopt;
    bool repeat_x = false;
    bool repeat_y = false;
    float rotation = 0.0f;
    SDL_FlipMode flip = SDL_FLIP_NONE;
    Uint8 alpha = 255;
    ImageMaskScope scope = ImageMaskScope::COPY;
    ImageMaskPolarity polarity = ImageMaskPolarity::KEEP;
  };

  Uint8 masked_alpha(Uint8 content, Uint8 mask, ImageMaskPolarity polarity);
  /**
   * Read the current render target into an RGBA surface.
   *
   * Args:
   *   renderer: Renderer whose current target supplies the pixels.
   *   size: Width and height of the area to read.
   * Returns:
   *   Newly owned surface, or null on SDL failure.
   */
  SDL_Surface* read_render_target_surface(SDL_Renderer* renderer, Dimension size);
  /**
   * Read a texture into an RGBA surface while restoring the previous target.
   *
   * Args:
   *   rc: Rendering context that owns the texture's renderer.
   *   texture: Target texture to read.
   * Returns:
   *   Newly owned surface, or null on SDL failure.
   */
  SDL_Surface* read_image_surface(RenderContext& rc, SDL_Texture* texture);
  void render_image_spec(RenderContext& rc, SDL_Texture* texture, const ImageDrawSpec& spec);
  void render_masked_image(RenderContext& rc,
                           SDL_Texture* texture,
                           const ImageDrawSpec& spec,
                           const ImageMaskSpec& mask);
} // namespace Pixils

#endif
