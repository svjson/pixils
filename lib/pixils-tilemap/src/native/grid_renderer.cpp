#include "grid_renderer.h"

#include "tilemap_viewport.h"
#include <pixils/binding/color_namespace.h>
#include <pixils/color.h>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_render.h>
#include <optional>
#include <roo/runtime/dict.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  namespace
  {
    const Pixils::Color DEFAULT_GRID_COLOR{0x12, 0x15, 0x18};

    std::optional<Pixils::Color> grid_color(Roo::Context& roo_context,
                                            const Roo::sptr_val& opts)
    {
      auto value = Roo::Dict::get_property(*opts, "show-grid?");
      if (!value || value->type == Roo::Value::Type::NIL ||
          (value->type == Roo::Value::Type::BOOL && !Roo::is_truthy(*value)))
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

    int grid_line_position(int index, int max_count, int edge, int offset)
    {
      int position = edge - offset;
      return index == max_count ? position - 1 : position;
    }

  } // namespace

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

    SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(rc.renderer, color->r, color->g, color->b, color->a);

    int y_start = grid_line_position(input.ranges.y.start,
                                     input.map_height,
                                     cell_y_edge(input, input.ranges.y.start),
                                     input.render_offset.y);
    int y_end = grid_line_position(input.ranges.y.end,
                                   input.map_height,
                                   cell_y_edge(input, input.ranges.y.end),
                                   input.render_offset.y);
    for (int index = input.ranges.x.start; index <= input.ranges.x.end; index++)
    {
      int x = grid_line_position(index,
                                 input.map_width,
                                 cell_x_edge(input, index),
                                 input.render_offset.x);
      SDL_RenderLine(rc.renderer, x, y_start, x, y_end);
    }

    int x_start = grid_line_position(input.ranges.x.start,
                                     input.map_width,
                                     cell_x_edge(input, input.ranges.x.start),
                                     input.render_offset.x);
    int x_end = grid_line_position(input.ranges.x.end,
                                   input.map_width,
                                   cell_x_edge(input, input.ranges.x.end),
                                   input.render_offset.x);
    for (int index = input.ranges.y.start; index <= input.ranges.y.end; index++)
    {
      int y = grid_line_position(index,
                                 input.map_height,
                                 cell_y_edge(input, index),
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

} // namespace Pixils::Tilemap
