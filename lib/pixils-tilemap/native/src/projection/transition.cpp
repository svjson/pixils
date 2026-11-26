#include "transition.h"

#include <roo/exception.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <string>
#include <unordered_map>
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

    Roo::sptr_val map_value(std::initializer_list<Roo::sptr_val> entries)
    {
      return Roo::Value::map(Roo::sptr_val_v(entries));
    }

    void map_set(Roo::sptr_val& map, const std::string& key, const Roo::sptr_val& value)
    {
      Roo::Dict::set_property(map, Roo::keyword(key), value);
    }

    Roo::sptr_val keyword_value(const std::string& name)
    {
      return Roo::keyword(name);
    }

    std::string id_label(const Roo::sptr_val& value)
    {
      std::string text = value_key(value);
      if (!text.empty() && text.front() == ':') return text.substr(1);
      return text;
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

    void apply_properties(Roo::sptr_val& target,
                          const Roo::sptr_val& properties,
                          bool overwrite)
    {
      if (!target || target->type != Roo::Value::Type::MAP || !properties ||
          properties->type != Roo::Value::Type::MAP)
      {
        return;
      }
      for (const auto& key : Roo::Dict::map_sptr_keys(properties))
      {
        if (!overwrite &&
            Roo::Dict::get_property(target, key)->type != Roo::Value::Type::NIL)
          continue;
        Roo::Dict::set_property(target, key, Roo::Dict::get_property(properties, key));
      }
    }

    Roo::sptr_val tile_definition_in(const TileDefinitionsByTileset& tile_defs,
                                     const Roo::sptr_val& tileset,
                                     const Roo::sptr_val& tile)
    {
      auto tileset_found = tile_defs.find(value_key(tileset));
      if (tileset_found == tile_defs.end()) return Roo::Constant::NIL;
      auto tile_found = tileset_found->second.find(value_key(tile));
      if (tile_found == tileset_found->second.end()) return Roo::Constant::NIL;
      return tile_found->second;
    }

    Roo::sptr_val mask_set_by_id(const Roo::sptr_val& mask_sets,
                                 const Roo::sptr_val& mask_set_id)
    {
      for (const auto& mask_set : seq_children(mask_sets))
      {
        if (same_value(prop(mask_set, "id"), mask_set_id)) return mask_set;
      }
      return Roo::Constant::NIL;
    }

    Roo::sptr_val mask_by_id(const Roo::sptr_val& mask_set, const Roo::sptr_val& mask_id)
    {
      for (const auto& mask : seq_children(prop(mask_set, "masks")))
      {
        if (same_value(prop(mask, "id"), mask_id)) return mask;
      }
      return Roo::Constant::NIL;
    }

    Roo::sptr_val resolved_mask_source_tiles(const TileDefinitionsByTileset& tile_defs,
                                             const Roo::sptr_val& source)
    {
      Roo::sptr_val_v out;
      auto source_tileset = prop(source, "tileset");
      for (const auto& item : seq_children(prop(source, "tiles")))
      {
        auto copy = Roo::Dict::shallow_copy(item);
        map_set(copy,
                "tile-definition",
                tile_definition_in(tile_defs, source_tileset, prop(item, "tile")));
        out.push_back(copy);
      }
      return Roo::Value::vector(out);
    }

    Roo::sptr_val resolved_transition_mask_source(const Roo::sptr_val& mask_sets,
                                                  const TileDefinitionsByTileset& tile_defs,
                                                  const Roo::sptr_val& mask_ref)
    {
      auto mask_set = mask_set_by_id(mask_sets, prop(mask_ref, "mask-set"));
      auto mask = mask_by_id(mask_set, prop(mask_ref, "mask"));
      if (mask_set->type == Roo::Value::Type::NIL || mask->type == Roo::Value::Type::NIL)
        return Roo::Constant::NIL;
      auto source = prop(mask, "source");
      if (!source || source->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
      auto out = Roo::Dict::shallow_copy(source);
      map_set(out, "size", prop(mask_set, "mask-size"));
      map_set(out, "tiles", resolved_mask_source_tiles(tile_defs, source));
      return out;
    }

    Roo::sptr_val transition_mask_polarity(const Roo::sptr_val& mask_ref)
    {
      if (keyword_named(prop(mask_ref, "polarity"), "solid-is-opposing"))
      {
        return keyword_value("solid-is-opposing");
      }
      return keyword_value("solid-is-current");
    }

    std::string transition_tile_id_label(const Roo::sptr_val& base_ref,
                                         const Roo::sptr_val& overlay_ref,
                                         const Roo::sptr_val& mask_ref)
    {
      return "transition-" + id_label(prop(base_ref, "tileset")) + "-" +
             id_label(prop(base_ref, "tile")) + "-" +
             id_label(prop(overlay_ref, "tileset")) + "-" +
             id_label(prop(overlay_ref, "tile")) + "-" +
             id_label(prop(mask_ref, "mask-set")) + "-" + id_label(prop(mask_ref, "mask"));
    }

    std::string transition_overlay_tile_id_label(const Roo::sptr_val& base_ref,
                                                 const Roo::sptr_val& overlay_ref)
    {
      return "transition-overlay-" + id_label(prop(base_ref, "tileset")) + "-" +
             id_label(prop(base_ref, "tile")) + "-" +
             id_label(prop(overlay_ref, "tileset")) + "-" +
             id_label(prop(overlay_ref, "tile"));
    }

    Roo::sptr_val transition_cache_image(const Roo::sptr_val& tile_id)
    {
      return keyword_value("pixils-transition-cache/" + id_label(tile_id));
    }

    Roo::sptr_val transition_ref_with_definition(const Roo::sptr_val& ref,
                                                 const TileDefinitionsByTileset& tile_defs)
    {
      auto out = Roo::Dict::shallow_copy(ref);
      map_set(out,
              "tile-definition",
              tile_definition_in(tile_defs, prop(ref, "tileset"), prop(ref, "tile")));
      return out;
    }

    bool transition_map_has_entries(const Roo::sptr_val& value)
    {
      return value && value->type == Roo::Value::Type::MAP &&
             !Roo::Dict::map_sptr_keys(value).empty();
    }

    Roo::sptr_val transition_ref_properties(const Roo::sptr_val& ref,
                                            const TileDefinitionsByTileset& tile_defs)
    {
      auto tile = tile_definition_in(tile_defs, prop(ref, "tileset"), prop(ref, "tile"));
      auto properties = prop(tile, "properties");
      return properties && properties->type == Roo::Value::Type::MAP ? properties
                                                                     : Roo::Constant::NIL;
    }

    Roo::sptr_val transition_mask_source_properties(const Roo::sptr_val& mask_source)
    {
      auto out = map_value({});
      for (const auto& item : seq_children(prop(mask_source, "tiles")))
      {
        apply_properties(out, prop(prop(item, "tile-definition"), "properties"), true);
      }
      return transition_map_has_entries(out) ? out : Roo::Constant::NIL;
    }

    Roo::sptr_val transition_tile_properties(const Roo::sptr_val& base_properties,
                                             const Roo::sptr_val& overlay_properties)
    {
      auto out = map_value({});
      apply_properties(out, base_properties, true);
      apply_properties(out, overlay_properties, true);
      return transition_map_has_entries(out) ? out : Roo::Constant::NIL;
    }

    void set_transition_properties_when_present(Roo::sptr_val& tile,
                                                const Roo::sptr_val& properties)
    {
      if (properties->type != Roo::Value::Type::NIL)
      {
        map_set(tile, "properties", properties);
      }
    }

    bool has_transition_mask_rules(const Roo::sptr_val& rulesets)
    {
      for (const auto& ruleset : seq_children(rulesets))
      {
        for (const auto& rule : seq_children(prop(ruleset, "rules")))
        {
          for (const auto& output_layer : seq_children(prop(prop(rule, "output"), "layers")))
          {
            for (const auto& row : seq_children(prop(output_layer, "transition-masks")))
            {
              for (const auto& mask_ref : seq_children(row))
              {
                if (mask_ref->type != Roo::Value::Type::NIL) return true;
              }
            }
          }
        }
      }
      return false;
    }

    Roo::sptr_val transition_diagnostic_reasons(
      const Roo::sptr_val& mask_sets,
      const TileDefinitionsByTileset& tile_defs,
      const TerrainSet* terrain_set,
      const std::vector<std::vector<Roo::sptr_val>>& source_rows,
      const TerrainStampRuleset& ruleset,
      const TerrainStampRule& rule,
      const Roo::sptr_val& mask_ref,
      int source_x,
      int source_y)
    {
      auto opposing_terrain =
        first_opposing_terrain_at(source_rows, ruleset, rule, source_x, source_y);
      auto base_ref = make_preview_tile_ref(terrain_set, rule.center);
      auto overlay_ref = make_preview_tile_ref(terrain_set, opposing_terrain);
      auto mask_set = mask_set_by_id(mask_sets, prop(mask_ref, "mask-set"));
      auto mask_definition = mask_by_id(mask_set, prop(mask_ref, "mask"));
      auto mask_source = resolved_transition_mask_source(mask_sets, tile_defs, mask_ref);
      auto base_tile =
        tile_definition_in(tile_defs, prop(base_ref, "tileset"), prop(base_ref, "tile"));
      auto overlay_tile = tile_definition_in(tile_defs,
                                             prop(overlay_ref, "tileset"),
                                             prop(overlay_ref, "tile"));

      bool missing_mask_source_tile = false;
      for (const auto& item : seq_children(prop(mask_source, "tiles")))
      {
        if (prop(item, "tile-definition")->type == Roo::Value::Type::NIL)
        {
          missing_mask_source_tile = true;
          break;
        }
      }

      Roo::sptr_val_v reasons;
      if (base_ref->type == Roo::Value::Type::NIL)
        reasons.push_back(keyword_value("missing-base-terrain-preview"));
      if (opposing_terrain->type == Roo::Value::Type::NIL)
        reasons.push_back(keyword_value("missing-opposing-terrain"));
      if (overlay_ref->type == Roo::Value::Type::NIL)
        reasons.push_back(keyword_value("missing-overlay-terrain-preview"));
      if (mask_definition->type == Roo::Value::Type::NIL)
        reasons.push_back(keyword_value("missing-mask-definition"));
      if (mask_source->type == Roo::Value::Type::NIL)
        reasons.push_back(keyword_value("missing-mask-source"));
      if (mask_source->type != Roo::Value::Type::NIL &&
          seq_children(prop(mask_source, "tiles")).empty())
        reasons.push_back(keyword_value("empty-mask-source"));
      if (base_ref->type != Roo::Value::Type::NIL &&
          base_tile->type == Roo::Value::Type::NIL)
        reasons.push_back(keyword_value("missing-base-tile-definition"));
      if (overlay_ref->type != Roo::Value::Type::NIL &&
          overlay_tile->type == Roo::Value::Type::NIL)
        reasons.push_back(keyword_value("missing-overlay-tile-definition"));
      if (missing_mask_source_tile)
        reasons.push_back(keyword_value("missing-mask-source-tile-definition"));
      return Roo::Value::vector(reasons);
    }

    Roo::sptr_val transition_mask_diagnostic_entry(
      const Roo::sptr_val& tilemap,
      const Roo::sptr_val& mask_sets,
      const TileDefinitionsByTileset& tile_defs,
      const TerrainSet* terrain_set,
      const std::vector<std::vector<Roo::sptr_val>>& source_rows,
      const Roo::sptr_val& source_layer,
      const TerrainStampRuleset& ruleset,
      const TerrainStampRule& rule,
      const Roo::sptr_val& mask_ref,
      int source_x,
      int source_y)
    {
      auto tile = transition_tile_definition(tilemap,
                                             mask_sets,
                                             tile_defs,
                                             terrain_set,
                                             source_rows,
                                             ruleset,
                                             rule,
                                             mask_ref,
                                             source_x,
                                             source_y);
      return map_value({keyword_value("source-layer"),
                        prop(source_layer, "id"),
                        keyword_value("ruleset"),
                        ruleset.id,
                        keyword_value("rule"),
                        rule.id,
                        keyword_value("x"),
                        Roo::Value::number(source_x),
                        keyword_value("y"),
                        Roo::Value::number(source_y),
                        keyword_value("mask"),
                        mask_ref,
                        keyword_value("generated?"),
                        Roo::Value::boolean(tile->type != Roo::Value::Type::NIL),
                        keyword_value("generated-tile"),
                        tile->type == Roo::Value::Type::NIL ? Roo::Constant::NIL
                                                            : transition_tile_ref(tile),
                        keyword_value("reasons"),
                        transition_diagnostic_reasons(mask_sets,
                                                      tile_defs,
                                                      terrain_set,
                                                      source_rows,
                                                      ruleset,
                                                      rule,
                                                      mask_ref,
                                                      source_x,
                                                      source_y)});
    }

  } // namespace

  TileDefinitionsByTileset tile_definitions_by_tileset(const Roo::sptr_val& tilesets)
  {
    TileDefinitionsByTileset out;
    for (const auto& tileset : seq_children(tilesets))
    {
      auto tileset_id = prop(tileset, "id");
      auto& tile_defs = out[value_key(tileset_id)];
      for (const auto& tile : seq_children(prop(tileset, "tiles")))
      {
        tile_defs[value_key(prop(tile, "id"))] = tile;
      }
    }
    return out;
  }

  Roo::sptr_val transition_tile_ref(const Roo::sptr_val& tile)
  {
    return map_value({keyword_value("tileset"),
                      keyword_value("pixils-transition-tiles"),
                      keyword_value("tile"),
                      prop(tile, "id")});
  }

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
    int source_y)
  {
    auto base_ref = make_preview_tile_ref(terrain_set, rule.center);
    auto opposing_ref = make_preview_tile_ref(
      terrain_set,
      first_opposing_terrain_at(source_rows, ruleset, rule, source_x, source_y));
    auto mask_source = resolved_transition_mask_source(mask_sets, tile_defs, mask_ref);
    if (base_ref->type == Roo::Value::Type::NIL ||
        opposing_ref->type == Roo::Value::Type::NIL ||
        mask_source->type == Roo::Value::Type::NIL)
    {
      return Roo::Constant::NIL;
    }

    auto properties =
      transition_tile_properties(transition_ref_properties(base_ref, tile_defs),
                                 transition_mask_source_properties(mask_source));
    auto polarity = transition_mask_polarity(mask_ref);
    auto oriented_base =
      keyword_named(polarity, "solid-is-opposing") ? opposing_ref : base_ref;
    auto oriented_overlay =
      keyword_named(polarity, "solid-is-opposing") ? base_ref : opposing_ref;
    auto tile_id =
      keyword_value(transition_tile_id_label(oriented_base, oriented_overlay, mask_ref));

    auto tile = map_value({keyword_value("id"),
                           tile_id,
                           keyword_value("type"),
                           keyword_value("transition-mask"),
                           keyword_value("size"),
                           prop(tilemap, "tile-size"),
                           keyword_value("base"),
                           transition_ref_with_definition(oriented_base, tile_defs),
                           keyword_value("overlay"),
                           transition_ref_with_definition(oriented_overlay, tile_defs),
                           keyword_value("mask"),
                           mask_ref,
                           keyword_value("mask-polarity"),
                           polarity,
                           keyword_value("mask-source"),
                           mask_source,
                           keyword_value("image"),
                           transition_cache_image(tile_id)});
    set_transition_properties_when_present(tile, properties);
    return tile;
  }

  Roo::sptr_val transition_overlay_ref(const TerrainStampRuleset& ruleset,
                                       const OutputLayer& output_layer,
                                       const Roo::sptr_val& overlay_ref)
  {
    if (overlay_ref->type == Roo::Value::Type::NIL) return Roo::Constant::NIL;
    if (overlay_ref && overlay_ref->type == Roo::Value::Type::MAP)
    {
      auto tileset = prop(overlay_ref, "tileset");
      if (tileset->type == Roo::Value::Type::NIL)
      {
        tileset = terrain_stamp_output_tileset(ruleset, output_layer);
      }
      auto tile = prop(overlay_ref, "tile");
      if (tile->type == Roo::Value::Type::NIL) tile = prop(overlay_ref, "tile-ref");
      return map_value({keyword_value("tileset"), tileset, keyword_value("tile"), tile});
    }
    return map_value({keyword_value("tileset"),
                      terrain_stamp_output_tileset(ruleset, output_layer),
                      keyword_value("tile"),
                      overlay_ref});
  }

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
    int source_y)
  {
    auto base_terrain =
      first_opposing_terrain_at(source_rows, ruleset, rule, source_x, source_y);
    if (base_terrain->type == Roo::Value::Type::NIL) base_terrain = rule.center;
    auto base_ref = make_preview_tile_ref(terrain_set, base_terrain);
    auto resolved_overlay_ref = transition_overlay_ref(ruleset, output_layer, overlay_ref);
    if (base_ref->type == Roo::Value::Type::NIL ||
        resolved_overlay_ref->type == Roo::Value::Type::NIL)
    {
      return Roo::Constant::NIL;
    }

    auto tile_id =
      keyword_value(transition_overlay_tile_id_label(base_ref, resolved_overlay_ref));

    auto rule_base_ref = make_preview_tile_ref(terrain_set, rule.center);
    auto properties =
      transition_tile_properties(transition_ref_properties(rule_base_ref, tile_defs),
                                 transition_ref_properties(resolved_overlay_ref, tile_defs));
    auto tile = map_value({keyword_value("id"),
                           tile_id,
                           keyword_value("type"),
                           keyword_value("transition-overlay"),
                           keyword_value("size"),
                           prop(tilemap, "tile-size"),
                           keyword_value("base"),
                           transition_ref_with_definition(base_ref, tile_defs),
                           keyword_value("overlay"),
                           transition_ref_with_definition(resolved_overlay_ref, tile_defs)});
    set_transition_properties_when_present(tile, properties);
    return tile;
  }

  Roo::sptr_val transition_mask_diagnostics(const Roo::sptr_val& tilemap,
                                            const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    int width = int_prop(tilemap, "width", 0);
    int height = int_prop(tilemap, "height", 0);
    if (width < 0 || height < 0) return Roo::Constant::NIL;

    auto layers = prop(opts, "layers");
    if (layers->type == Roo::Value::Type::NIL) layers = prop(tilemap, "layers");
    auto terrain_sets_value = prop(opts, "terrain-sets");
    if (terrain_sets_value->type == Roo::Value::Type::NIL)
      terrain_sets_value = prop(tilemap, "terrain-sets");
    auto rulesets_value = prop(opts, "rulesets");
    if (rulesets_value->type == Roo::Value::Type::NIL)
      rulesets_value = prop(tilemap, "rulesets");
    auto mask_sets = prop(opts, "mask-sets");
    if (mask_sets->type == Roo::Value::Type::NIL) mask_sets = prop(tilemap, "mask-sets");
    auto tilesets = prop(opts, "tilesets");
    if (tilesets->type == Roo::Value::Type::NIL) tilesets = prop(tilemap, "tilesets");

    auto terrain_sets = terrain_sets_by_id(terrain_sets_value);
    auto rulesets = terrain_stamp_rulesets(rulesets_value, terrain_sets);
    auto tile_defs = tile_definitions_by_tileset(tilesets);
    Roo::sptr_val_v entries;
    int generated_count = 0;
    int warning_count = 0;

    for (const auto& layer : seq_children(layers))
    {
      if (!keyword_named(prop(layer, "data-kind"), "terrain")) continue;
      auto source_rows = tile_rows(prop(layer, "tiles"));
      for (const auto& ruleset : rulesets)
      {
        if (!ruleset_applies_to_layer(ruleset, layer)) continue;
        auto terrain_set_found = terrain_sets.find(value_key(ruleset.terrain_set));
        const TerrainSet* terrain_set =
          terrain_set_found == terrain_sets.end() ? nullptr : &terrain_set_found->second;
        for (int y = 0; y < height; y++)
        {
          for (int x = 0; x < width; x++)
          {
            for (const auto& rule : ruleset.rules)
            {
              if (!terrain_rule_matches(source_rows, ruleset, rule, x, y)) continue;
              for (const auto& output_layer : rule.output_layers)
              {
                for (const auto& output_entry : output_entries(ruleset, rule, output_layer))
                {
                  if (output_entry.mask_ref->type == Roo::Value::Type::NIL) continue;
                  auto entry = transition_mask_diagnostic_entry(tilemap,
                                                                mask_sets,
                                                                tile_defs,
                                                                terrain_set,
                                                                source_rows,
                                                                layer,
                                                                ruleset,
                                                                rule,
                                                                output_entry.mask_ref,
                                                                x,
                                                                y);
                  if (Roo::is_truthy(*prop(entry, "generated?"))) generated_count++;
                  if (!seq_children(prop(entry, "reasons")).empty()) warning_count++;
                  entries.push_back(entry);
                }
              }
              if (rule.exclusive) break;
            }
          }
        }
      }
    }

    int matched_count = static_cast<int>(entries.size());
    return map_value({keyword_value("matched-transition-entries"),
                      Roo::Value::number(matched_count),
                      keyword_value("generated-transition-entries"),
                      Roo::Value::number(generated_count),
                      keyword_value("failed-transition-entries"),
                      Roo::Value::number(matched_count - generated_count),
                      keyword_value("warning-transition-entries"),
                      Roo::Value::number(warning_count),
                      keyword_value("has-transition-mask-rules?"),
                      Roo::Value::boolean(has_transition_mask_rules(rulesets_value)),
                      keyword_value("entries"),
                      Roo::Value::vector(entries)});
  }

  Roo::sptr_val transition_tile_definition(const Roo::sptr_val& request)
  {
    auto tilemap = prop(request, "tilemap");
    auto source_layer = prop(request, "source-layer");
    auto ruleset_value = prop(request, "ruleset");
    auto rule_value = prop(request, "rule");
    auto mask_ref = prop(request, "mask");
    auto source_position = prop(request, "source-position");
    auto terrain_sets = terrain_sets_by_id(prop(tilemap, "terrain-sets"));
    auto ruleset = terrain_stamp_ruleset_from_value(ruleset_value, terrain_sets);
    auto rule = terrain_stamp_rule_from_value(rule_value);
    auto terrain_set_found = terrain_sets.find(value_key(ruleset.terrain_set));
    const TerrainSet* terrain_set =
      terrain_set_found == terrain_sets.end() ? nullptr : &terrain_set_found->second;
    return transition_tile_definition(tilemap,
                                      prop(tilemap, "mask-sets"),
                                      tile_definitions_by_tileset(prop(tilemap, "tilesets")),
                                      terrain_set,
                                      tile_rows(prop(source_layer, "tiles")),
                                      ruleset,
                                      rule,
                                      mask_ref,
                                      int_prop(source_position, "x", 0),
                                      int_prop(source_position, "y", 0));
  }
} // namespace Pixils::Tilemap
