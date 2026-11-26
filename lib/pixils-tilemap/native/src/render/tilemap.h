#ifndef PIXILS_TILEMAP__RENDER__TILEMAP_H
#define PIXILS_TILEMAP__RENDER__TILEMAP_H

#include <pixils/context.h>

#include <roo/context.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  struct Viewport;

  /**
   * @brief Select how one tilemap render pass applies zoom.
   *
   * TILES draws each cell at the requested zoom. TILEMAP renders visible cells
   * at natural tile size and scales their combined image.
   */
  enum class ScalingMode
  {
    TILES,
    TILEMAP
  };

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
   *   `:zoom`, `:target-rect`, `:scaling`, `:hidden-layers`, `:tilesets`, and
   *   `:prepared-tilesets` participate in native rendering. `:show-grid?`
   *   accepts `true` for the native default grid color, `false` or `nil` to
   *   omit the grid, or a Pixils color value for a custom grid color.
   * @param viewport Native geometry read once for this render pass.
   * @param scaling Selects direct tile drawing or viewport compositing.
   * @return `true` after native rendering, including an empty effective layer
   *   sequence. Unsupported layers and tile references are ignored.
   */
  bool render_layers(Roo::Context& roo_context,
                     Pixils::RenderContext& context,
                     const Roo::sptr_val& tilemap,
                     const Roo::sptr_val& opts,
                     const Viewport& viewport,
                     ScalingMode scaling);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__RENDER__TILEMAP_H */
