#include "terrain_rule.h"

#include <roo/exception.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Pixils::Tilemap
{
  namespace
  {
    Roo::sptr_val prop(const Roo::sptr_val& map, const std::string& key)
    {
      if (!map || map->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
      return Roo::Dict::get_property(map, Roo::keyword(key));
    }

    std::string value_name(const Roo::sptr_val& value)
    {
      if (!value || value->type == Roo::Value::Type::NIL) return "";
      std::string name = value->str();
      if (!name.empty() && name.front() == ':') name = name.substr(1);
      return name;
    }

    bool keyword_named(const Roo::sptr_val& value, const std::string& expected)
    {
      return value && value->type == Roo::Value::Type::KEYWORD &&
             value_name(value) == expected;
    }

    int int_prop(const Roo::sptr_val& map, const std::string& key, int fallback)
    {
      auto value = prop(map, key);
      if (value->type == Roo::Value::Type::NIL) return fallback;
      if (value->type != Roo::Value::Type::NUMBER)
      {
        throw Roo::TypeError(":" + key + " must be a number");
      }
      return value->num().get_int();
    }

    std::string value_key(const Roo::sptr_val& value)
    {
      if (!value || value->type == Roo::Value::Type::NIL) return "nil";
      return value->to_string();
    }

    bool same_value(const Roo::sptr_val& a, const Roo::sptr_val& b)
    {
      auto left = a ? a : Roo::Constant::NIL;
      auto right = b ? b : Roo::Constant::NIL;
      return *left == *right;
    }

    bool truthy_prop(const Roo::sptr_val& map, const std::string& key)
    {
      auto value = prop(map, key);
      return value && Roo::is_truthy(*value);
    }

    std::vector<Roo::sptr_val> seq_children(const Roo::sptr_val& value)
    {
      if (!value ||
          (value->type != Roo::Value::Type::VECTOR && value->type != Roo::Value::Type::LIST))
        return {};
      return Roo::get_children(*value);
    }

    std::vector<std::vector<Roo::sptr_val>> tile_rows(const Roo::sptr_val& tiles)
    {
      std::vector<std::vector<Roo::sptr_val>> rows;
      for (const auto& row : seq_children(tiles))
      {
        rows.push_back(seq_children(row));
      }
      return rows;
    }

    Roo::sptr_val tile_at(const std::vector<std::vector<Roo::sptr_val>>& rows, int x, int y)
    {
      if (y < 0 || y >= static_cast<int>(rows.size())) return Roo::Constant::NIL;
      const auto& row = rows[y];
      if (x < 0 || x >= static_cast<int>(row.size())) return Roo::Constant::NIL;
      return row[x];
    }

    Roo::sptr_val terrain_rule_cell_value(const Roo::sptr_val& cell,
                                          const Roo::sptr_val& terrain_set)
    {
      if (!cell || cell->type != Roo::Value::Type::MAP) return cell;
      auto as = prop(cell, "terrain-rule/as");
      if (as->type == Roo::Value::Type::NIL) return terrain_cell_value(cell);
      if (as->type == Roo::Value::Type::MAP)
      {
        auto terrain = Roo::Dict::get_property(as, terrain_set);
        return terrain->type == Roo::Value::Type::NIL ? terrain_cell_value(cell) : terrain;
      }
      return as;
    }

    Roo::sptr_val terrain_value_at(const std::vector<std::vector<Roo::sptr_val>>& rows,
                                   const TerrainStampRuleset& ruleset,
                                   const std::string& direction,
                                   int x,
                                   int y)
    {
      if (ruleset.unit_w != 1 || ruleset.unit_h != 1) return Roo::Constant::NIL;
      static const std::unordered_map<std::string, std::pair<int, int>> offsets = {
        {"nw", {-1, -1}},
        {"n", {0, -1}},
        {"ne", {1, -1}},
        {"w", {-1, 0}},
        {"e", {1, 0}},
        {"sw", {-1, 1}},
        {"s", {0, 1}},
        {"se", {1, 1}}};
      auto found = offsets.find(direction);
      auto cell = found == offsets.end()
                    ? tile_at(rows, x, y)
                    : tile_at(rows, x + found->second.first, y + found->second.second);
      return found == offsets.end() ? terrain_cell_value(cell)
                                    : terrain_rule_cell_value(cell, ruleset.terrain_set);
    }

    bool known_terrain_value(const Roo::sptr_val& value)
    {
      return value && value->type != Roo::Value::Type::NIL &&
             value_key(value) != ":terrain/unknown";
    }

    bool terrain_in_condition_value(const Roo::sptr_val& condition,
                                    const Roo::sptr_val& value)
    {
      for (const auto& terrain : seq_children(prop(condition, "terrain-in")))
      {
        if (same_value(value, terrain)) return true;
      }
      return false;
    }

    bool condition_matches(const Roo::sptr_val& center,
                           const Roo::sptr_val& condition,
                           const Roo::sptr_val& value)
    {
      if (condition->type == Roo::Value::Type::NIL || keyword_named(condition, "ignore"))
        return true;
      if (keyword_named(condition, "same")) return same_value(value, center);
      if (keyword_named(condition, "none")) return value->type == Roo::Value::Type::NIL;
      if (keyword_named(condition, "any-terrain")) return known_terrain_value(value);
      if (keyword_named(condition, "not-same") || keyword_named(condition, "other-terrain"))
      {
        return known_terrain_value(value) && !same_value(value, center);
      }
      if (keyword_named(condition, "not-same-or-none"))
      {
        return value->type == Roo::Value::Type::NIL ||
               (known_terrain_value(value) && !same_value(value, center));
      }
      if (condition && condition->type == Roo::Value::Type::MAP)
      {
        if (prop(condition, "terrain-in")->type != Roo::Value::Type::NIL)
        {
          return terrain_in_condition_value(condition, value);
        }
        return same_value(value, prop(condition, "terrain"));
      }
      return true;
    }

    Roo::sptr_val terrain_match_center(const Roo::sptr_val& rule)
    {
      auto terrain = prop(rule, "terrain");
      if (terrain->type != Roo::Value::Type::NIL) return terrain;
      return prop(prop(prop(rule, "match"), "center"), "terrain");
    }

    OutputLayer output_layer_from_value(const Roo::sptr_val& value)
    {
      OutputLayer layer;
      layer.source = value;
      layer.id = prop(value, "id");
      layer.label = prop(value, "label");
      layer.target_layer = prop(value, "target-layer");
      layer.tileset = prop(value, "tileset");
      layer.tiles = tile_rows(prop(value, "tiles"));
      layer.transition_masks = tile_rows(prop(value, "transition-masks"));
      layer.transition_overlays = tile_rows(prop(value, "transition-overlays"));
      return layer;
    }

    std::vector<Roo::sptr_val> condition_terrains(const Roo::sptr_val& condition)
    {
      if (!condition || condition->type != Roo::Value::Type::MAP) return {};
      auto terrain_in = prop(condition, "terrain-in");
      if (terrain_in->type != Roo::Value::Type::NIL) return seq_children(terrain_in);
      auto terrain = prop(condition, "terrain");
      if (terrain->type != Roo::Value::Type::NIL) return {terrain};
      return {};
    }

    Roo::sptr_val first_opposing_terrain(const TerrainStampRule& rule)
    {
      static const std::vector<std::string> directions =
        {"nw", "n", "ne", "w", "e", "sw", "s", "se"};
      for (const auto& direction : directions)
      {
        auto condition = rule.match.find(direction);
        if (condition == rule.match.end()) continue;
        for (const auto& terrain : condition_terrains(condition->second))
        {
          if (terrain->type != Roo::Value::Type::NIL && !same_value(terrain, rule.center))
            return terrain;
        }
      }
      return Roo::Constant::NIL;
    }

  } // namespace

  TerrainStampRule terrain_stamp_rule_from_value(const Roo::sptr_val& value)
  {
    TerrainStampRule rule;
    rule.source = value;
    rule.id = prop(value, "id");
    rule.center = terrain_match_center(value);
    rule.output = prop(value, "output");
    rule.exclusive = truthy_prop(value, "exclusive?");
    auto match = prop(value, "match");
    static const std::vector<std::string> directions =
      {"nw", "n", "ne", "w", "e", "sw", "s", "se"};
    for (const auto& direction : directions)
    {
      auto condition = prop(match, direction);
      if (condition->type != Roo::Value::Type::NIL) rule.match[direction] = condition;
    }
    auto anchor = prop(rule.output, "anchor");
    rule.anchor_x = int_prop(anchor, "x", 0);
    rule.anchor_y = int_prop(anchor, "y", 0);
    for (const auto& layer : seq_children(prop(rule.output, "layers")))
    {
      rule.output_layers.push_back(output_layer_from_value(layer));
    }
    return rule;
  }

  TerrainStampRuleset terrain_stamp_ruleset_from_value(
    const Roo::sptr_val& value,
    const std::unordered_map<std::string, TerrainSet>& terrain_sets)
  {
    TerrainStampRuleset ruleset;
    ruleset.source = value;
    ruleset.id = prop(value, "id");
    ruleset.label = prop(value, "label");
    ruleset.terrain_set = prop(value, "terrain-set");
    ruleset.output_tileset = prop(value, "output-tileset");
    ruleset.source_layer = prop(value, "source-layer");
    for (const auto& source_layer : seq_children(prop(value, "source-layers")))
    {
      ruleset.source_layers.push_back(source_layer);
    }
    auto terrain_set_id = value_key(ruleset.terrain_set);
    auto terrain_set = terrain_sets.find(terrain_set_id);
    if (terrain_set != terrain_sets.end())
    {
      ruleset.unit_w = terrain_set->second.unit_w;
      ruleset.unit_h = terrain_set->second.unit_h;
    }
    for (const auto& rule : seq_children(prop(value, "rules")))
    {
      ruleset.rules.push_back(terrain_stamp_rule_from_value(rule));
    }
    return ruleset;
  }

  Roo::sptr_val terrain_cell_value(const Roo::sptr_val& cell)
  {
    return cell && cell->type == Roo::Value::Type::MAP ? prop(cell, "terrain") : cell;
  }

  bool terrain_rule_matches(const std::vector<std::vector<Roo::sptr_val>>& rows,
                            const TerrainStampRuleset& ruleset,
                            const TerrainStampRule& rule,
                            int x,
                            int y)
  {
    if (!same_value(terrain_value_at(rows, ruleset, "center", x, y), rule.center))
    {
      return false;
    }
    static const std::vector<std::string> directions =
      {"nw", "n", "ne", "w", "e", "sw", "s", "se"};
    for (const auto& direction : directions)
    {
      auto condition = rule.match.find(direction);
      if (condition == rule.match.end()) continue;
      if (!condition_matches(rule.center,
                             condition->second,
                             terrain_value_at(rows, ruleset, direction, x, y)))
      {
        return false;
      }
    }
    return true;
  }

  std::vector<TerrainStampRuleset> terrain_stamp_rulesets(
    const Roo::sptr_val& rulesets,
    const std::unordered_map<std::string, TerrainSet>& terrain_sets)
  {
    std::vector<TerrainStampRuleset> out;
    for (const auto& ruleset : seq_children(rulesets))
    {
      if (keyword_named(prop(ruleset, "kind"), "terrain-stamp"))
      {
        out.push_back(terrain_stamp_ruleset_from_value(ruleset, terrain_sets));
      }
    }
    return out;
  }

  bool ruleset_applies_to_layer(const TerrainStampRuleset& ruleset,
                                const Roo::sptr_val& layer)
  {
    auto layer_id = prop(layer, "id");
    if (same_value(ruleset.source_layer, layer_id)) return true;
    for (const auto& source_layer : ruleset.source_layers)
    {
      if (same_value(source_layer, layer_id)) return true;
    }
    return ruleset.source_layer->type == Roo::Value::Type::NIL &&
           ruleset.source_layers.empty() &&
           keyword_named(prop(layer, "data-kind"), "terrain") &&
           same_value(ruleset.terrain_set, prop(layer, "terrain-set"));
  }

  Roo::sptr_val terrain_stamp_output_tileset(const TerrainStampRuleset& ruleset,
                                             const OutputLayer& output_layer)
  {
    return output_layer.tileset->type == Roo::Value::Type::NIL ? ruleset.output_tileset
                                                               : output_layer.tileset;
  }

  std::vector<OutputEntry> output_entries(const TerrainStampRuleset& ruleset,
                                          const TerrainStampRule& rule,
                                          const OutputLayer& output_layer)
  {
    if (ruleset.unit_w == 1 && ruleset.unit_h == 1)
    {
      return {OutputEntry{
        rule.anchor_x,
        rule.anchor_y,
        tile_at(output_layer.tiles, rule.anchor_x, rule.anchor_y),
        tile_at(output_layer.transition_masks, rule.anchor_x, rule.anchor_y),
        tile_at(output_layer.transition_overlays, rule.anchor_x, rule.anchor_y)}};
    }

    std::vector<OutputEntry> out;
    for (int tile_y = 0; tile_y < static_cast<int>(output_layer.tiles.size()); tile_y++)
    {
      for (int tile_x = 0; tile_x < static_cast<int>(output_layer.tiles[tile_y].size());
           tile_x++)
      {
        out.push_back(
          OutputEntry{tile_x,
                      tile_y,
                      output_layer.tiles[tile_y][tile_x],
                      tile_at(output_layer.transition_masks, tile_x, tile_y),
                      tile_at(output_layer.transition_overlays, tile_x, tile_y)});
      }
    }
    return out;
  }

  Roo::sptr_val first_opposing_terrain_at(
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const TerrainStampRuleset& ruleset,
    const TerrainStampRule& rule,
    int x,
    int y)
  {
    static const std::vector<std::string> directions =
      {"nw", "n", "ne", "w", "e", "sw", "s", "se"};
    for (const auto& direction : directions)
    {
      auto condition = rule.match.find(direction);
      if (condition == rule.match.end()) continue;
      if (keyword_named(condition->second, "ignore")) continue;
      auto terrain = terrain_value_at(source_rows, ruleset, direction, x, y);
      if (condition_matches(rule.center, condition->second, terrain) &&
          known_terrain_value(terrain) && !same_value(terrain, rule.center))
      {
        return terrain;
      }
    }
    return first_opposing_terrain(rule);
  }
} // namespace Pixils::Tilemap
