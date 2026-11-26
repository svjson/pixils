#ifndef PIXILS_TILEMAP__PROJECTION__TRANSITION_H
#define PIXILS_TILEMAP__PROJECTION__TRANSITION_H

#include "terrain_rule.h"

#include <roo/runtime/value.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace Pixils::Tilemap
{
  /**
   * @brief Tile definitions indexed by tileset and tile ID for one operation.
   *
   * The index borrows Roo values from the source tilesets. Later definitions
   * with a repeated tile ID replace earlier ones in the same tileset.
   */
  using TileDefinitionsByTileset =
    std::unordered_map<std::string, std::unordered_map<std::string, Roo::sptr_val>>;

  /**
   * @brief Index source tile definitions for transition construction.
   *
   * @param tilesets Source tileset definitions.
   * @return Per-operation index keyed by tileset and tile ID.
   */
  TileDefinitionsByTileset tile_definitions_by_tileset(const Roo::sptr_val& tilesets);

  /**
   * @brief Reference a generated transition tile.
   *
   * @param tile Generated transition definition with an ID.
   * @return Tile reference in the generated transition tileset.
   */
  Roo::sptr_val transition_tile_ref(const Roo::sptr_val& tile);

  /**
   * @brief Resolve an overlay output as a tile reference.
   *
   * A scalar overlay uses the effective output tileset. A map may name its
   * tileset and uses `:tile-ref` when `:tile` is absent.
   *
   * @param ruleset Ruleset supplying the default output tileset.
   * @param output_layer Output layer that may override the tileset.
   * @param overlay_ref Scalar or map overlay reference.
   * @return Complete tile reference, or nil for an absent overlay.
   */
  Roo::sptr_val transition_overlay_ref(const TerrainStampRuleset& ruleset,
                                       const OutputLayer& output_layer,
                                       const Roo::sptr_val& overlay_ref);

  /**
   * @brief Construct a transition-mask tile at a source position.
   *
   * The base and opposing terrain previews, mask source, tile definitions,
   * and properties are resolved as the rule is applied.
   *
   * @param tilemap Source tilemap supplying natural tile size.
   * @param mask_sets Mask-set definitions.
   * @param tile_defs Tile definitions indexed for this operation.
   * @param terrain_set Borrowed decoded terrain set, or null when absent.
   * @param source_rows Source terrain cells.
   * @param ruleset Matched terrain stamp ruleset.
   * @param rule Matched terrain stamp rule.
   * @param mask_ref Transition mask reference.
   * @param source_x Source-space cell x coordinate.
   * @param source_y Source-space cell y coordinate.
   * @return Generated tile definition, or nil when required sources are absent.
   */
  Roo::sptr_val transition_tile_definition(
    const Roo::sptr_val& tilemap,
    const Roo::sptr_val& mask_sets,
    const TileDefinitionsByTileset& tile_defs,
    const TerrainSet* terrain_set,
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const TerrainStampRuleset& ruleset,
    const TerrainStampRule& rule,
    const Roo::sptr_val& mask_ref,
    int source_x,
    int source_y);

  /**
   * @brief Construct a transition-overlay tile at a source position.
   *
   * @param tilemap Source tilemap supplying natural tile size.
   * @param tile_defs Tile definitions indexed for this operation.
   * @param terrain_set Borrowed decoded terrain set, or null when absent.
   * @param source_rows Source terrain cells.
   * @param ruleset Matched terrain stamp ruleset.
   * @param rule Matched terrain stamp rule.
   * @param output_layer Rule output containing the overlay.
   * @param overlay_ref Overlay tile reference.
   * @param source_x Source-space cell x coordinate.
   * @param source_y Source-space cell y coordinate.
   * @return Generated tile definition, or nil when required sources are absent.
   */
  Roo::sptr_val transition_overlay_tile_definition(
    const Roo::sptr_val& tilemap,
    const TileDefinitionsByTileset& tile_defs,
    const TerrainSet* terrain_set,
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const TerrainStampRuleset& ruleset,
    const TerrainStampRule& rule,
    const OutputLayer& output_layer,
    const Roo::sptr_val& overlay_ref,
    int source_x,
    int source_y);

  /**
   * @brief Diagnose terrain-rule transition-mask construction.
   *
   * @param tilemap Source map to inspect.
   * @param opts Optional layer, terrain-set, ruleset, mask-set, and tileset
   *   overrides.
   * @return Diagnostic map with counts and one entry per matched mask output;
   *   nil when the tilemap is invalid.
   */
  Roo::sptr_val transition_mask_diagnostics(const Roo::sptr_val& tilemap,
                                            const Roo::sptr_val& opts);

  /**
   * @brief Construct one requested terrain-rule transition tile.
   *
   * @param request Map containing `:tilemap`, `:source-layer`, `:ruleset`,
   *   `:rule`, `:mask`, and `:source-position`.
   * @return Generated tile definition, or nil when required sources are absent.
   */
  Roo::sptr_val transition_tile_definition(const Roo::sptr_val& request);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__PROJECTION__TRANSITION_H */
