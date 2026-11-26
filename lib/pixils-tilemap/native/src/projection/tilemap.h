#ifndef PIXILS_TILEMAP__PROJECTION__TILEMAP_H
#define PIXILS_TILEMAP__PROJECTION__TILEMAP_H

#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  /**
   * @brief Prepare a complete tilemap projection for rendering.
   *
   * @param tilemap Source map, including its layers, terrain sets, rulesets,
   *   masks, and tile definitions.
   * @param opts Optional source overrides and materialization directives.
   * @return A render map with ordinary tile-ref layers and any generated
   *   transition tilesets; nil when tilemap is not a map or has invalid bounds.
   */
  Roo::sptr_val prepare_tilemap(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts);

  /**
   * @brief Prepare a clamped tilemap region for rendering.
   *
   * @param tilemap Source map as accepted by prepare_tilemap.
   * @param rect Requested source-space rectangle map with `:x`, `:y`, `:w`,
   *   and `:h`.
   * @param opts Optional source overrides and materialization directives.
   * @return A partial render map whose `:origin` and `:source-rect` identify
   *   the clamped region, or nil for an invalid tilemap.
   */
  Roo::sptr_val prepare_region(const Roo::sptr_val& tilemap,
                               const Roo::sptr_val& rect,
                               const Roo::sptr_val& opts);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__PROJECTION__TILEMAP_H */
