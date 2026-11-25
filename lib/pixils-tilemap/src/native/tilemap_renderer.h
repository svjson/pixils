#ifndef PIXILS_TILEMAP__RENDERER_H
#define PIXILS_TILEMAP__RENDERER_H

#include <pixils/context.h>

#include <roo/context.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  struct Viewport;

  /**
   * @brief Draw a resolved tile at the requested placement.
   *
   * `:pos` places a tile at its intrinsic size; `:rect` supplies a tile-cell
   * area. `:zoom` defaults to 1. Both placements use the native tile-type
   * renderer, including image backgrounds and invalid-tile markers. A nil
   * tile draws nothing.
   *
   * @param roo_context Active Roo context for image draw options.
   * @param context Active renderer and asset registry.
   * @param tile Resolved tile definition, or nil.
   * @param opts Normalized options with a host point or rect placement.
   * @return Nil after drawing or skipping the tile.
   */
  Roo::sptr_val render_tile(Roo::Context& roo_context,
                            Pixils::RenderContext& context,
                            const Roo::sptr_val& tile,
                            const Roo::sptr_val& opts);

  /**
   * @brief Resolve a tile reference in one tileset.
   *
   * Numeric indices clamp to the tileset. An absent or unknown reference
   * resolves to nil.
   *
   * @param tileset Tileset map with an ordered `:tiles` sequence.
   * @param tile_ref Tile ID or numeric index in the tileset.
   * @return Resolved tile definition, or nil when no tile matches.
   */
  Roo::sptr_val resolve_tile(const Roo::sptr_val& tileset,
                             const Roo::sptr_val& tile_ref);

  /**
   * @brief Render the effective tilemap layer sequence with native tile traversal.
   *
   * Supports prepared tile-definition stacks, tile-reference stacks, and
   * ordinary `:data-kind :tile-ref` or `:terrain` layers. Tile refs resolve
   * from `:prepared-tilesets` when given, otherwise from tilemap `:tilesets`
   * followed by option `:tilesets`. A cell may override its layer tileset with
   * `{:tileset id :tile ref}`.
   *
   * @param roo_context Active Roo context used for executable tile
   *   substitution render options.
   * @param context Active renderer, asset registry, clip state, and render
   *   target. This function preserves any temporary target and clip changes.
   * @param tilemap Tilemap map containing dimensions, tile size, layers, and
   *   usually tilesets.
   * @param opts Render options. `:layers` replaces tilemap layers; `:offset`,
   *   `:zoom`, `:target-rect`, `:hidden-layers`, `:tilesets`, and
   *   `:prepared-tilesets` participate in native rendering. `:show-grid?`
   *   accepts `true` for the native default grid color, `false` or `nil` to
   *   omit the grid, or a Pixils color value for a custom grid color.
   * @param viewport Native geometry read once for this render pass.
   * @return `true` after native rendering, including an empty effective layer
   *   sequence. Unsupported layers and tile references are ignored.
   */
  bool render_layers(Roo::Context& roo_context,
                     Pixils::RenderContext& context,
                     const Roo::sptr_val& tilemap,
                     const Roo::sptr_val& opts,
                     const Viewport& viewport);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__RENDERER_H */
