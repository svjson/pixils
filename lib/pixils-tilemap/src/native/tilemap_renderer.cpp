#include "tilemap_renderer.h"
#include "fractional_renderer.h"
#include "grid_renderer.h"
#include "tile_renderer.h"
#include "tilemap_tile_lookup.h"
#include "tilemap_viewport.h"

#include <pixils/context.h>
#include <pixils/geom.h>

#include <algorithm>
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
    DrawRangePadding padding = draw_range_padding_for_layers(rc, layers, hidden, lookup, input);
    pad_render_ranges(&input, padding);

    auto draw_source = [&](const Viewport& source_input)
    {
      int index = 0;
      for (const auto& layer : Roo::get_children(*layers))
      {
        if (!int_vector_contains(hidden, index) && supported_layer(layer))
        {
          render_layer(roo_context, rc, source_input, lookup, layer);
        }
        index++;
      }
    };

    if (input.has_target_rect && has_fractional_scaled_tile_size(input) &&
        render_fractional_viewport(rc, input, padding, draw_source))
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
