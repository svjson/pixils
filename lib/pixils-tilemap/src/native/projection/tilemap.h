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

  /**
   * @brief Diagnose terrain-rule transition-mask materialization.
   *
   * @param tilemap Source map to inspect.
   * @param opts Optional layer, terrain-set, ruleset, mask-set, and tileset
   *   overrides.
   * @return A diagnostic map with aggregate counts and one entry per matched
   *   transition output; nil when tilemap is invalid.
   */
  Roo::sptr_val transition_mask_diagnostics(const Roo::sptr_val& tilemap,
                                            const Roo::sptr_val& opts);

  /**
   * @brief Resolve one terrain-rule transition tile definition.
   *
   * @param request Map containing `:tilemap`, `:source-layer`, `:ruleset`,
   *   `:rule`, `:mask`, and `:source-position`.
   * @return The generated tile definition, or nil when the request cannot
   *   resolve a complete transition.
   */
  Roo::sptr_val transition_tile_definition(const Roo::sptr_val& request);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__PROJECTION__TILEMAP_H */
