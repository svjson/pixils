#include <pixils/asset/registry.h>
#include <pixils/binding/color_namespace.h>
#include <pixils/binding/pixils_namespace.h>
#include <pixils/color.h>
#include <pixils/context.h>
#include <pixils/geom.h>
#include <pixils/sdl_render.h>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_version.h>
#include <algorithm>
#include <cmath>
#include <exception>
#include <memory>
#include <optional>
#include <roo-package/native_abi.h>
#include <roo/exec.h>
#include <roo/namespace.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Pixils::Tilemap
{
  namespace
  {
    using Pixils::get_texture_size;
    using Pixils::render_fill_rect;
    using Pixils::render_texture;

  std::string package_last_error;

  Roo::sptr_val prop(const Roo::sptr_val& map, const std::string& key)
  {
    if (!map || map->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    return Roo::Dict::get_property(map, Roo::keyword(key));
  }

  bool nil_value(const Roo::sptr_val& value)
  {
    return !value || value->type == Roo::Value::Type::NIL ||
           (value->type == Roo::Value::Type::SYMBOL && value->str() == "nil");
  }

  std::string value_name(const Roo::sptr_val& value)
  {
    if (nil_value(value)) return "";
    std::string name = value->str();
    if (!name.empty() && name.front() == ':') name = name.substr(1);
    return name;
  }

  bool keyword_named(const Roo::sptr_val& value, const std::string& expected)
  {
    return value && value->type == Roo::Value::Type::KEYWORD &&
           value_name(value) == expected;
  }

  bool seq_value(const Roo::sptr_val& value)
  {
    return value && (value->type == Roo::Value::Type::VECTOR ||
                     value->type == Roo::Value::Type::LIST);
  }

  int int_prop(const Roo::sptr_val& map, const std::string& key, int fallback)
  {
    auto value = prop(map, key);
    if (nil_value(value)) return fallback;
    if (value->type != Roo::Value::Type::NUMBER)
    {
      throw Roo::TypeError(":" + key + " must be a number");
    }
    return value->num().get_int();
  }

  bool truthy_prop(const Roo::sptr_val& map, const std::string& key)
  {
    auto value = prop(map, key);
    return value && Roo::is_truthy(*value);
  }

  std::string value_key(const Roo::sptr_val& value)
  {
    return nil_value(value) ? "nil" : value->to_string();
  }
  bool same_value(const Roo::sptr_val& a, const Roo::sptr_val& b)
  {
    if (nil_value(a) && nil_value(b)) return true;
    if (nil_value(a) || nil_value(b)) return false;
    return *a == *b;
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

  Roo::sptr_val render_layer_id_value(const Roo::sptr_val& source_layer_id,
                                      const Roo::sptr_val& tileset)
  {
    return keyword_value(id_label(source_layer_id) + "/" + id_label(tileset));
  }

  std::vector<Roo::sptr_val> seq_children(const Roo::sptr_val& value)
  {
    if (!seq_value(value)) return {};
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

  Roo::sptr_val rows_value(const std::vector<std::vector<Roo::sptr_val>>& rows)
  {
    Roo::sptr_val_v row_values;
    row_values.reserve(rows.size());
    for (const auto& row : rows)
    {
      row_values.push_back(Roo::Value::vector(row));
    }
    return Roo::Value::vector(row_values);
  }

  std::vector<std::vector<Roo::sptr_val>> empty_rows(int width, int height)
  {
    std::vector<std::vector<Roo::sptr_val>> rows;
    rows.reserve(std::max(0, height));
    for (int y = 0; y < height; y++)
    {
      rows.emplace_back(std::max(0, width), Roo::Constant::NIL);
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

  Roo::sptr_val terrain_cell_value(const Roo::sptr_val& cell)
  {
    return cell && cell->type == Roo::Value::Type::MAP ? prop(cell, "terrain") : cell;
  }

  Roo::sptr_val terrain_rule_cell_value(const Roo::sptr_val& cell,
                                        const Roo::sptr_val& terrain_set)
  {
    if (!cell || cell->type != Roo::Value::Type::MAP) return cell;
    auto as = prop(cell, "terrain-rule/as");
    if (nil_value(as)) return terrain_cell_value(cell);
    if (as->type == Roo::Value::Type::MAP)
    {
      auto terrain = Roo::Dict::get_property(as, terrain_set);
      return nil_value(terrain) ? terrain_cell_value(cell) : terrain;
    }
    return as;
  }

  std::unordered_set<std::string> value_filter(const Roo::sptr_val& values)
  {
    std::unordered_set<std::string> out;
    if (nil_value(values)) return out;
    if (values->type == Roo::Value::Type::MAP)
    {
      for (const auto& key : Roo::Dict::keys(*values))
      {
        out.insert(value_key(key));
      }
      return out;
    }
    if (seq_value(values))
    {
      for (const auto& value : Roo::get_children(*values))
      {
        out.insert(value_key(value));
      }
      return out;
    }
    out.insert(value_key(values));
    return out;
  }

  bool filter_matches(const std::unordered_set<std::string>& filter,
                      const Roo::sptr_val& value)
  {
    return filter.empty() || filter.contains(value_key(value));
  }

  bool layer_selector_matches(const Roo::sptr_val& selector,
                              const Roo::sptr_val& layer,
                              int layer_index)
  {
    if (selector && selector->type == Roo::Value::Type::NUMBER)
    {
      return selector->num().get_int() == layer_index;
    }
    return same_value(selector, prop(layer, "id"));
  }

  bool layer_selected(const Roo::sptr_val& selectors,
                      const Roo::sptr_val& layer,
                      int layer_index)
  {
    if (nil_value(selectors)) return true;
    if (seq_value(selectors))
    {
      for (const auto& selector : Roo::get_children(*selectors))
      {
        if (layer_selector_matches(selector, layer, layer_index)) return true;
      }
      return false;
    }
    return layer_selector_matches(selectors, layer, layer_index);
  }

  Roo::sptr_val position_value(int x, int y)
  {
    return map_value({keyword_value("x"),
                      Roo::Value::number(x),
                      keyword_value("y"),
                      Roo::Value::number(y)});
  }

  int64_t packed_position_key(int x, int y)
  {
    return (static_cast<int64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(y);
  }

  std::unordered_set<int64_t> position_filter(const Roo::sptr_val& positions)
  {
    std::unordered_set<int64_t> out;
    for (const auto& position : seq_children(positions))
    {
      if (position && position->type == Roo::Value::Type::MAP)
      {
        out.insert(
          packed_position_key(int_prop(position, "x", 0), int_prop(position, "y", 0)));
      }
    }
    return out;
  }

  bool position_filter_matches(const std::unordered_set<int64_t>& filter, int x, int y)
  {
    return !filter.empty() && filter.contains(packed_position_key(x, y));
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
      if (!overwrite && !nil_value(Roo::Dict::get_property(target, key))) continue;
      Roo::Dict::set_property(target, key, Roo::Dict::get_property(properties, key));
    }
  }

  Roo::sptr_val layer_cell_match_value(const Roo::sptr_val& layer,
                                       int layer_index,
                                       int x,
                                       int y,
                                       const Roo::sptr_val& tile_ref)
  {
    return map_value({keyword_value("position"),
                      position_value(x, y),
                      keyword_value("x"),
                      Roo::Value::number(x),
                      keyword_value("y"),
                      Roo::Value::number(y),
                      keyword_value("layer-id"),
                      prop(layer, "id"),
                      keyword_value("layer-index"),
                      Roo::Value::number(layer_index),
                      keyword_value("tile-ref"),
                      tile_ref});
  }

  Roo::sptr_val find_layer_cells_impl(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;

    auto layer_selectors = prop(opts, "layers");
    auto role = value_filter(prop(opts, "role"));
    auto data_kind = value_filter(prop(opts, "data-kind"));
    auto tile_refs = value_filter(prop(opts, "tile-refs"));
    bool include_empty = truthy_prop(opts, "include-empty?");

    Roo::sptr_val_v matches;
    int layer_index = 0;
    for (const auto& layer : seq_children(prop(tilemap, "layers")))
    {
      if (!layer || layer->type != Roo::Value::Type::MAP)
      {
        layer_index++;
        continue;
      }
      if (!layer_selected(layer_selectors, layer, layer_index) ||
          !filter_matches(role, prop(layer, "role")) ||
          !filter_matches(data_kind, prop(layer, "data-kind")))
      {
        layer_index++;
        continue;
      }

      auto rows = tile_rows(prop(layer, "tiles"));
      for (int y = 0; y < static_cast<int>(rows.size()); y++)
      {
        for (int x = 0; x < static_cast<int>(rows[y].size()); x++)
        {
          auto tile_ref = rows[y][x];
          if (!include_empty && nil_value(tile_ref)) continue;
          if (!filter_matches(tile_refs, tile_ref)) continue;
          matches.push_back(layer_cell_match_value(layer, layer_index, x, y, tile_ref));
        }
      }
      layer_index++;
    }

    return Roo::Value::vector(matches);
  }

  std::vector<std::vector<Roo::sptr_val>> masked_layer_rows(
    const Roo::sptr_val& layer,
    const std::unordered_set<std::string>& masked_tile_refs,
    const std::unordered_set<int64_t>& masked_positions)
  {
    auto rows = tile_rows(prop(layer, "tiles"));
    for (int y = 0; y < static_cast<int>(rows.size()); y++)
    {
      for (int x = 0; x < static_cast<int>(rows[y].size()); x++)
      {
        auto tile_ref = rows[y][x];
        if (position_filter_matches(masked_positions, x, y) ||
            (!nil_value(tile_ref) && filter_matches(masked_tile_refs, tile_ref)))
        {
          rows[y][x] = Roo::Constant::NIL;
        }
      }
    }
    return rows;
  }

  Roo::sptr_val layer_with_masked_rows(const Roo::sptr_val& source,
                                       const std::vector<std::vector<Roo::sptr_val>>& rows)
  {
    auto layer = Roo::Dict::shallow_copy(source);
    map_set(layer, "tiles", rows_value(rows));
    return layer;
  }

  Roo::sptr_val live_base_layer_value(
    const Roo::sptr_val& layer,
    const std::unordered_set<std::string>& masked_tile_refs,
    const std::unordered_set<int64_t>& masked_positions,
    const Roo::sptr_val& overlay_layer_defaults)
  {
    auto out =
      layer_with_masked_rows(layer,
                             masked_layer_rows(layer, masked_tile_refs, masked_positions));
    apply_properties(out, overlay_layer_defaults, false);
    return out;
  }

  Roo::sptr_val live_base_tiled_layer_value(const Roo::sptr_val& layer,
                                            const Roo::sptr_val& base_layer_props)
  {
    auto out = Roo::Dict::shallow_copy(layer);
    apply_properties(out, base_layer_props, true);
    return out;
  }

  Roo::sptr_val live_base_tiled_layers(
    const Roo::sptr_val& layers,
    const Roo::sptr_val& base_layer_id,
    const std::unordered_set<std::string>& masked_tile_refs,
    const std::unordered_set<int64_t>& masked_positions,
    const Roo::sptr_val& base_layer_props,
    const Roo::sptr_val& overlay_layer_defaults)
  {
    Roo::sptr_val_v out;
    for (const auto& layer : seq_children(layers))
    {
      if (same_value(prop(layer, "id"), base_layer_id))
      {
        out.push_back(live_base_tiled_layer_value(layer, base_layer_props));
      }
      else
      {
        out.push_back(live_base_layer_value(layer,
                                            masked_tile_refs,
                                            masked_positions,
                                            overlay_layer_defaults));
      }
    }
    return Roo::Value::vector(out);
  }

  Roo::sptr_val live_base_tilemap_impl(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    auto layers = prop(tilemap, "layers");
    auto base_layer_id = prop(opts, "base-layer-id");

    auto out = Roo::Dict::shallow_copy(tilemap);
    apply_properties(out, prop(opts, "tilemap-props"), true);
    map_set(out,
            "layers",
            live_base_tiled_layers(layers,
                                   base_layer_id,
                                   value_filter(prop(opts, "masked-tile-refs")),
                                   position_filter(prop(opts, "masked-positions")),
                                   prop(opts, "base-layer-props"),
                                   prop(opts, "overlay-layer-defaults")));
    return out;
  }

  struct TerrainPreview
  {
    Roo::sptr_val tileset = Roo::Constant::NIL;
    Roo::sptr_val tile = Roo::Constant::NIL;
  };

  struct TerrainSet
  {
    Roo::sptr_val id = Roo::Constant::NIL;
    Roo::sptr_val tileset = Roo::Constant::NIL;
    int unit_w = 1;
    int unit_h = 1;
    std::vector<TerrainPreview> definitions;
    std::unordered_map<std::string, TerrainPreview> by_id;
  };

  struct TileSubstitutionChoice
  {
    Roo::sptr_val tile = Roo::Constant::NIL;
    int weight = 1;
  };

  struct TileSubstitutionRule
  {
    Roo::sptr_val tileset = Roo::Constant::NIL;
    Roo::sptr_val tile = Roo::Constant::NIL;
    Roo::sptr_val algorithm = Roo::Constant::NIL;
    int seed = 0;
    std::vector<TileSubstitutionChoice> choices;
  };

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

  struct GeneratedLayer
  {
    Roo::sptr_val id = Roo::Constant::NIL;
    Roo::sptr_val label = Roo::Constant::NIL;
    Roo::sptr_val tileset = Roo::Constant::NIL;
    Roo::sptr_val source_layer_id = Roo::Constant::NIL;
    Roo::sptr_val ruleset_id = Roo::Constant::NIL;
    std::vector<std::vector<Roo::sptr_val>> tiles;
    std::vector<std::vector<bool>> source_mask;
  };

  struct OutputEntry
  {
    int x = 0;
    int y = 0;
    Roo::sptr_val tile = Roo::Constant::NIL;
    Roo::sptr_val mask_ref = Roo::Constant::NIL;
    Roo::sptr_val overlay_ref = Roo::Constant::NIL;
  };

  struct TerrainRuleMaterialization
  {
    std::vector<GeneratedLayer> generated_layers;
    std::vector<std::vector<Roo::sptr_val>> transition_replacements;
    std::vector<Roo::sptr_val> transition_tiles;
    std::unordered_set<std::string> transition_tile_ids;
  };

  struct LayerMaterialization
  {
    std::vector<Roo::sptr_val> layers;
    std::vector<Roo::sptr_val> transition_tiles;
  };

  Pixils::Rect full_materialization_rect(int width, int height)
  {
    return Pixils::Rect{0, 0, width, height};
  }

  Pixils::Rect clamped_materialization_rect(int width, int height, const Roo::sptr_val& rect)
  {
    int x = std::max(0, std::min(width, int_prop(rect, "x", 0)));
    int y = std::max(0, std::min(height, int_prop(rect, "y", 0)));
    int w = std::max(0, std::min(width - x, int_prop(rect, "w", width)));
    int h = std::max(0, std::min(height - y, int_prop(rect, "h", height)));
    return Pixils::Rect{x, y, w, h};
  }

  Roo::sptr_val materialization_rect_value(const Pixils::Rect& rect)
  {
    return map_value({keyword_value("x"),
                      Roo::Value::number(rect.x),
                      keyword_value("y"),
                      Roo::Value::number(rect.y),
                      keyword_value("w"),
                      Roo::Value::number(rect.w),
                      keyword_value("h"),
                      Roo::Value::number(rect.h)});
  }

  std::vector<std::vector<Roo::sptr_val>> rows_in_region(
    const std::vector<std::vector<Roo::sptr_val>>& rows,
    const Pixils::Rect& rect)
  {
    auto out = empty_rows(rect.w, rect.h);
    for (int y = 0; y < rect.h; y++)
    {
      for (int x = 0; x < rect.w; x++)
      {
        out[y][x] = tile_at(rows, rect.x + x, rect.y + y);
      }
    }
    return out;
  }

  int positive_int_prop(const Roo::sptr_val& map, const std::string& key, int fallback)
  {
    return std::max(1, int_prop(map, key, fallback));
  }

  TerrainSet terrain_set_from_value(const Roo::sptr_val& value)
  {
    TerrainSet set;
    set.id = prop(value, "id");
    set.tileset = prop(value, "tileset");
    auto unit = prop(value, "terrain-unit");
    if (nil_value(unit) && (!nil_value(prop(value, "w")) || !nil_value(prop(value, "h"))))
    {
      unit = value;
    }
    if (!nil_value(unit) && unit->type == Roo::Value::Type::MAP)
    {
      set.unit_w = positive_int_prop(unit, "w", 1);
      set.unit_h = positive_int_prop(unit, "h", 1);
    }

    for (const auto& terrain : seq_children(prop(value, "terrains")))
    {
      TerrainPreview preview;
      preview.tileset =
        nil_value(prop(terrain, "tileset")) ? set.tileset : prop(terrain, "tileset");
      preview.tile = prop(terrain, "tile");
      set.definitions.push_back(preview);
      set.by_id[value_key(prop(terrain, "id"))] = preview;
    }
    return set;
  }

  std::unordered_map<std::string, TerrainSet> terrain_sets_by_id(
    const Roo::sptr_val& terrain_sets_value)
  {
    std::unordered_map<std::string, TerrainSet> out;
    for (const auto& value : seq_children(terrain_sets_value))
    {
      TerrainSet set = terrain_set_from_value(value);
      out[value_key(set.id)] = set;
    }
    return out;
  }

  TerrainPreview terrain_preview(const TerrainSet* terrain_set,
                                 const Roo::sptr_val& terrain_ref)
  {
    if (!terrain_set || nil_value(terrain_ref)) return {};
    auto found = terrain_set->by_id.find(value_key(terrain_ref));
    if (found == terrain_set->by_id.end()) return {};
    return found->second;
  }

  std::vector<Roo::sptr_val> terrain_definition_preview_tilesets(
    const TerrainSet* terrain_set)
  {
    std::vector<Roo::sptr_val> out;
    std::unordered_set<std::string> seen;
    if (!terrain_set) return out;
    for (const auto& preview : terrain_set->definitions)
    {
      if (nil_value(preview.tileset)) continue;
      std::string key = value_key(preview.tileset);
      if (seen.insert(key).second) out.push_back(preview.tileset);
    }
    return out;
  }

  std::unordered_map<std::string, std::unordered_set<std::string>> tile_ids_by_tileset(
    const Roo::sptr_val& tilesets)
  {
    std::unordered_map<std::string, std::unordered_set<std::string>> out;
    for (const auto& tileset : seq_children(tilesets))
    {
      auto tileset_id = prop(tileset, "id");
      auto& tile_ids = out[value_key(tileset_id)];
      for (const auto& tile : seq_children(prop(tileset, "tiles")))
      {
        tile_ids.insert(value_key(prop(tile, "id")));
      }
    }
    return out;
  }

  using TileDefinitionsByTileset =
    std::unordered_map<std::string, std::unordered_map<std::string, Roo::sptr_val>>;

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

  bool tile_ref_resolves(
    const std::unordered_map<std::string, std::unordered_set<std::string>>& tile_ids,
    const Roo::sptr_val& tileset,
    const Roo::sptr_val& tile)
  {
    auto tileset_found = tile_ids.find(value_key(tileset));
    if (tileset_found == tile_ids.end()) return false;
    return tileset_found->second.contains(value_key(tile));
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
    return !nil_value(value) && value_key(value) != ":terrain/unknown";
  }

  bool terrain_in_condition_value(const Roo::sptr_val& condition, const Roo::sptr_val& value)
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
    if (nil_value(condition) || keyword_named(condition, "ignore")) return true;
    if (keyword_named(condition, "same")) return same_value(value, center);
    if (keyword_named(condition, "none")) return nil_value(value);
    if (keyword_named(condition, "any-terrain")) return known_terrain_value(value);
    if (keyword_named(condition, "not-same") || keyword_named(condition, "other-terrain"))
    {
      return known_terrain_value(value) && !same_value(value, center);
    }
    if (keyword_named(condition, "not-same-or-none"))
    {
      return nil_value(value) || (known_terrain_value(value) && !same_value(value, center));
    }
    if (condition && condition->type == Roo::Value::Type::MAP)
    {
      if (!nil_value(prop(condition, "terrain-in")))
      {
        return terrain_in_condition_value(condition, value);
      }
      return same_value(value, prop(condition, "terrain"));
    }
    return true;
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

  Roo::sptr_val terrain_match_center(const Roo::sptr_val& rule)
  {
    auto terrain = prop(rule, "terrain");
    if (!nil_value(terrain)) return terrain;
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
      if (!nil_value(condition)) rule.match[direction] = condition;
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
    return nil_value(ruleset.source_layer) && ruleset.source_layers.empty() &&
           keyword_named(prop(layer, "data-kind"), "terrain") &&
           same_value(ruleset.terrain_set, prop(layer, "terrain-set"));
  }

  Roo::sptr_val terrain_stamp_output_tileset(const TerrainStampRuleset& ruleset,
                                             const OutputLayer& output_layer)
  {
    return nil_value(output_layer.tileset) ? ruleset.output_tileset : output_layer.tileset;
  }

  Roo::sptr_val terrain_stamp_output_layer_key(const Roo::sptr_val& source_layer,
                                               const TerrainStampRuleset& ruleset,
                                               const OutputLayer& output_layer)
  {
    if (!nil_value(output_layer.target_layer)) return output_layer.target_layer;
    Roo::sptr_val suffix = !nil_value(output_layer.id)
                             ? output_layer.id
                             : terrain_stamp_output_tileset(ruleset, output_layer);
    if (nil_value(suffix)) suffix = Roo::string("output");
    return keyword_value(id_label(prop(source_layer, "id")) + "/" + id_label(ruleset.id) +
                         "/" + id_label(suffix));
  }

  GeneratedLayer generated_layer_base(int width,
                                      int height,
                                      const Roo::sptr_val& source_layer,
                                      const TerrainStampRuleset& ruleset,
                                      const OutputLayer& output_layer)
  {
    GeneratedLayer layer;
    layer.id = terrain_stamp_output_layer_key(source_layer, ruleset, output_layer);
    layer.label =
      !nil_value(output_layer.label)
        ? output_layer.label
        : (!nil_value(ruleset.label) ? ruleset.label : Roo::string(layer.id->to_string()));
    layer.tileset = terrain_stamp_output_tileset(ruleset, output_layer);
    layer.source_layer_id = prop(source_layer, "id");
    layer.ruleset_id = ruleset.id;
    layer.tiles = empty_rows(width, height);
    layer.source_mask =
      std::vector<std::vector<bool>>(height, std::vector<bool>(width, false));
    return layer;
  }

  int generated_layer_index(const std::vector<GeneratedLayer>& layers,
                            const Roo::sptr_val& layer_id)
  {
    for (int index = 0; index < static_cast<int>(layers.size()); index++)
    {
      if (same_value(layers[index].id, layer_id)) return index;
    }
    return -1;
  }

  GeneratedLayer& ensure_generated_layer(std::vector<GeneratedLayer>& layers,
                                         int width,
                                         int height,
                                         const Roo::sptr_val& source_layer,
                                         const TerrainStampRuleset& ruleset,
                                         const OutputLayer& output_layer)
  {
    auto layer_id = terrain_stamp_output_layer_key(source_layer, ruleset, output_layer);
    int index = generated_layer_index(layers, layer_id);
    if (index < 0)
    {
      layers.push_back(
        generated_layer_base(width, height, source_layer, ruleset, output_layer));
      return layers.back();
    }
    return layers[index];
  }

  bool output_entry_occupies_source(
    bool known_tilesets,
    const std::unordered_map<std::string, std::unordered_set<std::string>>& tile_ids,
    const TerrainStampRuleset& ruleset,
    const OutputLayer& output_layer,
    const Roo::sptr_val& tile)
  {
    bool resolves = true;
    if (!nil_value(tile) && known_tilesets)
    {
      resolves = tile_ref_resolves(tile_ids,
                                   terrain_stamp_output_tileset(ruleset, output_layer),
                                   tile);
    }
    if (!resolves) return false;
    return !nil_value(tile) || ruleset.unit_w != 1 || ruleset.unit_h != 1;
  }

  Roo::sptr_val terrain_preview_ref_value(const TerrainSet* terrain_set,
                                          const Roo::sptr_val& terrain_ref)
  {
    TerrainPreview preview = terrain_preview(terrain_set, terrain_ref);
    if (nil_value(preview.tileset) || nil_value(preview.tile)) return Roo::Constant::NIL;
    return map_value(
      {keyword_value("tileset"), preview.tileset, keyword_value("tile"), preview.tile});
  }

  std::vector<Roo::sptr_val> condition_terrains(const Roo::sptr_val& condition)
  {
    if (!condition || condition->type != Roo::Value::Type::MAP) return {};
    auto terrain_in = prop(condition, "terrain-in");
    if (!nil_value(terrain_in)) return seq_children(terrain_in);
    auto terrain = prop(condition, "terrain");
    if (!nil_value(terrain)) return {terrain};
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
        if (!nil_value(terrain) && !same_value(terrain, rule.center)) return terrain;
      }
    }
    return Roo::Constant::NIL;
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
    if (nil_value(mask_set) || nil_value(mask)) return Roo::Constant::NIL;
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
           id_label(prop(base_ref, "tile")) + "-" + id_label(prop(overlay_ref, "tileset")) +
           "-" + id_label(prop(overlay_ref, "tile")) + "-" +
           id_label(prop(mask_ref, "mask-set")) + "-" + id_label(prop(mask_ref, "mask"));
  }

  std::string transition_overlay_tile_id_label(const Roo::sptr_val& base_ref,
                                               const Roo::sptr_val& overlay_ref)
  {
    return "transition-overlay-" + id_label(prop(base_ref, "tileset")) + "-" +
           id_label(prop(base_ref, "tile")) + "-" + id_label(prop(overlay_ref, "tileset")) +
           "-" + id_label(prop(overlay_ref, "tile"));
  }

  Roo::sptr_val transition_cache_image(const Roo::sptr_val& tile_id)
  {
    return keyword_value("pixils-transition-cache/" + id_label(tile_id));
  }

  Roo::sptr_val transition_tile_ref(const Roo::sptr_val& tile)
  {
    return map_value({keyword_value("tileset"),
                      keyword_value("pixils-transition-tiles"),
                      keyword_value("tile"),
                      prop(tile, "id")});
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
    if (!nil_value(properties))
    {
      map_set(tile, "properties", properties);
    }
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
    auto base_ref = terrain_preview_ref_value(terrain_set, rule.center);
    auto opposing_ref = terrain_preview_ref_value(
      terrain_set,
      first_opposing_terrain_at(source_rows, ruleset, rule, source_x, source_y));
    auto mask_source = resolved_transition_mask_source(mask_sets, tile_defs, mask_ref);
    if (nil_value(base_ref) || nil_value(opposing_ref) || nil_value(mask_source))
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
    if (nil_value(overlay_ref)) return Roo::Constant::NIL;
    if (overlay_ref && overlay_ref->type == Roo::Value::Type::MAP)
    {
      auto tileset = prop(overlay_ref, "tileset");
      if (nil_value(tileset))
      {
        tileset = terrain_stamp_output_tileset(ruleset, output_layer);
      }
      auto tile = prop(overlay_ref, "tile");
      if (nil_value(tile)) tile = prop(overlay_ref, "tile-ref");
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
    if (nil_value(base_terrain)) base_terrain = rule.center;
    auto base_ref = terrain_preview_ref_value(terrain_set, base_terrain);
    auto resolved_overlay_ref = transition_overlay_ref(ruleset, output_layer, overlay_ref);
    if (nil_value(base_ref) || nil_value(resolved_overlay_ref))
    {
      return Roo::Constant::NIL;
    }

    auto tile_id =
      keyword_value(transition_overlay_tile_id_label(base_ref, resolved_overlay_ref));

    auto rule_base_ref = terrain_preview_ref_value(terrain_set, rule.center);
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

  void add_unique_transition_tile(TerrainRuleMaterialization& result,
                                  const Roo::sptr_val& tile)
  {
    if (nil_value(tile)) return;
    std::string id = value_key(prop(tile, "id"));
    if (result.transition_tile_ids.insert(id).second)
    {
      result.transition_tiles.push_back(tile);
    }
  }

  void set_transition_replacement(TerrainRuleMaterialization& result,
                                  int x,
                                  int y,
                                  const Roo::sptr_val& tile_ref)
  {
    if (nil_value(tile_ref)) return;
    if (y < 0 || y >= static_cast<int>(result.transition_replacements.size())) return;
    if (x < 0 || x >= static_cast<int>(result.transition_replacements[y].size()))
    {
      return;
    }
    result.transition_replacements[y][x] = tile_ref;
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
              if (!nil_value(mask_ref)) return true;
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
    auto base_ref = terrain_preview_ref_value(terrain_set, rule.center);
    auto overlay_ref = terrain_preview_ref_value(terrain_set, opposing_terrain);
    auto mask_set = mask_set_by_id(mask_sets, prop(mask_ref, "mask-set"));
    auto mask_definition = mask_by_id(mask_set, prop(mask_ref, "mask"));
    auto mask_source = resolved_transition_mask_source(mask_sets, tile_defs, mask_ref);
    auto base_tile =
      tile_definition_in(tile_defs, prop(base_ref, "tileset"), prop(base_ref, "tile"));
    auto overlay_tile =
      tile_definition_in(tile_defs, prop(overlay_ref, "tileset"), prop(overlay_ref, "tile"));

    bool missing_mask_source_tile = false;
    for (const auto& item : seq_children(prop(mask_source, "tiles")))
    {
      if (nil_value(prop(item, "tile-definition")))
      {
        missing_mask_source_tile = true;
        break;
      }
    }

    Roo::sptr_val_v reasons;
    if (nil_value(base_ref))
      reasons.push_back(keyword_value("missing-base-terrain-preview"));
    if (nil_value(opposing_terrain))
      reasons.push_back(keyword_value("missing-opposing-terrain"));
    if (nil_value(overlay_ref))
      reasons.push_back(keyword_value("missing-overlay-terrain-preview"));
    if (nil_value(mask_definition))
      reasons.push_back(keyword_value("missing-mask-definition"));
    if (nil_value(mask_source)) reasons.push_back(keyword_value("missing-mask-source"));
    if (!nil_value(mask_source) && seq_children(prop(mask_source, "tiles")).empty())
      reasons.push_back(keyword_value("empty-mask-source"));
    if (!nil_value(base_ref) && nil_value(base_tile))
      reasons.push_back(keyword_value("missing-base-tile-definition"));
    if (!nil_value(overlay_ref) && nil_value(overlay_tile))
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
                      Roo::Value::boolean(!nil_value(tile)),
                      keyword_value("generated-tile"),
                      nil_value(tile) ? Roo::Constant::NIL : transition_tile_ref(tile),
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

  bool output_layer_generates_layer(const TerrainStampRuleset& ruleset,
                                    const TerrainStampRule& rule,
                                    const OutputLayer& output_layer)
  {
    for (const auto& entry : output_entries(ruleset, rule, output_layer))
    {
      if (nil_value(entry.mask_ref) && nil_value(entry.overlay_ref)) return true;
    }
    return false;
  }

  void apply_output_entry(
    TerrainRuleMaterialization& result,
    const Pixils::Rect& rect,
    bool known_tilesets,
    const std::unordered_map<std::string, std::unordered_set<std::string>>& tile_ids,
    const Roo::sptr_val& tilemap,
    const Roo::sptr_val& mask_sets,
    const TileDefinitionsByTileset& tile_defs,
    const TerrainSet* terrain_set,
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const Roo::sptr_val& source_layer,
    const TerrainStampRuleset& ruleset,
    const TerrainStampRule& rule,
    const OutputLayer& output_layer,
    const OutputEntry& entry,
    int source_x,
    int source_y)
  {
    int x = source_x + entry.x - rule.anchor_x;
    int y = source_y + entry.y - rule.anchor_y;
    if (x < rect.x || x >= rect.x + rect.w || y < rect.y || y >= rect.y + rect.h)
    {
      return;
    }
    int local_x = x - rect.x;
    int local_y = y - rect.y;

    if (!nil_value(entry.mask_ref))
    {
      auto tile = transition_tile_definition(tilemap,
                                             mask_sets,
                                             tile_defs,
                                             terrain_set,
                                             source_rows,
                                             ruleset,
                                             rule,
                                             entry.mask_ref,
                                             source_x,
                                             source_y);
      add_unique_transition_tile(result, tile);
      set_transition_replacement(result,
                                 local_x,
                                 local_y,
                                 nil_value(tile) ? entry.tile : transition_tile_ref(tile));
      return;
    }

    if (!nil_value(entry.overlay_ref))
    {
      auto tile = transition_overlay_tile_definition(tilemap,
                                                     tile_defs,
                                                     terrain_set,
                                                     source_rows,
                                                     ruleset,
                                                     rule,
                                                     output_layer,
                                                     entry.overlay_ref,
                                                     source_x,
                                                     source_y);
      add_unique_transition_tile(result, tile);
      auto replacement = nil_value(tile)
                           ? transition_overlay_ref(ruleset, output_layer, entry.overlay_ref)
                           : transition_tile_ref(tile);
      set_transition_replacement(result,
                                 local_x,
                                 local_y,
                                 nil_value(replacement) ? entry.tile : replacement);
      return;
    }

    auto layer_id = terrain_stamp_output_layer_key(source_layer, ruleset, output_layer);
    int index = generated_layer_index(result.generated_layers, layer_id);
    if (index < 0) return;
    auto& layer = result.generated_layers[index];
    layer.tiles[local_y][local_x] = entry.tile;
    layer.source_mask[local_y][local_x] = output_entry_occupies_source(known_tilesets,
                                                                       tile_ids,
                                                                       ruleset,
                                                                       output_layer,
                                                                       entry.tile);
  }

  void apply_output_layer(
    TerrainRuleMaterialization& result,
    const Pixils::Rect& rect,
    bool known_tilesets,
    const std::unordered_map<std::string, std::unordered_set<std::string>>& tile_ids,
    const Roo::sptr_val& tilemap,
    const Roo::sptr_val& mask_sets,
    const TileDefinitionsByTileset& tile_defs,
    const TerrainSet* terrain_set,
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const Roo::sptr_val& source_layer,
    const TerrainStampRuleset& ruleset,
    const TerrainStampRule& rule,
    const OutputLayer& output_layer,
    int source_x,
    int source_y)
  {
    if (output_layer_generates_layer(ruleset, rule, output_layer))
    {
      ensure_generated_layer(result.generated_layers,
                             rect.w,
                             rect.h,
                             source_layer,
                             ruleset,
                             output_layer);
    }

    for (const auto& entry : output_entries(ruleset, rule, output_layer))
    {
      apply_output_entry(result,
                         rect,
                         known_tilesets,
                         tile_ids,
                         tilemap,
                         mask_sets,
                         tile_defs,
                         terrain_set,
                         source_rows,
                         source_layer,
                         ruleset,
                         rule,
                         output_layer,
                         entry,
                         source_x,
                         source_y);
    }
  }

  TerrainRuleMaterialization materialize_terrain_stamp_layers(
    const Pixils::Rect& rect,
    bool partial,
    bool known_tilesets,
    const std::unordered_map<std::string, std::unordered_set<std::string>>& tile_ids,
    const Roo::sptr_val& tilemap,
    const Roo::sptr_val& mask_sets,
    const TileDefinitionsByTileset& tile_defs,
    const std::unordered_map<std::string, TerrainSet>& terrain_sets,
    const Roo::sptr_val& source_layer,
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const std::vector<TerrainStampRuleset>& rulesets)
  {
    TerrainRuleMaterialization result;
    result.transition_replacements = empty_rows(rect.w, rect.h);
    auto terrain_set_found = terrain_sets.find(value_key(prop(source_layer, "terrain-set")));
    const TerrainSet* terrain_set =
      terrain_set_found == terrain_sets.end() ? nullptr : &terrain_set_found->second;
    for (const auto& ruleset : rulesets)
    {
      if (!ruleset_applies_to_layer(ruleset, source_layer)) continue;
      if (partial)
      {
        for (const auto& rule : ruleset.rules)
        {
          for (const auto& output_layer : rule.output_layers)
          {
            if (output_layer_generates_layer(ruleset, rule, output_layer))
            {
              ensure_generated_layer(result.generated_layers,
                                     rect.w,
                                     rect.h,
                                     source_layer,
                                     ruleset,
                                     output_layer);
            }
          }
        }
      }
      for (int y = rect.y; y < rect.y + rect.h; y++)
      {
        for (int x = rect.x; x < rect.x + rect.w; x++)
        {
          for (const auto& rule : ruleset.rules)
          {
            if (!terrain_rule_matches(source_rows, ruleset, rule, x, y)) continue;
            for (const auto& output_layer : rule.output_layers)
            {
              apply_output_layer(result,
                                 rect,
                                 known_tilesets,
                                 tile_ids,
                                 tilemap,
                                 mask_sets,
                                 tile_defs,
                                 terrain_set,
                                 source_rows,
                                 source_layer,
                                 ruleset,
                                 rule,
                                 output_layer,
                                 x,
                                 y);
            }
            if (rule.exclusive) break;
          }
        }
      }
    }
    return result;
  }

  bool source_masked(const std::vector<GeneratedLayer>& generated_layers, int x, int y)
  {
    for (const auto& layer : generated_layers)
    {
      if (y >= 0 && y < static_cast<int>(layer.source_mask.size()) && x >= 0 &&
          x < static_cast<int>(layer.source_mask[y].size()) && layer.source_mask[y][x])
      {
        return true;
      }
    }
    return false;
  }

  std::vector<std::vector<Roo::sptr_val>> mask_terrain_layer(
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const std::vector<GeneratedLayer>& generated_layers)
  {
    auto rows = source_rows;
    for (int y = 0; y < static_cast<int>(rows.size()); y++)
    {
      for (int x = 0; x < static_cast<int>(rows[y].size()); x++)
      {
        if (source_masked(generated_layers, x, y)) rows[y][x] = Roo::Constant::NIL;
      }
    }
    return rows;
  }

  Roo::sptr_val transition_replacement_at(
    const std::vector<std::vector<Roo::sptr_val>>& transition_replacements,
    int x,
    int y)
  {
    return tile_at(transition_replacements, x, y);
  }

  bool has_transition_replacements(
    const std::vector<std::vector<Roo::sptr_val>>& transition_replacements)
  {
    for (const auto& row : transition_replacements)
    {
      for (const auto& cell : row)
      {
        if (!nil_value(cell)) return true;
      }
    }
    return false;
  }

  Roo::sptr_val layer_with_tiles(const Roo::sptr_val& source,
                                 const std::vector<std::vector<Roo::sptr_val>>& rows)
  {
    auto layer = Roo::Dict::shallow_copy(source);
    map_set(layer, "tiles", rows_value(rows));
    return layer;
  }

  Roo::sptr_val materialize_terrain_layer_for_tileset(
    const Roo::sptr_val& source_layer,
    const TerrainSet* terrain_set,
    const Roo::sptr_val& tileset,
    bool split,
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const std::vector<std::vector<Roo::sptr_val>>& transition_replacements)
  {
    std::vector<std::vector<Roo::sptr_val>> rows;
    rows.reserve(source_rows.size());
    for (int y = 0; y < static_cast<int>(source_rows.size()); y++)
    {
      const auto& row = source_rows[y];
      std::vector<Roo::sptr_val> out_row;
      out_row.reserve(row.size());
      for (int x = 0; x < static_cast<int>(row.size()); x++)
      {
        auto replacement = transition_replacement_at(transition_replacements, x, y);
        if (!nil_value(replacement))
        {
          out_row.push_back(same_value(prop(replacement, "tileset"), tileset)
                              ? replacement
                              : Roo::Constant::NIL);
          continue;
        }

        TerrainPreview preview = terrain_preview(terrain_set, terrain_cell_value(row[x]));
        out_row.push_back(same_value(preview.tileset, tileset) ? preview.tile
                                                               : Roo::Constant::NIL);
      }
      rows.push_back(std::move(out_row));
    }

    auto layer = layer_with_tiles(source_layer, rows);
    if (split)
      map_set(layer, "id", render_layer_id_value(prop(source_layer, "id"), tileset));
    map_set(layer, "render-source-layer-id", prop(source_layer, "id"));
    map_set(layer, "data-kind", keyword_value("tile-ref"));
    map_set(layer, "tileset", tileset);
    return layer;
  }

  std::vector<Roo::sptr_val> materialize_terrain_layer(
    const Roo::sptr_val& source_layer,
    const std::unordered_map<std::string, TerrainSet>& terrain_sets,
    const std::vector<std::vector<Roo::sptr_val>>& source_rows,
    const std::vector<std::vector<Roo::sptr_val>>& transition_replacements)
  {
    auto terrain_set_id = value_key(prop(source_layer, "terrain-set"));
    auto terrain_set_found = terrain_sets.find(terrain_set_id);
    const TerrainSet* terrain_set =
      terrain_set_found == terrain_sets.end() ? nullptr : &terrain_set_found->second;
    auto tilesets = terrain_definition_preview_tilesets(terrain_set);
    if (has_transition_replacements(transition_replacements))
    {
      tilesets.push_back(keyword_value("pixils-transition-tiles"));
    }
    bool split = tilesets.size() > 1;
    std::vector<Roo::sptr_val> out;
    if (tilesets.empty())
    {
      auto layer = Roo::Dict::shallow_copy(source_layer);
      map_set(layer, "data-kind", keyword_value("tile-ref"));
      map_set(layer, "tileset", Roo::Constant::NIL);
      out.push_back(layer);
      return out;
    }
    for (const auto& tileset : tilesets)
    {
      out.push_back(materialize_terrain_layer_for_tileset(source_layer,
                                                          terrain_set,
                                                          tileset,
                                                          split,
                                                          source_rows,
                                                          transition_replacements));
    }
    return out;
  }

  Roo::sptr_val generated_layer_value(const GeneratedLayer& layer)
  {
    std::vector<std::vector<Roo::sptr_val>> mask_rows;
    mask_rows.reserve(layer.source_mask.size());
    for (const auto& row : layer.source_mask)
    {
      std::vector<Roo::sptr_val> mask_row;
      mask_row.reserve(row.size());
      for (bool value : row)
      {
        mask_row.push_back(Roo::Value::boolean(value));
      }
      mask_rows.push_back(std::move(mask_row));
    }

    return map_value({keyword_value("id"),
                      layer.id,
                      keyword_value("label"),
                      layer.label,
                      keyword_value("kind"),
                      keyword_value("tile"),
                      keyword_value("role"),
                      keyword_value("derived"),
                      keyword_value("data-kind"),
                      keyword_value("tile-ref"),
                      keyword_value("tileset"),
                      layer.tileset,
                      keyword_value("render-source-layer-id"),
                      layer.source_layer_id,
                      keyword_value("ruleset"),
                      layer.ruleset_id,
                      keyword_value("replaces-source?"),
                      Roo::Value::boolean(true),
                      keyword_value("tiles"),
                      rows_value(layer.tiles),
                      keyword_value("source-mask"),
                      rows_value(mask_rows)});
  }

  Roo::sptr_val generated_transition_tilesets_value(
    const std::vector<Roo::sptr_val>& transition_tiles)
  {
    if (transition_tiles.empty()) return Roo::Constant::NIL;
    return Roo::Value::vector({map_value({keyword_value("id"),
                                          keyword_value("pixils-transition-tiles"),
                                          keyword_value("label"),
                                          Roo::string("Generated transition tiles"),
                                          keyword_value("tiles"),
                                          Roo::Value::vector(transition_tiles)})});
  }

  LayerMaterialization materialize_layer_with_rules(
    const Pixils::Rect& rect,
    bool partial,
    bool show_rules,
    bool known_tilesets,
    const std::unordered_map<std::string, std::unordered_set<std::string>>& tile_ids,
    const Roo::sptr_val& tilemap,
    const Roo::sptr_val& mask_sets,
    const TileDefinitionsByTileset& tile_defs,
    const Roo::sptr_val& layer,
    const std::unordered_map<std::string, TerrainSet>& terrain_sets,
    const std::vector<TerrainStampRuleset>& rulesets)
  {
    bool terrain_layer = keyword_named(prop(layer, "data-kind"), "terrain");
    auto source_rows = tile_rows(prop(layer, "tiles"));
    auto render_rows = partial ? rows_in_region(source_rows, rect) : source_rows;
    TerrainRuleMaterialization generated =
      (show_rules && terrain_layer)
        ? materialize_terrain_stamp_layers(rect,
                                           partial,
                                           known_tilesets,
                                           tile_ids,
                                           tilemap,
                                           mask_sets,
                                           tile_defs,
                                           terrain_sets,
                                           layer,
                                           source_rows,
                                           rulesets)
        : TerrainRuleMaterialization{{}, empty_rows(rect.w, rect.h), {}, {}};

    LayerMaterialization out;
    if (terrain_layer)
    {
      auto masked_rows = mask_terrain_layer(render_rows, generated.generated_layers);
      auto source_layer = layer_with_tiles(layer, masked_rows);
      auto terrain_layers = materialize_terrain_layer(source_layer,
                                                      terrain_sets,
                                                      masked_rows,
                                                      generated.transition_replacements);
      if (partial)
      {
        auto source_rect = materialization_rect_value(rect);
        for (auto& render_layer : terrain_layers)
        {
          map_set(render_layer, "render-source-rect", source_rect);
        }
      }
      out.layers.insert(out.layers.end(), terrain_layers.begin(), terrain_layers.end());
    }
    else
    {
      auto copied = layer_with_tiles(layer, render_rows);
      if (nil_value(prop(copied, "data-kind")))
      {
        map_set(copied, "data-kind", keyword_value("tile-ref"));
      }
      if (partial)
      {
        map_set(copied, "render-source-rect", materialization_rect_value(rect));
      }
      out.layers.push_back(copied);
    }
    for (const auto& generated_layer : generated.generated_layers)
    {
      out.layers.push_back(generated_layer_value(generated_layer));
    }
    out.transition_tiles = generated.transition_tiles;
    return out;
  }

  int positive_mod(long value, int divisor)
  {
    if (divisor == 0) return 0;
    long mod = value % divisor;
    return static_cast<int>((mod + divisor) % divisor);
  }

  int stable_tile_substitution_bucket(int seed, int x, int y, int total)
  {
    const int hash_mod = 1000003;
    long source = positive_mod((seed + 1L) * 374761L + (x + 1L) * 668263L +
                                 (y + 1L) * 982451L + (x + 3L) * (y + 5L) * 154858L,
                               hash_mod);
    long mixed = positive_mod(source * (source + 127417L) + (x + 1L) * (x + 7L) * 524287L +
                                (y + 1L) * (y + 11L) * 8191L,
                              hash_mod);
    return positive_mod(mixed, total);
  }

  std::vector<TileSubstitutionChoice> substitution_choices(const Roo::sptr_val& rule)
  {
    std::vector<TileSubstitutionChoice> out;
    for (const auto& choice : seq_children(prop(rule, "choices")))
    {
      TileSubstitutionChoice out_choice;
      out_choice.tile = prop(choice, "tile");
      out_choice.weight = int_prop(choice, "weight", 1);
      if (!nil_value(out_choice.tile) && out_choice.weight > 0)
      {
        out.push_back(out_choice);
      }
    }
    return out;
  }

  std::optional<TileSubstitutionRule> substitution_rule_from_config(
    const Roo::sptr_val& tileset,
    const Roo::sptr_val& tile,
    const Roo::sptr_val& config)
  {
    if (!config || config->type != Roo::Value::Type::MAP) return std::nullopt;
    TileSubstitutionRule rule;
    rule.tileset = tileset;
    rule.tile = tile;
    rule.algorithm = prop(config, "algorithm");
    rule.seed = int_prop(config, "seed", 0);
    rule.choices = substitution_choices(config);
    if (rule.choices.empty()) return std::nullopt;
    return rule;
  }

  Roo::sptr_val tile_substitution_config(const Roo::sptr_val& tile)
  {
    auto config = prop(tile, "substitution");
    if (!nil_value(config)) return config;
    config = prop(tile, "tile-substitution");
    if (!nil_value(config)) return config;
    return prop(tile, "substitutions");
  }

  std::vector<TileSubstitutionRule> materialize_tile_substitution_rules(
    const Roo::sptr_val& tilemap,
    const Roo::sptr_val& opts)
  {
    std::vector<TileSubstitutionRule> out;
    auto explicit_rules = prop(opts, "tile-substitution-rules");
    if (nil_value(explicit_rules)) explicit_rules = prop(tilemap, "tile-substitution-rules");
    for (const auto& rule_value : seq_children(explicit_rules))
    {
      TileSubstitutionRule rule;
      rule.tileset = prop(rule_value, "tileset");
      rule.tile = nil_value(prop(rule_value, "tile")) ? prop(rule_value, "source-tile")
                                                      : prop(rule_value, "tile");
      rule.algorithm = prop(rule_value, "algorithm");
      rule.seed = int_prop(rule_value, "seed", 0);
      rule.choices = substitution_choices(rule_value);
      out.push_back(rule);
    }

    auto tilesets = prop(opts, "tilesets");
    if (nil_value(tilesets)) tilesets = prop(tilemap, "tilesets");
    for (const auto& tileset : seq_children(tilesets))
    {
      for (const auto& tile : seq_children(prop(tileset, "tiles")))
      {
        if (auto rule = substitution_rule_from_config(prop(tileset, "id"),
                                                      prop(tile, "id"),
                                                      tile_substitution_config(tile)))
        {
          out.push_back(*rule);
        }
      }
    }
    return out;
  }

  Roo::sptr_val apply_substitution_rule(const TileSubstitutionRule& rule,
                                        const Roo::sptr_val& tile_ref,
                                        int x,
                                        int y)
  {
    if (!nil_value(rule.algorithm) && !keyword_named(rule.algorithm, "weighted-random"))
    {
      return tile_ref;
    }
    int total = 0;
    for (const auto& choice : rule.choices)
      total += choice.weight;
    if (total <= 0) return tile_ref;
    int bucket = stable_tile_substitution_bucket(rule.seed, x, y, total);
    for (const auto& choice : rule.choices)
    {
      if (bucket < choice.weight) return choice.tile;
      bucket -= choice.weight;
    }
    return tile_ref;
  }

  Roo::sptr_val apply_substitution_rules_to_cell(
    const std::vector<TileSubstitutionRule>& rules,
    const Roo::sptr_val& layer,
    const Roo::sptr_val& tile_ref,
    int x,
    int y)
  {
    if (nil_value(tile_ref)) return tile_ref;
    auto layer_tileset = prop(layer, "tileset");
    for (const auto& rule : rules)
    {
      if (same_value(layer_tileset, rule.tileset) && same_value(tile_ref, rule.tile))
      {
        return apply_substitution_rule(rule, tile_ref, x, y);
      }
    }
    return tile_ref;
  }

  Roo::sptr_val apply_substitution_rules_to_layer(
    const std::vector<TileSubstitutionRule>& rules,
    const Roo::sptr_val& layer,
    int origin_x,
    int origin_y)
  {
    if (!keyword_named(prop(layer, "data-kind"), "tile-ref")) return layer;
    auto rows = tile_rows(prop(layer, "tiles"));
    for (int y = 0; y < static_cast<int>(rows.size()); y++)
    {
      for (int x = 0; x < static_cast<int>(rows[y].size()); x++)
      {
        rows[y][x] = apply_substitution_rules_to_cell(rules,
                                                      layer,
                                                      rows[y][x],
                                                      origin_x + x,
                                                      origin_y + y);
      }
    }
    return layer_with_tiles(layer, rows);
  }

  bool show_terrain_rules(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    auto value = prop(opts, "show-terrain-rules?");
    if (nil_value(value)) value = prop(tilemap, "show-terrain-rules?");
    if (nil_value(value)) return true;
    return Roo::is_truthy(*value);
  }

  Roo::sptr_val native_materialize_region(const Roo::sptr_val& tilemap,
                                          const Roo::sptr_val& opts,
                                          const Pixils::Rect& rect,
                                          bool partial)
  {
    auto source_layers_value = prop(opts, "layers");
    if (nil_value(source_layers_value)) source_layers_value = prop(tilemap, "layers");
    auto terrain_sets_value = prop(opts, "terrain-sets");
    if (nil_value(terrain_sets_value)) terrain_sets_value = prop(tilemap, "terrain-sets");
    auto rulesets_value = prop(opts, "rulesets");
    if (nil_value(rulesets_value)) rulesets_value = prop(tilemap, "rulesets");

    auto terrain_sets = terrain_sets_by_id(terrain_sets_value);
    auto tile_ids = tile_ids_by_tileset(prop(tilemap, "tilesets"));
    auto tile_defs = tile_definitions_by_tileset(prop(tilemap, "tilesets"));
    bool known_tilesets = !nil_value(prop(tilemap, "tilesets"));
    auto rulesets = terrain_stamp_rulesets(rulesets_value, terrain_sets);
    auto substitution_rules = materialize_tile_substitution_rules(tilemap, opts);
    auto mask_sets = prop(opts, "mask-sets");
    if (nil_value(mask_sets)) mask_sets = prop(tilemap, "mask-sets");

    std::vector<Roo::sptr_val> render_layers;
    std::vector<Roo::sptr_val> transition_tiles;
    std::unordered_set<std::string> transition_tile_ids;
    for (const auto& layer : seq_children(source_layers_value))
    {
      auto result = materialize_layer_with_rules(rect,
                                                 partial,
                                                 show_terrain_rules(tilemap, opts),
                                                 known_tilesets,
                                                 tile_ids,
                                                 tilemap,
                                                 mask_sets,
                                                 tile_defs,
                                                 layer,
                                                 terrain_sets,
                                                 rulesets);
      render_layers.insert(render_layers.end(), result.layers.begin(), result.layers.end());
      for (const auto& tile : result.transition_tiles)
      {
        std::string id = value_key(prop(tile, "id"));
        if (transition_tile_ids.insert(id).second)
        {
          transition_tiles.push_back(tile);
        }
      }
    }

    if (!substitution_rules.empty())
    {
      for (auto& layer : render_layers)
      {
        layer = apply_substitution_rules_to_layer(substitution_rules, layer, rect.x, rect.y);
      }
    }

    auto result = map_value({keyword_value("width"),
                             Roo::Value::number(rect.w),
                             keyword_value("height"),
                             Roo::Value::number(rect.h),
                             keyword_value("tile-size"),
                             prop(tilemap, "tile-size"),
                             keyword_value("layers"),
                             Roo::Value::vector(render_layers)});
    if (partial)
    {
      map_set(result,
              "origin",
              map_value({keyword_value("x"),
                         Roo::Value::number(rect.x),
                         keyword_value("y"),
                         Roo::Value::number(rect.y)}));
      map_set(result, "source-rect", materialization_rect_value(rect));
    }
    auto transition_tilesets = generated_transition_tilesets_value(transition_tiles);
    if (!nil_value(transition_tilesets))
    {
      map_set(result, "tilesets", transition_tilesets);
    }
    return result;
  }

  Roo::sptr_val native_render_map_impl(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    int width = int_prop(tilemap, "width", 0);
    int height = int_prop(tilemap, "height", 0);
    if (width < 0 || height < 0) return Roo::Constant::NIL;
    return native_materialize_region(tilemap,
                                     opts,
                                     full_materialization_rect(width, height),
                                     false);
  }

  Roo::sptr_val native_render_rect_impl(const Roo::sptr_val& tilemap,
                                   const Roo::sptr_val& rect,
                                   const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    int width = int_prop(tilemap, "width", 0);
    int height = int_prop(tilemap, "height", 0);
    if (width < 0 || height < 0) return Roo::Constant::NIL;
    return native_materialize_region(tilemap,
                                     opts,
                                     clamped_materialization_rect(width, height, rect),
                                     true);
  }

  Roo::sptr_val native_transition_mask_diagnostics_impl(const Roo::sptr_val& tilemap,
                                                   const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    int width = int_prop(tilemap, "width", 0);
    int height = int_prop(tilemap, "height", 0);
    if (width < 0 || height < 0) return Roo::Constant::NIL;

    auto layers = prop(opts, "layers");
    if (nil_value(layers)) layers = prop(tilemap, "layers");
    auto terrain_sets_value = prop(opts, "terrain-sets");
    if (nil_value(terrain_sets_value)) terrain_sets_value = prop(tilemap, "terrain-sets");
    auto rulesets_value = prop(opts, "rulesets");
    if (nil_value(rulesets_value)) rulesets_value = prop(tilemap, "rulesets");
    auto mask_sets = prop(opts, "mask-sets");
    if (nil_value(mask_sets)) mask_sets = prop(tilemap, "mask-sets");
    auto tilesets = prop(opts, "tilesets");
    if (nil_value(tilesets)) tilesets = prop(tilemap, "tilesets");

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
                  if (nil_value(output_entry.mask_ref)) continue;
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

  Roo::sptr_val native_transition_tile_definition_impl(const Roo::sptr_val& request)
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

  } // namespace

  Roo::sptr_val render_map(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts) { return native_render_map_impl(tilemap, opts); }
  Roo::sptr_val render_rect(const Roo::sptr_val& tilemap, const Roo::sptr_val& rect, const Roo::sptr_val& opts) { return native_render_rect_impl(tilemap, rect, opts); }
  Roo::sptr_val transition_mask_diagnostics(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts) { return native_transition_mask_diagnostics_impl(tilemap, opts); }
  Roo::sptr_val transition_tile_definition(const Roo::sptr_val& request) { return native_transition_tile_definition_impl(request); }
  Roo::sptr_val find_layer_cells(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts) { return find_layer_cells_impl(tilemap, opts); }
  Roo::sptr_val live_base_tilemap(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts) { return live_base_tilemap_impl(tilemap, opts); }
} // namespace Pixils::Tilemap
