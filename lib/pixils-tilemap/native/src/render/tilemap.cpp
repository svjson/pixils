#include "tilemap.h"

#include "grid.h"
#include "tile.h"
#include "tile_lookup.h"
#include "viewport.h"
#include "viewport_compositor.h"
#include <pixils/context.h>
#include <pixils/geom.h>

#include <SDL3/SDL_render.h>
#include <algorithm>
#include <optional>
#include <roo/context.h>
#include <roo/exec.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <stdexcept>
#include <vector>

namespace Pixils::Tilemap
{
  namespace
  {
    bool hidden_layer_index(const Roo::sptr_val& hidden, int index)
    {
      if (!hidden || (hidden->type != Roo::Value::Type::VECTOR &&
                      hidden->type != Roo::Value::Type::LIST))
      {
        return false;
      }
      for (const auto& value : Roo::get_children(*hidden))
      {
        if (value && value->type == Roo::Value::Type::NUMBER &&
            value->num().get_int() == index)
        {
          return true;
        }
      }
      return false;
    }

    bool supported_layer(const Roo::sptr_val& layer)
    {
      if (!layer || layer->type != Roo::Value::Type::MAP) return false;

      auto kind = Roo::Dict::get_property(*layer, "kind");
      if (kind->type == Roo::Value::Type::KEYWORD && kind->str() == "prepared-tile-stack")
      {
        return true;
      }

      auto data_kind = Roo::Dict::get_property(*layer, "data-kind");
      return data_kind->type == Roo::Value::Type::NIL ||
             (data_kind->type == Roo::Value::Type::KEYWORD &&
              (data_kind->str() == "tile-ref" || data_kind->str() == "terrain"));
    }

    Roo::sptr_val layer_cell(const Roo::sptr_val& tiles, int x, int y)
    {
      if (!tiles ||
          (tiles->type != Roo::Value::Type::VECTOR &&
           tiles->type != Roo::Value::Type::LIST) ||
          x < 0 || y < 0)
      {
        return Roo::Constant::NIL;
      }
      auto row = Roo::get_child(*tiles, static_cast<size_t>(y));
      if (!row ||
          (row->type != Roo::Value::Type::VECTOR && row->type != Roo::Value::Type::LIST))
      {
        return Roo::Constant::NIL;
      }
      return Roo::get_child(*row, static_cast<size_t>(x));
    }

