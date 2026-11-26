#ifndef PIXILS_TILEMAP__PROJECTION__LAYER_H
#define PIXILS_TILEMAP__PROJECTION__LAYER_H

#include "terrain_rule.h"
#include "transition.h"
#include <pixils/geom.h>

#include <roo/runtime/value.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Pixils::Tilemap
{
  /**
   * @brief Tile IDs indexed by tileset for one projection pass.
   *
   * The index records which rule output tiles resolve in the source tilesets.
   * An absent tileset definition is handled separately from an empty index.
   */
  using TileIdsByTileset = std::unordered_map<std::string, std::unordered_set<std::string>>;

  /**
   * @brief Projected layers and transition definitions from one source layer.
   *
   * Terrain layers can produce several preview layers and generated rule
   * layers. Transition tiles are collected by the whole-map projection.
   */
  struct LayerMaterialization
  {
    std::vector<Roo::sptr_val> layers;
    std::vector<Roo::sptr_val> transition_tiles;
  };

  /**
   * @brief Prepare one source layer for rendering.
   *
   * Terrain rules are applied before terrain previews are expanded into tile
   * references. Ordinary layers retain their contents, with region cropping
   * when requested. The decoded indexes and rules are borrowed for this call.
   *
   * @param rect Clamped source-space region to prepare.
   * @param partial Whether to crop and annotate output layers for a region.
   * @param show_rules Whether terrain stamp rules are enabled.
   * @param known_tilesets Whether source tilesets were explicitly supplied.
   * @param tile_ids Tile IDs indexed once for the projection pass.
   * @param tilemap Source tilemap supplying size and transition properties.
   * @param mask_sets Effective mask-set definitions.
   * @param tile_defs Tile definitions indexed once for the projection pass.
   * @param layer Source layer to prepare.
   * @param terrain_sets Decoded terrain sets indexed by ID.
   * @param rulesets Decoded terrain stamp rulesets in source order.
   * @return Render layers in output order and any generated transition tiles.
   */
  LayerMaterialization materialize_layer(
    const Pixils::Rect& rect,
    bool partial,
    bool show_rules,
    bool known_tilesets,
    const TileIdsByTileset& tile_ids,
    const Roo::sptr_val& tilemap,
    const Roo::sptr_val& mask_sets,
    const TileDefinitionsByTileset& tile_defs,
    const Roo::sptr_val& layer,
    const std::unordered_map<std::string, TerrainSet>& terrain_sets,
    const std::vector<TerrainStampRuleset>& rulesets);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__PROJECTION__LAYER_H */
