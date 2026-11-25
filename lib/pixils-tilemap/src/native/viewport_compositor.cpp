#include "viewport_compositor.h"

#include <pixils/asset/registry.h>
#include <pixils/sdl_render.h>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_version.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>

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
      TileDim source_tile_size;
      double scale_x = 1.0;
      double scale_y = 1.0;
      int source_start_x = 0;
      int source_start_y = 0;
      int source_w = 0;
      int source_h = 0;
    };

    int viewport_compositor_cache_capacity(int value)
    {
      if (value <= 0) return 0;
      int bucket = VIEWPORT_COMPOSITOR_CACHE_BUCKET_SIZE;
      return ((value + bucket - 1) / bucket) * bucket;
    }

    int viewport_compositor_cache_grown_capacity(int required, int existing)
    {
      if (required <= existing) return existing;
      int rounded = viewport_compositor_cache_capacity(required);
      return existing > 0 ? std::max(rounded, existing * 2) : rounded;
    }

    std::optional<ViewportCompositePlan> viewport_composite_plan(const Viewport& input)
    {
      ViewportCompositePlan plan;
      plan.source_input = input;
      plan.source_input.zoom = 1.0;
      plan.source_tile_size = input.tile_size;
      plan.scale_x = scaled_tile_width(input) / static_cast<double>(plan.source_tile_size.w);
      plan.scale_y =
        scaled_tile_height(input) / static_cast<double>(plan.source_tile_size.h);
      if (plan.scale_x <= 0.0 || plan.scale_y <= 0.0) return std::nullopt;

      double source_x = static_cast<double>(input.offset.x) / plan.scale_x;
      double source_y = static_cast<double>(input.offset.y) / plan.scale_y;
      plan.source_start_x = static_cast<int>(std::floor(source_x));
      plan.source_start_y = static_cast<int>(std::floor(source_y));
      double frac_x = source_x - static_cast<double>(plan.source_start_x);
      double frac_y = source_y - static_cast<double>(plan.source_start_y);
      plan.source_w = std::max(
        1,
        static_cast<int>(
          std::ceil(static_cast<double>(input.target_rect.w) / plan.scale_x + frac_x)));
      plan.source_h = std::max(
        1,
        static_cast<int>(
          std::ceil(static_cast<double>(input.target_rect.h) / plan.scale_y + frac_y)));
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
      if (!rc.renderer || !rc.asset_registry || required_w <= 0 || required_h <= 0)
      {
        return {};
      }

      try
      {
        rc.asset_registry->create_dynamic_bundle(VIEWPORT_COMPOSITOR_CACHE_BUNDLE);
        auto generated_sizes =
          rc.asset_registry->generated_image_sizes(VIEWPORT_COMPOSITOR_CACHE_BUNDLE);
        auto generated_size = generated_sizes.find(VIEWPORT_COMPOSITOR_CACHE_ASSET);
        SDL_Texture* existing =
          rc.asset_registry->get_image(VIEWPORT_COMPOSITOR_CACHE_BUNDLE,
                                       VIEWPORT_COMPOSITOR_CACHE_ASSET);
        if (existing && generated_size != generated_sizes.end() &&
            generated_size->second.w >= required_w && generated_size->second.h >= required_h)
        {
          return ViewportCompositeTexture{existing,
                                          generated_size->second.w,
                                          generated_size->second.h};
        }

        if (existing || generated_size != generated_sizes.end())
        {
          rc.asset_registry->remove_image(VIEWPORT_COMPOSITOR_CACHE_BUNDLE,
                                          VIEWPORT_COMPOSITOR_CACHE_ASSET);
        }

        int existing_w =
          generated_size != generated_sizes.end() ? generated_size->second.w : 0;
        int existing_h =
          generated_size != generated_sizes.end() ? generated_size->second.h : 0;
        int capacity_w = viewport_compositor_cache_grown_capacity(required_w, existing_w);
        int capacity_h = viewport_compositor_cache_grown_capacity(required_h, existing_h);
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture(
          Pixils::create_texture_nearest(rc.renderer,
                                         SDL_PIXELFORMAT_RGBA8888,
                                         SDL_TEXTUREACCESS_TARGET,
                                         capacity_w,
                                         capacity_h),
          SDL_DestroyTexture);
        if (!texture) return {};

        SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND);
#if SDL_VERSION_ATLEAST(3, 0, 0)
        SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_LINEAR);
#endif
        SDL_Texture* committed = texture.get();
        rc.asset_registry->add_generated_image(VIEWPORT_COMPOSITOR_CACHE_BUNDLE,
                                               VIEWPORT_COMPOSITOR_CACHE_ASSET,
                                               committed,
                                               nullptr,
                                               Pixils::Dimension{capacity_w, capacity_h});
        texture.release();
        return ViewportCompositeTexture{committed, capacity_w, capacity_h};
      }
      catch (...)
      {
        return {};
      }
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
