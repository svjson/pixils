#include "tilemap_renderer.h"
#include "tile_renderer.h"
#include "tilemap_tile_lookup.h"
#include "tilemap_viewport.h"

#include <pixils/asset/registry.h>
#include <pixils/binding/color_namespace.h>
#include <pixils/color.h>
#include <pixils/context.h>
#include <pixils/geom.h>
#include <pixils/sdl_render.h>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_version.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <roo/context.h>
#include <roo/exec.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <string>
#include <vector>

namespace Pixils::Tilemap
{
  namespace
  {
    using Pixils::render_texture;

    const Pixils::Color DEFAULT_GRID_COLOR{0x12, 0x15, 0x18};

  Roo::sptr_val prop(const Roo::sptr_val& map, const std::string& key)
  {
    if (!map || map->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    return Roo::Dict::get_property(map, Roo::keyword(key));
  }

  bool nil_value(const Roo::sptr_val& value)
  {
    return !value || value->type == Roo::Value::Type::NIL ||
           (value->type == Roo::Value::Type::SYMBOL && value->str() == "nil");
  }

  std::string value_name(const Roo::sptr_val& value)
  {
    if (nil_value(value)) return "";
    std::string name = value->str();
    if (!name.empty() && name.front() == ':') name = name.substr(1);
    return name;
  }

  bool keyword_named(const Roo::sptr_val& value, const std::string& expected)
  {
    return value && value->type == Roo::Value::Type::KEYWORD &&
           value_name(value) == expected;
  }

  bool seq_value(const Roo::sptr_val& value)
  {
    return value && (value->type == Roo::Value::Type::VECTOR ||
                     value->type == Roo::Value::Type::LIST);
  }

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

  bool int_vector_contains(const Roo::sptr_val& values, int target)
  {
    if (!seq_value(values)) return false;
    for (const auto& value : Roo::get_children(*values))
    {
      if (value && value->type == Roo::Value::Type::NUMBER &&
          value->num().get_int() == target)
      {
        return true;
      }
    }
    return false;
  }

  Roo::sptr_val layers_value(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    auto layers = prop(opts, "layers");
    if (!nil_value(layers)) return layers;
    return prop(tilemap, "layers");
  }

  bool supported_layer(const Roo::sptr_val& layer)
  {
    if (!layer || layer->type != Roo::Value::Type::MAP) return false;

    auto kind = prop(layer, "kind");
    if (keyword_named(kind, "prepared-tile-stack"))
    {
      return true;
    }

    auto data_kind = prop(layer, "data-kind");
    return nil_value(data_kind) || keyword_named(data_kind, "tile-ref") ||
           keyword_named(data_kind, "terrain");
  }

  Roo::sptr_val layer_cell(const Roo::sptr_val& tiles, int x, int y)
  {
    if (!seq_value(tiles)) return Roo::Constant::NIL;
    auto rows = Roo::get_children(*tiles);
    if (y < 0 || y >= static_cast<int>(rows.size())) return Roo::Constant::NIL;
    auto row = rows[y];
    if (!seq_value(row)) return Roo::Constant::NIL;
    auto cells = Roo::get_children(*row);
    if (x < 0 || x >= static_cast<int>(cells.size())) return Roo::Constant::NIL;
    return cells[x];
  }

  std::vector<Roo::sptr_val> tile_stack(const Roo::sptr_val& cell)
  {
    if (!seq_value(cell)) return {};
    return Roo::get_children(*cell);
  }

  DrawRangePadding max_padding(const DrawRangePadding& a, const DrawRangePadding& b)
  {
    return DrawRangePadding{std::max(a.left, b.left),
                            std::max(a.right, b.right),
                            std::max(a.top, b.top),
                            std::max(a.bottom, b.bottom)};
  }

  DrawRangePadding draw_range_padding_for_layers(Pixils::RenderContext& rc,
                                                 const Roo::sptr_val& layers,
                                                 const Roo::sptr_val& hidden,
                                                 TileLookup& lookup,
                                                 const Viewport& input)
  {
    if (!seq_value(layers)) return {};

    DrawRangePadding padding;
    int index = 0;
    for (const auto& layer : Roo::get_children(*layers))
    {
      if (int_vector_contains(hidden, index))
      {
        index++;
        continue;
      }

      if (!supported_layer(layer))
      {
        index++;
        continue;
      }

      auto tiles = prop(layer, "tiles");
      if (seq_value(tiles))
      {
        for (const auto& row : Roo::get_children(*tiles))
        {
          if (!seq_value(row)) continue;
          for (const auto& cell : Roo::get_children(*row))
          {
            if (keyword_named(prop(layer, "kind"), "prepared-tile-stack"))
            {
              for (const auto& tile : tile_stack(cell))
              {
                padding = max_padding(padding, draw_range_padding_for_tile(rc, tile, input));
              }
            }
            else
            {
              for (const auto& tile : lookup.layer_cell_tiles(layer, cell))
              {
                padding = max_padding(padding, draw_range_padding_for_tile(rc, tile.tile, input));
              }
            }
          }
        }
      }
      index++;
    }
    return padding;
  }

  Roo::sptr_val substitution_render_options(Roo::Context& roo_context,
                                            const ResolvedTileRef& resolved,
                                            const Viewport& input,
                                            const Pixils::Rect& rect,
                                            int x,
                                            int y)
  {
    if (!resolved.substitution || resolved.substitution->type != Roo::Value::Type::MAP)
    {
      return Roo::Constant::NIL;
    }

    auto render_opts = prop(resolved.substitution, "render-opts");
    if (render_opts->type != Roo::Value::Type::FUNCTION) return render_opts;

    Roo::sptr_val render_context = Roo::map(
      {Roo::keyword("rect"), Roo::map({Roo::keyword("x"), Roo::number(rect.x),
                                        Roo::keyword("y"), Roo::number(rect.y),
                                        Roo::keyword("w"), Roo::number(rect.w),
                                        Roo::keyword("h"), Roo::number(rect.h)}),
       Roo::keyword("x"), Roo::number(x),
       Roo::keyword("y"), Roo::number(y),
       Roo::keyword("tile-ref"), resolved.tile_ref,
       Roo::keyword("stack-ref"), resolved.stack_ref,
       Roo::keyword("tile"), resolved.tile,
       Roo::keyword("layer"), resolved.layer,
       Roo::keyword("offset"), Roo::map({Roo::keyword("x"), Roo::number(input.offset.x),
                                          Roo::keyword("y"), Roo::number(input.offset.y)}),
       Roo::keyword("zoom"), Roo::Value::number(input.zoom)});
    Roo::sptr_val_v args{render_context};
    return Roo::invoke_indirect_callable(roo_context,
                                         render_opts,
                                         args,
                                         Roo::InvocationOperation::APPLYING);
  }

  void render_layer(Roo::Context& roo_context,
                    Pixils::RenderContext& rc,
                    const Viewport& input,
                    TileLookup& lookup,
                    const Roo::sptr_val& layer)
  {
    if (!supported_layer(layer)) return;

    auto tiles = prop(layer, "tiles");
    for (int y = input.ranges.y.start; y < input.ranges.y.end; y++)
    {
      for (int x = input.ranges.x.start; x < input.ranges.x.end; x++)
      {
        Roo::sptr_val cell = layer_cell(tiles, x, y);
        if (nil_value(cell)) continue;

        Pixils::Rect rect = tile_rect(input, x, y);
        if (keyword_named(prop(layer, "kind"), "prepared-tile-stack"))
        {
          for (const auto& tile : tile_stack(cell))
          {
            draw_tile(rc, tile, rect, input.zoom);
          }
        }
        else
        {
          for (const auto& resolved : lookup.layer_cell_tiles(layer, cell))
          {
            draw_tile(roo_context,
                      rc,
                      resolved.tile,
                      rect,
                      input.zoom,
                      substitution_render_options(roo_context, resolved, input, rect, x, y));
          }
        }
      }
    }
  }

  constexpr const char* FRACTIONAL_RENDER_CACHE_BUNDLE =
    "pixils-tilemap-fractional-render-cache";
  constexpr const char* FRACTIONAL_RENDER_CACHE_ASSET = "viewport";
  constexpr int FRACTIONAL_RENDER_CACHE_BUCKET_SIZE = 64;

  struct FractionalRenderCacheTexture
  {
    SDL_Texture* texture = nullptr;
    int w = 0;
    int h = 0;

    explicit operator bool() const { return texture != nullptr; }
  };

  struct FractionalRenderPlan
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

  int fractional_render_cache_capacity(int value)
  {
    if (value <= 0) return 0;
    int bucket = FRACTIONAL_RENDER_CACHE_BUCKET_SIZE;
    return ((value + bucket - 1) / bucket) * bucket;
  }

  int fractional_render_cache_grown_capacity(int required, int existing)
  {
    if (required <= existing) return existing;
    int rounded = fractional_render_cache_capacity(required);
    return existing > 0 ? std::max(rounded, existing * 2) : rounded;
  }

  std::optional<FractionalRenderPlan> fractional_render_plan(const Viewport& input,
                                                             double source_zoom)
  {
    FractionalRenderPlan plan;
    plan.source_input = input;
    plan.source_input.zoom = source_zoom;
    plan.source_tile_size = scaled_tile_size(plan.source_input);
    plan.scale_x = scaled_tile_width(input) / static_cast<double>(plan.source_tile_size.w);
    plan.scale_y = scaled_tile_height(input) / static_cast<double>(plan.source_tile_size.h);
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

  bool fractional_render_plan_fits(const FractionalRenderPlan& plan,
                                   const FractionalRenderCacheTexture& cache)
  {
    return plan.source_w <= cache.w && plan.source_h <= cache.h;
  }

  FractionalRenderPlan best_fractional_render_plan_for_cache(
    const Viewport& input,
    const FractionalRenderPlan& minimum_plan,
    const FractionalRenderCacheTexture& cache)
  {
    double minimum_zoom = minimum_plan.source_input.zoom;
    if (minimum_zoom >= 1.0) return minimum_plan;

    TileDim maximum_tile_size = input.tile_size;
    for (int candidate_w = maximum_tile_size.w;
         candidate_w > minimum_plan.source_tile_size.w;
         candidate_w--)
    {
      double candidate_zoom =
        static_cast<double>(candidate_w) / static_cast<double>(input.tile_size.w);
      if (auto candidate = fractional_render_plan(input, candidate_zoom);
          candidate && fractional_render_plan_fits(*candidate, cache))
      {
        return *candidate;
      }
    }
    return minimum_plan;
  }

  FractionalRenderCacheTexture fractional_render_cache_texture(Pixils::RenderContext& rc,
                                                               int required_w,
                                                               int required_h)
  {
    if (!rc.renderer || !rc.asset_registry || required_w <= 0 || required_h <= 0)
    {
      return {};
    }

    try
    {
      rc.asset_registry->create_dynamic_bundle(FRACTIONAL_RENDER_CACHE_BUNDLE);
      auto generated_sizes =
        rc.asset_registry->generated_image_sizes(FRACTIONAL_RENDER_CACHE_BUNDLE);
      auto generated_size = generated_sizes.find(FRACTIONAL_RENDER_CACHE_ASSET);
      SDL_Texture* existing = rc.asset_registry->get_image(FRACTIONAL_RENDER_CACHE_BUNDLE,
                                                           FRACTIONAL_RENDER_CACHE_ASSET);
      if (existing && generated_size != generated_sizes.end() &&
          generated_size->second.w >= required_w && generated_size->second.h >= required_h)
      {
        return FractionalRenderCacheTexture{existing,
                                            generated_size->second.w,
                                            generated_size->second.h};
      }

      if (existing || generated_size != generated_sizes.end())
      {
        rc.asset_registry->remove_image(FRACTIONAL_RENDER_CACHE_BUNDLE,
                                        FRACTIONAL_RENDER_CACHE_ASSET);
      }

      int existing_w =
        generated_size != generated_sizes.end() ? generated_size->second.w : 0;
      int existing_h =
        generated_size != generated_sizes.end() ? generated_size->second.h : 0;
      int capacity_w = fractional_render_cache_grown_capacity(required_w, existing_w);
      int capacity_h = fractional_render_cache_grown_capacity(required_h, existing_h);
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
      rc.asset_registry->add_generated_image(FRACTIONAL_RENDER_CACHE_BUNDLE,
                                             FRACTIONAL_RENDER_CACHE_ASSET,
                                             committed,
                                             nullptr,
                                             Pixils::Dimension{capacity_w, capacity_h});
      texture.release();
      return FractionalRenderCacheTexture{committed, capacity_w, capacity_h};
    }
    catch (...)
    {
      return {};
    }
  }

  bool render_fractional_scaled_layers(Roo::Context& roo_context,
                                      Pixils::RenderContext& rc,
                                      const Roo::sptr_val& layers,
                                       const Roo::sptr_val& hidden,
                                       TileLookup& lookup,
                                       const Viewport& input)
  {
    if (!input.has_target_rect || input.zoom <= 0.0) return false;

    auto minimum_plan = fractional_render_plan(input, integer_scaled_tile_zoom(input));
    if (!minimum_plan) return false;

    FractionalRenderCacheTexture cache =
      fractional_render_cache_texture(rc, minimum_plan->source_w, minimum_plan->source_h);
    if (!cache) return false;
    FractionalRenderPlan plan =
      best_fractional_render_plan_for_cache(input, *minimum_plan, cache);

    SDL_Texture* previous_target = rc.current_render_target;
    auto previous_clip = rc.current_clip_rect;
    SDL_Rect previous_viewport{0, 0, 0, 0};
    SDL_GetRenderViewport(rc.renderer, &previous_viewport);

    pad_render_ranges(&plan.source_input,
                      draw_range_padding_for_layers(rc, layers, hidden, lookup, plan.source_input));

    try
    {
      rc.set_render_target(cache.texture);
      SDL_SetRenderViewport(rc.renderer, nullptr);
      rc.set_clip_rect(std::nullopt);
      SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
      SDL_SetRenderDrawColor(rc.renderer, 0, 0, 0, 0);
      SDL_RenderClear(rc.renderer);

      int index = 0;
      for (const auto& layer : Roo::get_children(*layers))
      {
        if (!int_vector_contains(hidden, index) && supported_layer(layer))
        {
          render_layer(roo_context, rc, plan.source_input, lookup, layer);
        }
        index++;
      }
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

  std::optional<Pixils::Color> grid_color(Roo::Context& roo_context,
                                          const Roo::sptr_val& opts)
  {
    auto value = prop(opts, "show-grid?");
    if (nil_value(value) || (value->type == Roo::Value::Type::BOOL &&
                             !Roo::is_truthy(*value)))
    {
      return std::nullopt;
    }
    if (value->type == Roo::Value::Type::BOOL) return DEFAULT_GRID_COLOR;

    if (!Pixils::Script::HostType::COLOR.is_type_of(*value))
    {
      auto coercion = Pixils::Script::HostType::COLOR.coerce(roo_context, value);
      if (!coercion.success)
      {
        throw Roo::TypeError(":show-grid? must be true, false, or a color");
      }
      value = coercion.result;
    }
    return Roo::obj<Pixils::Color>(*value);
  }

  int grid_line_position(int index, int max_count, int tile_size, int offset)
  {
    int position = (index * tile_size) - offset;
    return index == max_count ? position - 1 : position;
  }

  void draw_grid_overlay(Roo::Context& roo_context,
                         Pixils::RenderContext& rc,
                         const Roo::sptr_val& opts,
                         const Viewport& input)
  {
    auto color = grid_color(roo_context, opts);
    if (!color || !rc.renderer) return;

    int x_count = input.ranges.x.end - input.ranges.x.start;
    int y_count = input.ranges.y.end - input.ranges.y.start;
    if (x_count <= 0 || y_count <= 0) return;

    TileDim tile_size = scaled_tile_size(input);
    SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(rc.renderer, color->r, color->g, color->b, color->a);

    int y_start = grid_line_position(input.ranges.y.start,
                                     input.map_height,
                                     tile_size.h,
                                     input.render_offset.y);
    int y_end = grid_line_position(input.ranges.y.end,
                                   input.map_height,
                                   tile_size.h,
                                   input.render_offset.y);
    for (int index = input.ranges.x.start; index <= input.ranges.x.end; index++)
    {
      int x = grid_line_position(index,
                                 input.map_width,
                                 tile_size.w,
                                 input.render_offset.x);
      SDL_RenderLine(rc.renderer, x, y_start, x, y_end);
    }

    int x_start = grid_line_position(input.ranges.x.start,
                                     input.map_width,
                                     tile_size.w,
                                     input.render_offset.x);
    int x_end = grid_line_position(input.ranges.x.end,
                                   input.map_width,
                                   tile_size.w,
                                   input.render_offset.x);
    for (int index = input.ranges.y.start; index <= input.ranges.y.end; index++)
    {
      int y = grid_line_position(index,
                                 input.map_height,
                                 tile_size.h,
                                 input.render_offset.y);
      SDL_RenderLine(rc.renderer, x_start, y, x_end, y);
    }
    SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_NONE);
  }

  void draw_grid_overlay_with_target_clip(Roo::Context& roo_context,
                                          Pixils::RenderContext& rc,
                                          const Roo::sptr_val& opts,
                                          const Viewport& input)
  {
    if (!input.has_target_rect)
    {
      draw_grid_overlay(roo_context, rc, opts, input);
      return;
    }

    auto previous_clip = rc.current_clip_rect;
    Pixils::Rect effective_clip = intersect_clip_rect(previous_clip, input.target_rect);
    if (effective_clip.w <= 0 || effective_clip.h <= 0) return;
    rc.set_clip_rect(effective_clip);
    try
    {
      draw_grid_overlay(roo_context, rc, opts, input);
    }
    catch (...)
    {
      rc.set_clip_rect(previous_clip);
      throw;
    }
    rc.set_clip_rect(previous_clip);
  }

  bool render_layers_impl(Roo::Context& roo_context,
                          Pixils::RenderContext& rc,
                          const Roo::sptr_val& tilemap,
                          const Roo::sptr_val& opts,
                          Viewport input)
  {
    TileLookup lookup(tilemap, opts);
    auto layers = layers_value(tilemap, opts);
    auto hidden = prop(opts, "hidden-layers");
    if (nil_value(layers))
    {
      draw_grid_overlay_with_target_clip(roo_context, rc, opts, input);
      return true;
    }
    if (!seq_value(layers))
    {
      draw_grid_overlay_with_target_clip(roo_context, rc, opts, input);
      return true;
    }
    pad_render_ranges(&input, draw_range_padding_for_layers(rc, layers, hidden, lookup, input));

    if (input.has_target_rect && has_fractional_scaled_tile_size(input) &&
        render_fractional_scaled_layers(roo_context, rc, layers, hidden, lookup, input))
    {
      draw_grid_overlay_with_target_clip(roo_context, rc, opts, input);
      return true;
    }

    std::optional<Pixils::Rect> previous_clip = rc.current_clip_rect;
    bool clipped = false;
    if (input.has_target_rect)
    {
      Pixils::Rect effective_clip = intersect_clip_rect(previous_clip, input.target_rect);
      if (effective_clip.w <= 0 || effective_clip.h <= 0) return true;
      rc.set_clip_rect(effective_clip);
      clipped = true;
    }

    try
    {
      int index = 0;
      for (const auto& layer : Roo::get_children(*layers))
      {
        if (!int_vector_contains(hidden, index) && supported_layer(layer))
        {
          render_layer(roo_context, rc, input, lookup, layer);
        }
        index++;
      }
      draw_grid_overlay(roo_context, rc, opts, input);
    }
    catch (...)
    {
      if (clipped) rc.set_clip_rect(previous_clip);
      throw;
    }

    if (clipped) rc.set_clip_rect(previous_clip);
    return true;
  }

  } // namespace

  bool render_layers(Roo::Context& roo_context,
                     Pixils::RenderContext& context,
                     const Roo::sptr_val& tilemap,
                     const Roo::sptr_val& opts,
                     const Viewport& viewport)
  {
    return render_layers_impl(roo_context, context, tilemap, opts, viewport);
  }
} // namespace Pixils::Tilemap
