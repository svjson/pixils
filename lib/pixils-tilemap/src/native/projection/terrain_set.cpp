#include "terrain_set.h"

#include <algorithm>
#include <roo/exception.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <string>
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

    std::vector<Roo::sptr_val> seq_children(const Roo::sptr_val& value)
    {
      if (!value ||
          (value->type != Roo::Value::Type::VECTOR && value->type != Roo::Value::Type::LIST))
      {
        return {};
      }
      return Roo::get_children(*value);
    }

    TerrainSet terrain_set_from_value(const Roo::sptr_val& value)
    {
      TerrainSet set;
      set.id = prop(value, "id");
      set.tileset = prop(value, "tileset");
      auto unit = prop(value, "terrain-unit");
      if (unit->type == Roo::Value::Type::NIL &&
          (prop(value, "w")->type != Roo::Value::Type::NIL ||
           prop(value, "h")->type != Roo::Value::Type::NIL))
      {
        unit = value;
      }
      if (unit->type == Roo::Value::Type::MAP)
      {
        set.unit_w = std::max(1, int_prop(unit, "w", 1));
        set.unit_h = std::max(1, int_prop(unit, "h", 1));
      }

      for (const auto& terrain : seq_children(prop(value, "terrains")))
      {
        TerrainPreview preview;
        preview.tileset = prop(terrain, "tileset")->type == Roo::Value::Type::NIL
                            ? set.tileset
                            : prop(terrain, "tileset");
        preview.tile = prop(terrain, "tile");
        set.definitions.push_back(preview);
        set.by_id[value_key(prop(terrain, "id"))] = preview;
      }
      return set;
    }
  } // namespace

  std::unordered_map<std::string, TerrainSet> terrain_sets_by_id(
    const Roo::sptr_val& terrain_sets)
  {
    std::unordered_map<std::string, TerrainSet> out;
    for (const auto& value : seq_children(terrain_sets))
    {
      TerrainSet set = terrain_set_from_value(value);
      out[value_key(set.id)] = set;
    }
    return out;
  }

  TerrainPreview find_terrain_preview(const TerrainSet* terrain_set,
                                      const Roo::sptr_val& terrain_ref)
  {
    if (!terrain_set || !terrain_ref || terrain_ref->type == Roo::Value::Type::NIL)
      return {};
    auto found = terrain_set->by_id.find(value_key(terrain_ref));
    if (found == terrain_set->by_id.end()) return {};
    return found->second;
  }

  std::vector<Roo::sptr_val> collect_preview_tilesets(const TerrainSet* terrain_set)
  {
    std::vector<Roo::sptr_val> out;
    std::unordered_set<std::string> seen;
    if (!terrain_set) return out;
    for (const auto& preview : terrain_set->definitions)
    {
      if (preview.tileset->type == Roo::Value::Type::NIL) continue;
      std::string key = value_key(preview.tileset);
      if (seen.insert(key).second) out.push_back(preview.tileset);
    }
    return out;
  }

  Roo::sptr_val make_preview_tile_ref(const TerrainSet* terrain_set,
                                      const Roo::sptr_val& terrain_ref)
  {
    TerrainPreview preview = find_terrain_preview(terrain_set, terrain_ref);
    if (preview.tileset->type == Roo::Value::Type::NIL ||
        preview.tile->type == Roo::Value::Type::NIL)
    {
      return Roo::Constant::NIL;
    }
    return Roo::Value::map(
      {Roo::keyword("tileset"), preview.tileset, Roo::keyword("tile"), preview.tile});
  }
} // namespace Pixils::Tilemap
