#ifndef PIXILS_TILEMAP__RENDERER_H
#define PIXILS_TILEMAP__RENDERER_H

#include <pixils/context.h>

#include <roo/context.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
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
   *   `:prepared-tilesets` participate in native rendering.
   * @return `true` after native rendering, including an empty effective layer
   *   sequence. Returns `false` before drawing if a visible layer is not a
   *   supported shape or grid rendering requires the Roo renderer.
   */
  bool render_layers(Roo::Context& roo_context,
                     Pixils::RenderContext& context,
                     const Roo::sptr_val& tilemap,
                     const Roo::sptr_val& opts);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__RENDERER_H */
