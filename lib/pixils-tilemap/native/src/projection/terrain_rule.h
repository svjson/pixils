#ifndef PIXILS_TILEMAP__PROJECTION__TERRAIN_RULE_H
#define PIXILS_TILEMAP__PROJECTION__TERRAIN_RULE_H

#include "terrain_set.h"

#include <roo/runtime/value.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace Pixils::Tilemap
{
  /**
   * @brief Decoded output layer of a terrain stamp rule.
   *
   * Tile, mask, and overlay rows preserve the source definition. A nil tileset
   * inherits the ruleset's output tileset when the output is applied.
   */
  struct OutputLayer
  {
    Roo::sptr_val source = Roo::Constant::NIL;
    Roo::sptr_val id = Roo::Constant::NIL;
    Roo::sptr_val label = Roo::Constant::NIL;
    Roo::sptr_val target_layer = Roo::Constant::NIL;
    Roo::sptr_val tileset = Roo::Constant::NIL;
    std::vector<std::vector<Roo::sptr_val>> tiles;
    std::vector<std::vector<Roo::sptr_val>> transition_masks;
    std::vector<std::vector<Roo::sptr_val>> transition_overlays;
  };

  /**
   * @brief Decoded terrain stamp rule and its ordered outputs.
   *
   * Directional conditions retain their Roo values for matching. The anchor
   * and exclusive flag control how a matching rule is applied by the projection.
   */
  struct TerrainStampRule
  {
    Roo::sptr_val source = Roo::Constant::NIL;
    Roo::sptr_val id = Roo::Constant::NIL;
    Roo::sptr_val center = Roo::Constant::NIL;
    Roo::sptr_val output = Roo::Constant::NIL;
    std::unordered_map<std::string, Roo::sptr_val> match;
    std::vector<OutputLayer> output_layers;
    int anchor_x = 0;
    int anchor_y = 0;
    bool exclusive = false;
  };

  /**
   * @brief Decoded terrain stamp ruleset for one projection pass.
   *
   * Unit dimensions come from the referenced terrain set. Source-layer
   * selectors and rules retain their definition order.
   */
  struct TerrainStampRuleset
  {
    Roo::sptr_val source = Roo::Constant::NIL;
    Roo::sptr_val id = Roo::Constant::NIL;
    Roo::sptr_val label = Roo::Constant::NIL;
    Roo::sptr_val terrain_set = Roo::Constant::NIL;
    Roo::sptr_val output_tileset = Roo::Constant::NIL;
    Roo::sptr_val source_layer = Roo::Constant::NIL;
    std::vector<Roo::sptr_val> source_layers;
    int unit_w = 1;
    int unit_h = 1;
    std::vector<TerrainStampRule> rules;
  };

  /**
   * @brief One positioned output of a decoded terrain stamp rule.
   *
   * The tile, transition mask, and transition overlay are parallel values at
   * the same output position. Nil values indicate absent outputs.
   */
  struct OutputEntry
  {
    int x = 0;
    int y = 0;
    Roo::sptr_val tile = Roo::Constant::NIL;
    Roo::sptr_val mask_ref = Roo::Constant::NIL;
    Roo::sptr_val overlay_ref = Roo::Constant::NIL;
  };

  /**
   * @brief Read the terrain identity of a source cell.
   *
   * @param cell Terrain ID or cell map containing `:terrain`.
   * @return The terrain ID, or the original scalar cell value.
   */
  Roo::sptr_val terrain_cell_value(const Roo::sptr_val& cell);

  /**
   * @brief Decode one terrain stamp rule.
   *
   * Directional conditions and output layers retain source order. The anchor
   * defaults to the origin when no coordinates are provided.
   *
   * @param value Source rule definition.
   * @return Decoded rule with its output layers.
   */
  TerrainStampRule terrain_stamp_rule_from_value(const Roo::sptr_val& value);

  /**
   * @brief Decode one terrain stamp ruleset.
   *
   * Unit dimensions come from the referenced terrain set when available.
   *
   * @param value Source ruleset definition.
   * @param terrain_sets Decoded terrain sets indexed by ID.
   * @return Decoded ruleset with its ordered rules.
   */
  TerrainStampRuleset terrain_stamp_ruleset_from_value(
    const Roo::sptr_val& value,
    const std::unordered_map<std::string, TerrainSet>& terrain_sets);

  /**
   * @brief Decode terrain stamp rulesets in source order.
   *
   * Rulesets of other kinds are skipped. Terrain-set dimensions are copied
   * into each decoded ruleset when its terrain set exists.
   *
   * @param rulesets Source ruleset definitions.
   * @param terrain_sets Decoded terrain sets indexed by ID.
   * @return Terrain stamp rulesets in their original order.
   */
  std::vector<TerrainStampRuleset> terrain_stamp_rulesets(
    const Roo::sptr_val& rulesets,
    const std::unordered_map<std::string, TerrainSet>& terrain_sets);

  /**
   * @brief Determine whether a ruleset selects a source layer.
   *
   * Explicit source-layer selectors take precedence. Without selectors, the
   * ruleset applies to terrain layers using its terrain set.
   *
   * @param ruleset Decoded ruleset to test.
   * @param layer Source layer with an ID, data kind, and terrain-set reference.
   * @return True when the ruleset applies to the layer.
   */
  bool ruleset_applies_to_layer(const TerrainStampRuleset& ruleset,
                                const Roo::sptr_val& layer);

  /**
   * @brief Match a terrain stamp rule at a source cell.
   *
   * The center must match, followed by every defined directional condition.
   * Neighboring cells honor terrain-rule overrides for the ruleset's terrain set.
   *
   * @param rows Source terrain cells.
   * @param ruleset Ruleset that supplies unit size and terrain-set identity.
   * @param rule Rule to match.
   * @param x Source-space cell x coordinate.
   * @param y Source-space cell y coordinate.
   * @return True when the center and directional conditions match.
   */
  bool terrain_rule_matches(const std::vector<std::vector<Roo::sptr_val>>& rows,
                            const TerrainStampRuleset& ruleset,
                            const TerrainStampRule& rule,
                            int x,
                            int y);

  /**
   * @brief Select the effective tileset of a rule output layer.
   *
   * @param ruleset Ruleset providing the default output tileset.
   * @param output_layer Output layer that may override the tileset.
   * @return The output layer's tileset, or the ruleset default.
   */
  Roo::sptr_val terrain_stamp_output_tileset(const TerrainStampRuleset& ruleset,
                                             const OutputLayer& output_layer);

  /**
   * @brief Expand a rule output layer into positioned entries.
   *
   * Unit-sized rules use the anchor position. Larger terrain units traverse
   * every tile position in output row order.
   *
   * @param ruleset Ruleset supplying terrain-unit dimensions.
   * @param rule Rule supplying the output anchor.
   * @param output_layer Output layer containing tile, mask, and overlay rows.
   * @return Entries in output traversal order.
   */
  std::vector<OutputEntry> output_entries(const TerrainStampRuleset& ruleset,
                                          const TerrainStampRule& rule,
                                          const OutputLayer& output_layer);

  /**
   * @brief Find an opposing terrain for a matched rule at a source cell.
   *
   * Matching neighbors are considered in compass order. If none supplies an
   * opposing terrain, a terrain explicitly named in the rule is used.
   *
   * @param source_rows Source terrain cells.
   * @param ruleset Ruleset supplying unit size and terrain-set identity.
   * @param rule Matched rule whose conditions are inspected.
   * @param x Source-space cell x coordinate.
   * @param y Source-space cell y coordinate.
   * @return Opposing terrain ID, or nil when none is available.
   */
  Roo::sptr_val first_opposing_terrain_at(
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const TerrainStampRuleset& ruleset,
    const TerrainStampRule& rule,
    int x,
    int y);
} // namespace Pixils::Tilemap

#endif /* PIXILS_TILEMAP__PROJECTION__TERRAIN_RULE_H */
