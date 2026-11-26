#ifndef PIXILS_TILEMAP__PROJECTION__TERRAIN_SET_H
#define PIXILS_TILEMAP__PROJECTION__TERRAIN_SET_H

#include <roo/runtime/value.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace Pixils::Tilemap
{
  /**
   * @brief Tile address used to preview one terrain definition.
   *
   * The tileset is inherited from the terrain set when the definition does
   * not specify one. Nil fields represent an incomplete preview.
   */
  struct TerrainPreview
  {
    Roo::sptr_val tileset = Roo::Constant::NIL;
    Roo::sptr_val tile = Roo::Constant::NIL;
  };

  /**
   * @brief Decoded terrain definitions for one projection pass.
   *
   * Definitions retain source order for preview tileset selection. The lookup
   * keeps the last definition for a repeated terrain ID.
   */
  struct TerrainSet
  {
    Roo::sptr_val id = Roo::Constant::NIL;
    Roo::sptr_val tileset = Roo::Constant::NIL;
    int unit_w = 1;
    int unit_h = 1;
    std::vector<TerrainPreview> definitions;
    std::unordered_map<std::string, TerrainPreview> by_id;
  };

  /**
   * @brief Decode terrain sets and index them by ID.
   *
   * @param terrain_sets Terrain-set definitions in source order.
   * @return Decoded sets keyed by their ID; later duplicate IDs replace earlier ones.
   */
  std::unordered_map<std::string, TerrainSet> terrain_sets_by_id(
    const Roo::sptr_val& terrain_sets);

  /**
   * @brief Find a terrain's preview tile address.
   *
   * @param terrain_set Decoded terrain set, or null when absent.
   * @param terrain_ref Terrain ID to look up.
   * @return The preview, or a preview with nil fields when no match exists.
   */
  TerrainPreview find_terrain_preview(const TerrainSet* terrain_set,
                                      const Roo::sptr_val& terrain_ref);

  /**
   * @brief Collect distinct preview tilesets in terrain-definition order.
   *
   * @param terrain_set Decoded terrain set, or null when absent.
   * @return Non-nil tileset IDs, each occurring once.
   */
  std::vector<Roo::sptr_val> collect_preview_tilesets(const TerrainSet* terrain_set);

  /**
   * @brief Make a complete tile reference for a terrain preview.
   *
   * @param terrain_set Decoded terrain set, or null when absent.
   * @param terrain_ref Terrain ID whose preview is requested.
   * @return `{:tileset id :tile id}`, or nil for a missing or incomplete preview.
   */
  Roo::sptr_val make_preview_tile_ref(const TerrainSet* terrain_set,
                                      const Roo::sptr_val& terrain_ref);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__PROJECTION__TERRAIN_SET_H */
