#ifndef PIXILS_TILEMAP__TILE_RENDERER_H
#define PIXILS_TILEMAP__TILE_RENDERER_H

#include "tilemap_viewport.h"
#include <pixils/context.h>

#include <roo/context.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  /**
   * @brief Draw one resolved tile definition in a tile cell.
   *
   * Dispatches color, image, sprite, and transition tile definitions. Image
   * tiles fill their background and missing definitions draw the missing-tile
   * marker. Transition textures are composed at their source tile size and
   * cached in the render context's asset registry.
   *
   * @param context Active renderer and asset registry.
   * @param tile Tile definition to draw.
   * @param rect Destination tile cell.
   * @param zoom Scale used for explicit tile draw offsets and dimensions.
   */
  void draw_tile(Pixils::RenderContext& context,
                 const Roo::sptr_val& tile,
                 const Pixils::Rect& rect,
                 double zoom);

  /**
   * @brief Draw a tile with optional Roo image render options.
   *
   * Image and sprite options are passed to `pixils.render/image!`. Transition
   * tiles apply the options to their overlay. A nil options value uses the
   * direct tile drawing path.
   *
   * @param roo_context Active Roo context for image rendering.
   * @param context Active renderer and asset registry.
   * @param tile Tile definition to draw.
   * @param rect Destination tile cell.
   * @param zoom Scale used for explicit tile draw offsets and dimensions.
   * @param render_opts Roo image render options or nil.
   */
  void draw_tile(Roo::Context& roo_context,
                 Pixils::RenderContext& context,
                 const Roo::sptr_val& tile,
                 const Pixils::Rect& rect,
                 double zoom,
                 const Roo::sptr_val& render_opts);

  /**
   * @brief Calculate cell-range padding for a tile drawn outside its cell.
   *
   * Only image and sprite tiles with explicit draw geometry contribute. The
   * result lets layer traversal include cells whose drawings extend into the
   * visible viewport.
   *
   * @param context Active renderer and asset registry for source dimensions.
   * @param tile Tile definition to inspect.
   * @param viewport Current render geometry and unscaled tile dimensions.
   * @return Additional cell counts needed on each side of the viewport.
   */
  DrawRangePadding draw_range_padding_for_tile(Pixils::RenderContext& context,
                                               const Roo::sptr_val& tile,
                                               const Viewport& viewport);

  /**
   * @brief Draw a resolved tile at a point or into a destination rectangle.
   *
   * `:pos` places a tile at its intrinsic size; `:rect` supplies a tile-cell
   * area. `:zoom` defaults to 1. A nil tile draws nothing.
   *
   * @param roo_context Active Roo context for image render options.
   * @param context Active renderer and asset registry.
   * @param tile Resolved tile definition, or nil.
   * @param opts Normalized options with a host point or rect placement.
   * @return Nil after drawing or skipping the tile.
   */
  Roo::sptr_val render_tile(Roo::Context& roo_context,
                            Pixils::RenderContext& context,
                            const Roo::sptr_val& tile,
                            const Roo::sptr_val& opts);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__TILE_RENDERER_H */
