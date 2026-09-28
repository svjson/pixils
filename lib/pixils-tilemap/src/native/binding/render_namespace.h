#ifndef PIXILS_TILEMAP__BINDING__RENDER_NAMESPACE_H
#define PIXILS_TILEMAP__BINDING__RENDER_NAMESPACE_H

#include <roo/exec.h>
#include <roo/namespace.h>
#include <string_view>

namespace Pixils::Tilemap::Script
{
  inline constexpr std::string_view NS__PIXILS__TILEMAP__RENDER_IMPL =
    "pixils.tilemap.render-impl";

  namespace Function
  {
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
