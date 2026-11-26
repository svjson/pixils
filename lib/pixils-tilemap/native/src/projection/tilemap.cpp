#include "tilemap.h"

#include "layer.h"
#include "substitution.h"
#include "terrain_rule.h"
#include "terrain_set.h"
#include "transition.h"
#include <pixils/geom.h>

#include <algorithm>
#include <roo/exception.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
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

    std::vector<Roo::sptr_val> seq_children(const Roo::sptr_val& value)
    {
      if (!value ||
          (value->type != Roo::Value::Type::VECTOR && value->type != Roo::Value::Type::LIST))
        return {};
      return Roo::get_children(*value);
    }

    Pixils::Rect full_materialization_rect(int width, int height)
    {
      return Pixils::Rect{0, 0, width, height};
    }

    Pixils::Rect clamped_materialization_rect(int width,
                                              int height,
                                              const Roo::sptr_val& rect)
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

    TileIdsByTileset tile_ids_by_tileset(const Roo::sptr_val& tilesets)
    {
      TileIdsByTileset out;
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

    bool show_terrain_rules(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
    {
      auto value = prop(opts, "show-terrain-rules?");
      if (value->type == Roo::Value::Type::NIL) value = prop(tilemap, "show-terrain-rules?");
      if (value->type == Roo::Value::Type::NIL) return true;
      return Roo::is_truthy(*value);
    }

    Roo::sptr_val materialize_region(const Roo::sptr_val& tilemap,
                                     const Roo::sptr_val& opts,
                                     const Pixils::Rect& rect,
                                     bool partial)
    {
      auto source_layers_value = prop(opts, "layers");
      if (source_layers_value->type == Roo::Value::Type::NIL)
        source_layers_value = prop(tilemap, "layers");
      auto terrain_sets_value = prop(opts, "terrain-sets");
      if (terrain_sets_value->type == Roo::Value::Type::NIL)
        terrain_sets_value = prop(tilemap, "terrain-sets");
      auto rulesets_value = prop(opts, "rulesets");
      if (rulesets_value->type == Roo::Value::Type::NIL)
        rulesets_value = prop(tilemap, "rulesets");

      auto terrain_sets = terrain_sets_by_id(terrain_sets_value);
      auto tile_ids = tile_ids_by_tileset(prop(tilemap, "tilesets"));
      auto tile_defs = tile_definitions_by_tileset(prop(tilemap, "tilesets"));
      bool known_tilesets = prop(tilemap, "tilesets")->type != Roo::Value::Type::NIL;
      auto rulesets = terrain_stamp_rulesets(rulesets_value, terrain_sets);
      auto mask_sets = prop(opts, "mask-sets");
      if (mask_sets->type == Roo::Value::Type::NIL) mask_sets = prop(tilemap, "mask-sets");
      bool show_rules = show_terrain_rules(tilemap, opts);

      std::vector<Roo::sptr_val> render_layers;
      std::vector<Roo::sptr_val> transition_tiles;
      std::unordered_set<std::string> transition_tile_ids;
      for (const auto& layer : seq_children(source_layers_value))
      {
        auto result = materialize_layer(rect,
                                        partial,
                                        show_rules,
                                        known_tilesets,
                                        tile_ids,
                                        tilemap,
                                        mask_sets,
                                        tile_defs,
                                        layer,
                                        terrain_sets,
                                        rulesets);
        render_layers.insert(render_layers.end(),
                             result.layers.begin(),
                             result.layers.end());
        for (const auto& tile : result.transition_tiles)
        {
          std::string id = value_key(prop(tile, "id"));
          if (transition_tile_ids.insert(id).second)
          {
            transition_tiles.push_back(tile);
          }
        }
      }

      substitute_tile_refs(tilemap, opts, render_layers, rect.x, rect.y);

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
      if (transition_tilesets->type != Roo::Value::Type::NIL)
      {
        map_set(result, "tilesets", transition_tilesets);
      }
      return result;
    }

  } // namespace

  Roo::sptr_val prepare_tilemap(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    int width = int_prop(tilemap, "width", 0);
    int height = int_prop(tilemap, "height", 0);
    if (width < 0 || height < 0) return Roo::Constant::NIL;
    return materialize_region(tilemap,
                              opts,
                              full_materialization_rect(width, height),
                              false);
  }

  Roo::sptr_val prepare_region(const Roo::sptr_val& tilemap,
                               const Roo::sptr_val& rect,
                               const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    int width = int_prop(tilemap, "width", 0);
    int height = int_prop(tilemap, "height", 0);
    if (width < 0 || height < 0) return Roo::Constant::NIL;
    return materialize_region(tilemap,
                              opts,
                              clamped_materialization_rect(width, height, rect),
                              true);
  }

} // namespace Pixils::Tilemap
