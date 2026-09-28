#ifndef PIXILS_TILEMAP__BINDING__QUERY_NAMESPACE_H
#define PIXILS_TILEMAP__BINDING__QUERY_NAMESPACE_H

#include <roo/exec.h>
#include <roo/namespace.h>
#include <string_view>

namespace Pixils::Tilemap::Script
{
  inline constexpr std::string_view NS__PIXILS__TILEMAP__QUERY = "pixils.tilemap.query";

  namespace Function
  {
    /*!
     * @brief Find tilemap cells matching layer and tile selectors.
     *
     * Usage:
     * @code
     * (find-layer-cells tilemap {:role :source
     *                            :tile-refs [:door]})
     * @endcode
     *
     * A result entry identifies its source position, layer ID and index, and
     * tile reference. Selectors may constrain layers, roles, data kinds, tile
     * refs, and whether empty cells are included.
     *
     * | Arg     | Description                                       |
     * | ------- | ------------------------------------------------- |
     * | tilemap | Source tilemap map whose layers are searched.     |
     * | options | Layer and tile selectors.                         |
     *
     * @return A vector of matching cell maps.
     */
    FUNC(FindLayerCells, find_layer_cells);
  } // namespace Function

  /**
   * @brief Bind tilemap queries as `pixils.tilemap.query`.
   *
   * Queries select information from a tilemap without deriving render output
   * or changing the map.
   */
  class QueryNamespace : public Roo::Namespace
  {
   public:
    QueryNamespace();
  };
} // namespace Pixils::Tilemap::Script

#endif /* PIXILS_TILEMAP__BINDING__QUERY_NAMESPACE_H */
