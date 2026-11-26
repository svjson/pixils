#include "viewport_compositor.h"

#include <pixils/asset/registry.h>
#include <pixils/sdl_render.h>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_render.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>

namespace Pixils::Tilemap
{
  namespace
  {
    using Pixils::render_texture;

    struct FloatRect
    {
      double x = 0.0;
      double y = 0.0;
      double w = 0.0;
      double h = 0.0;

      SDL_FRect to_SDL_frect() const
      {
        return SDL_FRect{static_cast<float>(x),
                         static_cast<float>(y),
                         static_cast<float>(w),
                         static_cast<float>(h)};
      }
    };

    constexpr const char* VIEWPORT_COMPOSITOR_CACHE_BUNDLE =
      "pixils-tilemap-viewport-compositor-cache";
    constexpr const char* VIEWPORT_COMPOSITOR_CACHE_ASSET = "viewport";
    constexpr int VIEWPORT_COMPOSITOR_CACHE_BUCKET_SIZE = 64;

    struct ViewportCompositeTexture
    {
      SDL_Texture* texture = nullptr;
      int w = 0;
      int h = 0;

      explicit operator bool() const { return texture != nullptr; }
    };

    struct ViewportCompositePlan
    {
      Viewport source_input;
      double scale_x = 1.0;
      double scale_y = 1.0;
      int source_start_x = 0;
      int source_start_y = 0;
      int source_w = 0;
      int source_h = 0;
    };

    int bucketed_capacity(int required, int maximum)
    {
      std::int64_t bucket = VIEWPORT_COMPOSITOR_CACHE_BUCKET_SIZE;
      std::int64_t rounded =
        ((static_cast<std::int64_t>(required) + bucket - 1) / bucket) * bucket;
      return static_cast<int>(std::min<std::int64_t>(rounded, maximum));
    }

    int grown_capacity(int required, int existing, int maximum)
    {
      if (required <= existing) return existing;
      std::int64_t doubled = static_cast<std::int64_t>(existing) * 2;
      return static_cast<int>(std::min<std::int64_t>(
        std::max<std::int64_t>(bucketed_capacity(required, maximum), doubled),
        maximum));
    }

    std::optional<ViewportCompositePlan> viewport_composite_plan(const Viewport& input)
    {
      ViewportCompositePlan plan;
      plan.source_input = input;
      plan.source_input.zoom = 1.0;
      plan.scale_x = scaled_tile_width(input) / static_cast<double>(input.tile_size.w);
      plan.scale_y = scaled_tile_height(input) / static_cast<double>(input.tile_size.h);
      if (!std::isfinite(plan.scale_x) || !std::isfinite(plan.scale_y) ||
          plan.scale_x <= 0.0 || plan.scale_y <= 0.0)
      {
        return std::nullopt;
      }

      double source_x = static_cast<double>(input.offset.x) / plan.scale_x;
      double source_y = static_cast<double>(input.offset.y) / plan.scale_y;
      if (!std::isfinite(source_x) || !std::isfinite(source_y) ||
          std::floor(source_x) < std::numeric_limits<int>::min() ||
          std::floor(source_x) > std::numeric_limits<int>::max() ||
          std::floor(source_y) < std::numeric_limits<int>::min() ||
          std::floor(source_y) > std::numeric_limits<int>::max())
      {
        return std::nullopt;
      }
      plan.source_start_x = static_cast<int>(std::floor(source_x));
      plan.source_start_y = static_cast<int>(std::floor(source_y));
      double frac_x = source_x - static_cast<double>(plan.source_start_x);
      double frac_y = source_y - static_cast<double>(plan.source_start_y);
      double source_w =
        std::ceil(static_cast<double>(input.target_rect.w) / plan.scale_x + frac_x);
      double source_h =
        std::ceil(static_cast<double>(input.target_rect.h) / plan.scale_y + frac_y);
      if (!std::isfinite(source_w) || !std::isfinite(source_h) ||
          source_w > std::numeric_limits<int>::max() ||
          source_h > std::numeric_limits<int>::max())
      {
        return std::nullopt;
      }
      plan.source_w = std::max(1, static_cast<int>(source_w));
      plan.source_h = std::max(1, static_cast<int>(source_h));
      plan.source_input.offset.x = plan.source_start_x;
      plan.source_input.offset.y = plan.source_start_y;
      plan.source_input.render_offset = plan.source_input.offset;
      plan.source_input.has_target_rect = true;
      plan.source_input.target_rect = Pixils::Rect{0, 0, plan.source_w, plan.source_h};
      plan.source_input.ranges = render_ranges(plan.source_input);
      return plan;
    }

