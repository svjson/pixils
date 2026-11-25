#ifndef PIXILS_TILEMAP__GRID_RENDERER_H
#define PIXILS_TILEMAP__GRID_RENDERER_H

#include <pixils/context.h>

#include <roo/context.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  struct Viewport;

  /**
   * @brief Draw the optional grid over the current tilemap viewport.
   *
   * `:show-grid?` accepts false or nil to omit the grid, true for the native
   * default color, and a Pixils color for a custom grid. The active renderer
   * clip is respected, and the line positions use the viewport's rendered
   * offset and scaled tile dimensions.
   *
   * @param roo_context Roo context used to coerce a custom grid color.
   * @param context Active SDL renderer and clip state.
   * @param opts Render options containing `:show-grid?`.
   * @param viewport Map bounds, visible ranges, offset, and scaled tile size.
   */
  void draw_grid_overlay(Roo::Context& roo_context,
                         Pixils::RenderContext& context,
                         const Roo::sptr_val& opts,
                         const Viewport& viewport);

  /**
   * @brief Draw the grid within the viewport target rectangle.
   *
   * Intersects the current clip with the target rectangle when one is set,
   * and restores the previous clip after drawing or an exception.
   *
   * @param roo_context Roo context used to coerce a custom grid color.
   * @param context Active SDL renderer and clip state.
   * @param opts Render options containing `:show-grid?`.
   * @param viewport Map bounds and optional target rectangle.
   */
  void draw_grid_overlay_with_target_clip(Roo::Context& roo_context,
                                          Pixils::RenderContext& context,
                                          const Roo::sptr_val& opts,
                                          const Viewport& viewport);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__GRID_RENDERER_H */
