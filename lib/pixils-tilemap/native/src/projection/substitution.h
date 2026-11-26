#ifndef PIXILS_TILEMAP__PROJECTION__SUBSTITUTION_H
#define PIXILS_TILEMAP__PROJECTION__SUBSTITUTION_H

#include <roo/runtime/value.h>
#include <vector>

namespace Pixils::Tilemap
{
  /**
   * @brief Apply tile-ref substitution rules to projected layers.
   *
   * Rules come from the render options or tilemap, followed by tile-defined
   * substitutions in the effective tilesets. Selection uses source-space
   * coordinates so a prepared region matches the corresponding full map.
   * Only tile-ref layers are changed; the layer sequence keeps its order.
   *
   * @param tilemap Source tilemap with optional substitution rules and tilesets.
   * @param opts Projection options that may override rules or tilesets.
   * @param layers Projected layers to update in place.
   * @param origin_x Source-space x coordinate of the first projected cell.
   * @param origin_y Source-space y coordinate of the first projected cell.
   */
  void substitute_tile_refs(const Roo::sptr_val& tilemap,
                            const Roo::sptr_val& opts,
                            std::vector<Roo::sptr_val>& layers,
                            int origin_x,
                            int origin_y);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__PROJECTION__SUBSTITUTION_H */