    ViewportCompositeTexture viewport_compositor_cache_texture(Pixils::RenderContext& rc,
                                                               int required_w,
                                                               int required_h)
    {
      if (!rc.renderer || !rc.asset_registry)
      {
        throw std::runtime_error(
          "tilemap compositor requires a renderer and asset registry");
      }

      SDL_PropertiesID properties = SDL_GetRendererProperties(rc.renderer);
      Sint64 renderer_maximum =
        SDL_GetNumberProperty(properties, SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0);
      int maximum = renderer_maximum > 0
                      ? static_cast<int>(std::min<Sint64>(renderer_maximum,
                                                          std::numeric_limits<int>::max()))
                      : std::numeric_limits<int>::max();
      if (required_w > maximum || required_h > maximum) return {};

      rc.asset_registry->create_dynamic_bundle(VIEWPORT_COMPOSITOR_CACHE_BUNDLE);
      auto generated_sizes =
        rc.asset_registry->generated_image_sizes(VIEWPORT_COMPOSITOR_CACHE_BUNDLE);
      auto generated_size = generated_sizes.find(VIEWPORT_COMPOSITOR_CACHE_ASSET);
      SDL_Texture* existing = rc.asset_registry->get_image(VIEWPORT_COMPOSITOR_CACHE_BUNDLE,
                                                           VIEWPORT_COMPOSITOR_CACHE_ASSET);
      if (existing && generated_size != generated_sizes.end() &&
          generated_size->second.w >= required_w && generated_size->second.h >= required_h)
      {
        return ViewportCompositeTexture{existing,
                                        generated_size->second.w,
                                        generated_size->second.h};
      }

      int existing_w =
        generated_size != generated_sizes.end() ? generated_size->second.w : 0;
      int existing_h =
        generated_size != generated_sizes.end() ? generated_size->second.h : 0;
      int capacity_w = grown_capacity(required_w, existing_w, maximum);
      int capacity_h = grown_capacity(required_h, existing_h, maximum);
      std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture(
        Pixils::create_texture_nearest(rc.renderer,
                                       SDL_PIXELFORMAT_RGBA8888,
                                       SDL_TEXTUREACCESS_TARGET,
                                       capacity_w,
                                       capacity_h),
        SDL_DestroyTexture);
      if (!texture && (capacity_w != required_w || capacity_h != required_h))
      {
        capacity_w = required_w;
        capacity_h = required_h;
        texture.reset(Pixils::create_texture_nearest(rc.renderer,
                                                     SDL_PIXELFORMAT_RGBA8888,
                                                     SDL_TEXTUREACCESS_TARGET,
                                                     capacity_w,
                                                     capacity_h));
      }
      if (!texture) return {};

      if (!SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND) ||
          !SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_LINEAR))
      {
        return {};
      }
      SDL_Texture* committed = texture.get();
      rc.asset_registry->add_generated_image(VIEWPORT_COMPOSITOR_CACHE_BUNDLE,
                                             VIEWPORT_COMPOSITOR_CACHE_ASSET,
                                             committed,
                                             nullptr,
                                             Pixils::Dimension{capacity_w, capacity_h});
      texture.release();
      return ViewportCompositeTexture{committed, capacity_w, capacity_h};
    }

  } // namespace

  bool render_composited_viewport(Pixils::RenderContext& rc,
                                  const Viewport& input,
                                  const DrawRangePadding& padding,
                                  const std::function<void(const Viewport&)>& draw_source)
  {
    if (!input.has_target_rect || input.zoom <= 0.0) return false;

    auto source_plan = viewport_composite_plan(input);
    if (!source_plan) return false;

    ViewportCompositeTexture cache =
      viewport_compositor_cache_texture(rc, source_plan->source_w, source_plan->source_h);
    if (!cache) return false;
    ViewportCompositePlan plan = *source_plan;

    SDL_Texture* previous_target = rc.current_render_target;
    auto previous_clip = rc.current_clip_rect;
    SDL_Rect previous_viewport{0, 0, 0, 0};
    SDL_GetRenderViewport(rc.renderer, &previous_viewport);

    pad_render_ranges(&plan.source_input, padding);

    try
    {
      rc.set_render_target(cache.texture);
      SDL_SetRenderViewport(rc.renderer, nullptr);
      rc.set_clip_rect(std::nullopt);
      SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
      SDL_SetRenderDrawColor(rc.renderer, 0, 0, 0, 0);
      SDL_RenderClear(rc.renderer);

      draw_source(plan.source_input);
    }
    catch (...)
    {
      rc.set_render_target(previous_target);
      SDL_SetRenderViewport(rc.renderer, &previous_viewport);
      rc.set_clip_rect(previous_clip);
      throw;
    }

    rc.set_render_target(previous_target);
    SDL_SetRenderViewport(rc.renderer, &previous_viewport);
    rc.set_clip_rect(previous_clip);

    Pixils::Rect effective_clip = intersect_clip_rect(previous_clip, input.target_rect);
    if (effective_clip.w <= 0 || effective_clip.h <= 0) return true;

    rc.set_clip_rect(effective_clip);
    FloatRect dest{(static_cast<double>(plan.source_start_x) * plan.scale_x) -
                     static_cast<double>(input.render_offset.x),
                   (static_cast<double>(plan.source_start_y) * plan.scale_y) -
                     static_cast<double>(input.render_offset.y),
                   static_cast<double>(plan.source_w) * plan.scale_x,
                   static_cast<double>(plan.source_h) * plan.scale_y};
    SDL_Rect source_rect{0, 0, plan.source_w, plan.source_h};
    SDL_FRect dest_rect = dest.to_SDL_frect();
    render_texture(rc.renderer, cache.texture, &source_rect, &dest_rect);
    rc.set_clip_rect(previous_clip);
    return true;
  }

} // namespace Pixils::Tilemap
