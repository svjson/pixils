#ifndef PIXILS_TILEMAP__QUERY__LAYER_CELLS_H
#define PIXILS_TILEMAP__QUERY__LAYER_CELLS_H

#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  /**
   * @brief Find source-layer cells selected by tilemap query options.
   *
   * @param tilemap Source map whose `:layers` are searched.
   * @param opts Selectors for `:layers`, `:role`, `:data-kind`, and
   *   `:tile-refs`; `:include-empty?` includes nil cells.
   * @return A vector of matches with position, layer id/index, and tile ref;
   *   nil when tilemap is not a map.
   */
  Roo::sptr_val find_layer_cells(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__QUERY__LAYER_CELLS_H */
