#ifndef PIXILS_TILEMAP__RENDER__VIEWPORT_COMPOSITOR_H
#define PIXILS_TILEMAP__RENDER__VIEWPORT_COMPOSITOR_H

#include "viewport.h"
#include <pixils/context.h>

#include <functional>

namespace Pixils::Tilemap
{
  /**
   * @brief Render a viewport into a texture and scale it onto the current target.
   *
   * The viewport is drawn at the tilemap's natural tile size. The texture
   * survives render passes in the render context's asset registry and grows
   * when needed. The previous target, viewport, and clip are restored after
   * drawing, including when it throws.
   *
   * The caller owns layer selection and tile lookup. Overhang padding is
   * measured in unscaled cells, so the source viewport uses the caller's
   * padding unchanged. `draw_source` runs with the cache texture as render
   * target and receives that padded viewport.
   *
   * @param context Active renderer and asset registry.
   * @param viewport Requested destination viewport.
   * @param padding Cell overhang padding computed from the selected layers.
   * @param draw_source Draw the selected layers at the source viewport.
   * @return True after rendering, including an empty clip; false when the
   *   viewport cannot be composited or a usable texture is unavailable.
   */
  bool render_composited_viewport(Pixils::RenderContext& context,
                                  const Viewport& viewport,
                                  const DrawRangePadding& padding,
                                  const std::function<void(const Viewport&)>& draw_source);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__RENDER__VIEWPORT_COMPOSITOR_H */
