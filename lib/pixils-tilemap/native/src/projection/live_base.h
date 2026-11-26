#ifndef PIXILS_TILEMAP__PROJECTION__LIVE_BASE_H
#define PIXILS_TILEMAP__PROJECTION__LIVE_BASE_H

#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  /**
   * @brief Project the base tilemap visible below a live overlay.
   *
   * @param tilemap Source map to copy and project.
   * @param opts Projection directives: base-layer identity/properties, overlay
   *   defaults, masked tile refs or positions, and tilemap properties.
   * @return The projected map with masked overlay cells and applied defaults,
   *   or nil when tilemap is not a map.
   */
  Roo::sptr_val live_base_tilemap(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__PROJECTION__LIVE_BASE_H */
