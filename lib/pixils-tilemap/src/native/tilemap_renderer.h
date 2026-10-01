#ifndef PIXILS_TILEMAP__RENDERER_H
#define PIXILS_TILEMAP__RENDERER_H

#include <pixils/context.h>

#include <roo/context.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  /**
   * @brief Draw one sprite or image tile from a tileset.
   *
   * Numeric references clamp to the available tile range. Missing references
   * and tile types other than sprite or image do not draw. A valid sprite
   * source rectangle overrides any `:source` in the render options.
   *
   * @param roo_context Active Roo context used to draw the image.
   * @param tileset Tileset map with an ordered `:tiles` sequence.
   * @param tile_ref Tile ID or numeric index in the tileset.
   * @param render_opts Image render options, a point, or nil.
   * @return Nil after drawing or skipping the tile.
   */
  Roo::sptr_val render_tile(Roo::Context& roo_context,
                            const Roo::sptr_val& tileset,
                            const Roo::sptr_val& tile_ref,
                            const Roo::sptr_val& render_opts);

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
   * @return `true` after native rendering, including an empty effective layer
   *   sequence. Unsupported layers and tile references are ignored.
   */
  bool render_layers(Roo::Context& roo_context,
                     Pixils::RenderContext& context,
                     const Roo::sptr_val& tilemap,
                     const Roo::sptr_val& opts);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__RENDERER_H */
