#ifndef PIXILS_TILEMAP__BINDING__RENDER_NAMESPACE_H
#define PIXILS_TILEMAP__BINDING__RENDER_NAMESPACE_H

#include "render/tilemap.h"
#include <roo/exec.h>
#include <roo/host/object.h>
#include <roo/namespace.h>
#include <string_view>

namespace Pixils::Tilemap::Script
{
  inline constexpr std::string_view NS__PIXILS__TILEMAP__RENDER_IMPL =
    "pixils.tilemap.render-impl";

  namespace HostType
  {
    HOST_TYPE(RENDER_PREPARATION, "HRenderPreparation");
  }

  NATIVE_ADAPTER(RenderPreparationAdapter, RenderPreparation);

  namespace Function
  {
    /**
     * @brief Prepare tile lookup and draw bounds for repeated renders.
     *
     * @param tilemap Tilemap whose current layers and tile size are prepared.
     * @param options Tileset, terrain, and substitution options used for drawing.
     * @return Caller-owned native render preparation.
     */
    FUNC(PrepareRender, prepare);

    /*!
     * @brief Draw one tile from a definition or a tileset reference.
     *
     * The two-argument form accepts a tile definition. The three-argument
     * form resolves a tile ID or clamped numeric index in a tileset. Both
     * forms use the same tile drawing rules. Options require exactly one of
     * `:pos` (natural-size placement) or `:rect` (tile-cell placement).
     * `:zoom` defaults to 1.
     *
     * @param tile Tile definition for the two-argument form.
     * @param tileset Tileset for the three-argument form.
     * @param tile_ref Tile ID or numeric index for the three-argument form.
     * @param opts Placement and drawing options.
     * @return Nil after drawing or skipping an absent tile.
     */
    FUNC(RenderTileBang, render_tile, render_tile_ref);

    /*!
     * @brief Render selected tilemap layers through the native renderer.
     *
     * Usage:
     * @code
     * (render-layers! tilemap {:offset {:x 12 :y 24}
     *                          :zoom 2})
     * @endcode
     *
     * The `:offset` option accepts a Pixils point or a compatible map and
     * defaults to `(0, 0)`. The renderer draws every supported layer and tile
     * form in the selected order. Unsupported entries are skipped without
     * aborting the render pass.
     *
     * | Arg     | Description                                        |
     * | ------- | -------------------------------------------------- |
     * | tilemap | Tilemap map with dimensions, layers, and tilesets. |
     * | options | Render options with layer selection and offset.    |
     *
     * @return `true` after the native render pass.
     */
    FUNC(RenderLayersBang, render_layers);
  } // namespace Function

  /**
   * @brief Bind native tilemap rendering as `pixils.tilemap.render-impl`.
   *
   * The temporary namespace name avoids the existing Roo
   * `pixils.tilemap.render` namespace until its remaining API moves.
   */
  class RenderNamespace : public Roo::Namespace
  {
   public:
    RenderNamespace();
  };
} // namespace Pixils::Tilemap::Script

#endif /* PIXILS_TILEMAP__BINDING__RENDER_NAMESPACE_H */
