#ifndef PIXILS_TILEMAP__FRACTIONAL_RENDERER_H
#define PIXILS_TILEMAP__FRACTIONAL_RENDERER_H

#include "tilemap_viewport.h"
#include <pixils/context.h>

#include <functional>

namespace Pixils::Tilemap
{
  /**
   * @brief Render a fractional zoom through an integral-size source texture.
   *
   * Selects a source zoom with whole-pixel cells, reuses or grows the texture
   * in the render context's asset registry, draws the source viewport, and
   * scales it into the target rectangle. The cache survives render passes as
   * long as the asset registry does. The renderer's target, viewport, and clip
   * are restored after source drawing, including when that drawing throws.
   *
   * The caller owns layer selection and tile lookup. Overhang padding is
   * measured in unscaled cells, so the source viewport uses the caller's
   * padding unchanged. `draw_source` runs with the cache texture as render
   * target and receives that padded viewport.
   *
   * @param context Active renderer and asset registry.
   * @param viewport Requested fractional-zoom viewport.
   * @param padding Cell overhang padding computed from the selected layers.
   * @param draw_source Draw the selected layers at the source viewport.
   * @return True after rendering, including an empty clip; false when the
   *   fractional path cannot be used and ordinary rendering should continue.
   */
  bool render_fractional_viewport(Pixils::RenderContext& context,
                                  const Viewport& viewport,
                                  const DrawRangePadding& padding,
                                  const std::function<void(const Viewport&)>& draw_source);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__FRACTIONAL_RENDERER_H */