    std::vector<Roo::sptr_val> tile_stack(const Roo::sptr_val& cell)
    {
      if (!cell ||
          (cell->type != Roo::Value::Type::VECTOR && cell->type != Roo::Value::Type::LIST))
      {
        return {};
      }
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
      DrawRangePadding padding;
      int index = 0;
      for (const auto& layer : Roo::get_children(*layers))
      {
        if (hidden_layer_index(hidden, index))
        {
          index++;
          continue;
        }

        if (!supported_layer(layer))
        {
          index++;
          continue;
        }

        auto tiles = Roo::Dict::get_property(*layer, "tiles");
        auto kind = Roo::Dict::get_property(*layer, "kind");
        bool prepared_stack =
          kind->type == Roo::Value::Type::KEYWORD && kind->str() == "prepared-tile-stack";
        if (tiles->type == Roo::Value::Type::VECTOR || tiles->type == Roo::Value::Type::LIST)
        {
          for (const auto& row : Roo::get_children(*tiles))
          {
            if (!row || (row->type != Roo::Value::Type::VECTOR &&
                         row->type != Roo::Value::Type::LIST))
            {
              continue;
            }
            for (const auto& cell : Roo::get_children(*row))
            {
              if (prepared_stack)
              {
                for (const auto& tile : tile_stack(cell))
                {
                  padding =
                    max_padding(padding, draw_range_padding_for_tile(rc, tile, input));
                }
              }
              else
              {
                for (const auto& tile : lookup.layer_cell_tiles(layer, cell))
                {
                  padding =
                    max_padding(padding, draw_range_padding_for_tile(rc, tile.tile, input));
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

      auto render_opts = Roo::Dict::get_property(*resolved.substitution, "render-opts");
      if (render_opts->type != Roo::Value::Type::FUNCTION) return render_opts;

      Roo::sptr_val render_context = Roo::map({Roo::keyword("rect"),
                                               Roo::map({Roo::keyword("x"),
                                                         Roo::number(rect.x),
                                                         Roo::keyword("y"),
                                                         Roo::number(rect.y),
                                                         Roo::keyword("w"),
                                                         Roo::number(rect.w),
                                                         Roo::keyword("h"),
                                                         Roo::number(rect.h)}),
                                               Roo::keyword("x"),
                                               Roo::number(x),
                                               Roo::keyword("y"),
                                               Roo::number(y),
                                               Roo::keyword("tile-ref"),
                                               resolved.tile_ref,
                                               Roo::keyword("stack-ref"),
                                               resolved.stack_ref,
                                               Roo::keyword("tile"),
                                               resolved.tile,
                                               Roo::keyword("layer"),
                                               resolved.layer,
                                               Roo::keyword("offset"),
                                               Roo::map({Roo::keyword("x"),
                                                         Roo::number(input.offset.x),
                                                         Roo::keyword("y"),
                                                         Roo::number(input.offset.y)}),
                                               Roo::keyword("zoom"),
                                               Roo::Value::number(input.zoom)});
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
      auto tiles = Roo::Dict::get_property(*layer, "tiles");
      auto kind = Roo::Dict::get_property(*layer, "kind");
      bool prepared_stack =
        kind->type == Roo::Value::Type::KEYWORD && kind->str() == "prepared-tile-stack";
      for (int y = input.ranges.y.start; y < input.ranges.y.end; y++)
      {
        for (int x = input.ranges.x.start; x < input.ranges.x.end; x++)
        {
          Roo::sptr_val cell = layer_cell(tiles, x, y);
          if (!cell || cell->type == Roo::Value::Type::NIL)
          {
            continue;
          }

          Pixils::Rect rect = tile_rect(input, x, y);
          if (prepared_stack)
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
              draw_tile(
                roo_context,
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

    void render_layer_sequence(Roo::Context& roo_context,
                               Pixils::RenderContext& rc,
                               const Viewport& input,
                               TileLookup& lookup,
                               const Roo::sptr_val& layers,
                               const Roo::sptr_val& hidden)
    {
      int index = 0;
      for (const auto& layer : Roo::get_children(*layers))
      {
        if (!hidden_layer_index(hidden, index) && supported_layer(layer))
        {
          render_layer(roo_context, rc, input, lookup, layer);
        }
        index++;
      }
    }

  } // namespace

  RenderPreparation::RenderPreparation(Pixils::RenderContext& rc,
                                       const Roo::sptr_val& source,
                                       const Roo::sptr_val& opts,
                                       TileDim tile_size)
    : lookup(source, opts)
    , tilemap(source)
    , tile_size(tile_size)
  {
    auto layers = Roo::Dict::get_property(*source, "layers");
    if (layers->type != Roo::Value::Type::VECTOR &&
        layers->type != Roo::Value::Type::LIST)
    {
      return;
    }
    Viewport input;
    input.tile_size = tile_size;
    padding = draw_range_padding_for_layers(rc, layers, Roo::Constant::NIL, lookup, input);
  }

  bool render_layers(Roo::Context& roo_context,
                     Pixils::RenderContext& rc,
                     const Roo::sptr_val& tilemap,
                     const Roo::sptr_val& opts,
                     const Viewport& viewport,
                     ScalingMode scaling,
                     RenderPreparation* preparation)
  {
    Viewport input = viewport;
    if (!rc.renderer) return true;
    if (scaling == ScalingMode::TILEMAP && !input.has_target_rect)
    {
      int width = 0;
      int height = 0;
      if (!SDL_GetCurrentRenderOutputSize(rc.renderer, &width, &height) || width <= 0 ||
          height <= 0)
      {
        throw std::runtime_error("tilemap scaling requires a render surface");
      }
      input.has_target_rect = true;
      input.target_rect = Pixils::Rect{0, 0, width, height};
    }
    input.ranges = render_ranges(input);
    if (preparation && preparation->tilemap.get() != tilemap.get())
    {
      throw Roo::TypeError(":preparation was created for a different tilemap");
    }
    if (preparation && (preparation->tile_size.w != input.tile_size.w ||
                        preparation->tile_size.h != input.tile_size.h))
    {
      throw Roo::TypeError(":preparation has a different tile size");
    }
    std::optional<TileLookup> local_lookup;
    if (!preparation) local_lookup.emplace(tilemap, opts);
    TileLookup& lookup = preparation ? preparation->lookup : *local_lookup;
    auto layers = Roo::Dict::get_property(*opts, "layers");
    if (!layers || layers->type == Roo::Value::Type::NIL)
    {
      layers = Roo::Dict::get_property(*tilemap, "layers");
    }
    auto hidden = Roo::Dict::get_property(*opts, "hidden-layers");
    if (!layers ||
        (layers->type != Roo::Value::Type::VECTOR && layers->type != Roo::Value::Type::LIST))
    {
      draw_grid_overlay_with_target_clip(roo_context, rc, opts, input);
      return true;
    }
    DrawRangePadding padding = preparation
                                 ? preparation->padding
                                 : draw_range_padding_for_layers(rc, layers, hidden,
                                                                 lookup, input);
    pad_render_ranges(&input, padding);

    if (scaling == ScalingMode::TILEMAP && input.zoom != 1.0)
    {
      auto draw_source = [&](const Viewport& source_input)
      {
        render_layer_sequence(roo_context, rc, source_input, lookup, layers, hidden);
      };
      if (render_composited_viewport(rc, input, padding, draw_source))
      {
        draw_grid_overlay_with_target_clip(roo_context, rc, opts, input);
        return true;
      }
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
      render_layer_sequence(roo_context, rc, input, lookup, layers, hidden);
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

} // namespace Pixils::Tilemap
