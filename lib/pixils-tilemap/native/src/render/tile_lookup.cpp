#include "tile_lookup.h"

#include <algorithm>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>

namespace Pixils::Tilemap
{
  namespace
  {
    bool supported_tile_ref(const Roo::sptr_val& tile_ref)
    {
      if (!tile_ref || tile_ref->type == Roo::Value::Type::NIL ||
          tile_ref->type == Roo::Value::Type::KEYWORD ||
          tile_ref->type == Roo::Value::Type::NUMBER)
      {
        return true;
      }
      if (tile_ref->type != Roo::Value::Type::MAP) return false;

      auto data_kind = Roo::Dict::get_property(*tile_ref, "data-kind");
      if (data_kind->type != Roo::Value::Type::NIL &&
          (data_kind->type != Roo::Value::Type::KEYWORD ||
           (data_kind->str() != "tile-ref" && data_kind->str() != "terrain")))
      {
        return false;
      }
      auto tile = Roo::Dict::get_property(*tile_ref, "tile");
      return supported_tile_ref(tile->type == Roo::Value::Type::NIL
                                  ? Roo::Dict::get_property(*tile_ref, "tile-ref")
                                  : tile);
    }

    bool supported_terrain_ref(const Roo::sptr_val& terrain_ref)
    {
      return !terrain_ref || terrain_ref->type == Roo::Value::Type::NIL ||
             terrain_ref->type == Roo::Value::Type::KEYWORD ||
             terrain_ref->type == Roo::Value::Type::NUMBER;
    }

    Roo::sptr_val tile_ref_value(const Roo::sptr_val& tile_ref)
    {
      if (!tile_ref || tile_ref->type != Roo::Value::Type::MAP) return tile_ref;
      auto tile = Roo::Dict::get_property(*tile_ref, "tile");
      return tile->type == Roo::Value::Type::NIL
               ? Roo::Dict::get_property(*tile_ref, "tile-ref")
               : tile;
    }

    Roo::sptr_val substituted_tile_ref(const Roo::sptr_val& tile_ref,
                                       const Roo::sptr_val& substitution)
    {
      if (substitution && substitution->type == Roo::Value::Type::MAP)
      {
        auto replacement = Roo::Dict::get_property(*substitution, "tile");
        return replacement->type == Roo::Value::Type::NIL ? tile_ref : replacement;
      }
      return !substitution || substitution->type == Roo::Value::Type::NIL ? tile_ref
                                                                          : substitution;
    }

    Roo::sptr_val stack_ref_layer(const Roo::sptr_val& layer, const Roo::sptr_val& stack_ref)
    {
      if (!stack_ref || stack_ref->type != Roo::Value::Type::MAP) return layer;

      auto out = Roo::Dict::shallow_copy(layer);
      for (const auto& key : {"tileset", "data-kind", "terrain-set"})
      {
        auto [present, value] = Roo::Dict::find_property(stack_ref, Roo::keyword(key));
        if (present) Roo::Dict::set_property(out, Roo::keyword(key), value);
      }
      return out;
    }

    bool supported_ref_for_layer(const Roo::sptr_val& layer, const Roo::sptr_val& stack_ref)
    {
      auto effective_layer = stack_ref_layer(layer, stack_ref);
      auto data_kind = Roo::Dict::get_property(*effective_layer, "data-kind");
      auto tile_ref = tile_ref_value(stack_ref);
      return data_kind->type == Roo::Value::Type::KEYWORD && data_kind->str() == "terrain"
               ? supported_terrain_ref(tile_ref)
               : supported_tile_ref(stack_ref);
    }
  } // namespace

  TileLookup::TileLookup(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
    : prepared_(Roo::Dict::get_property(*opts, "prepared-tilesets"))
    , substitutions_(Roo::Dict::get_property(*opts, "tile-substitutions"))
  {
    auto terrain_sets = Roo::Dict::get_property(*opts, "terrain-sets");
    bool has_terrain_sets = terrain_sets->type == Roo::Value::Type::VECTOR ||
                            terrain_sets->type == Roo::Value::Type::LIST;
    if (prepared_->type == Roo::Value::Type::NIL || has_terrain_sets)
    {
      for (const auto& tilesets : {Roo::Dict::get_property(*tilemap, "tilesets"),
                                   Roo::Dict::get_property(*opts, "tilesets")})
      {
        if (tilesets->type != Roo::Value::Type::VECTOR &&
            tilesets->type != Roo::Value::Type::LIST)
        {
          continue;
        }
        for (const auto& tileset : Roo::get_children(*tilesets))
        {
          std::string tileset_key = Roo::Dict::get_property(*tileset, "id")->to_string();
          if (tiles_.contains(tileset_key)) continue;
          auto& tiles = tiles_[tileset_key];
          auto& by_id = by_id_[tileset_key];
          auto tile_values = Roo::Dict::get_property(*tileset, "tiles");
          if (tile_values->type != Roo::Value::Type::VECTOR &&
              tile_values->type != Roo::Value::Type::LIST)
          {
            continue;
          }
          for (const auto& tile : Roo::get_children(*tile_values))
          {
            tiles.push_back(tile);
            by_id[Roo::Dict::get_property(*tile, "id")->to_string()] = tile;
          }
        }
      }
    }

    if (has_terrain_sets)
    {
      for (const auto& terrain_set : Roo::get_children(*terrain_sets))
      {
        std::string key = Roo::Dict::get_property(*terrain_set, "id")->to_string();
        if (!terrain_sets_.contains(key)) terrain_sets_.emplace(key, terrain_set);
      }
    }
  }

  Roo::sptr_val TileLookup::tile_definition(const Roo::sptr_val& tileset,
                                            const Roo::sptr_val& tile_ref) const
  {
    if (!tile_ref || tile_ref->type == Roo::Value::Type::NIL) return Roo::Constant::NIL;
    if (prepared_->type != Roo::Value::Type::NIL)
    {
      auto prepared = Roo::Dict::get_property(prepared_, tileset);
      if (prepared->type == Roo::Value::Type::NIL) return Roo::Constant::NIL;
      if (tile_ref->type == Roo::Value::Type::KEYWORD)
      {
        auto by_id = Roo::Dict::get_property(*prepared, "tile-by-id");
        return Roo::Dict::get_property(by_id, tile_ref);
      }
      auto prepared_tiles = Roo::Dict::get_property(*prepared, "tiles");
      if (prepared_tiles->type != Roo::Value::Type::VECTOR &&
          prepared_tiles->type != Roo::Value::Type::LIST)
      {
        return Roo::Constant::NIL;
      }
      auto tiles = Roo::get_children(*prepared_tiles);
      if (tiles.empty() || tile_ref->type != Roo::Value::Type::NUMBER)
      {
        return Roo::Constant::NIL;
      }
      int index =
        std::clamp(tile_ref->num().get_int(), 0, static_cast<int>(tiles.size()) - 1);
      return tiles[index];
    }

    return raw_tile_definition(tileset, tile_ref);
  }

  Roo::sptr_val TileLookup::raw_tile_definition(const Roo::sptr_val& tileset,
                                                const Roo::sptr_val& tile_ref) const
  {
    if (!tile_ref || tile_ref->type == Roo::Value::Type::NIL) return Roo::Constant::NIL;
    auto found = tiles_.find(tileset ? tileset->to_string() : "nil");
    if (found == tiles_.end()) return Roo::Constant::NIL;
    if (tile_ref->type == Roo::Value::Type::KEYWORD)
    {
      const auto& by_id = by_id_.at(tileset ? tileset->to_string() : "nil");
      auto tile = by_id.find(tile_ref->to_string());
      return tile == by_id.end() ? Roo::Constant::NIL : tile->second;
    }
    if (tile_ref->type != Roo::Value::Type::NUMBER || found->second.empty())
    {
      return Roo::Constant::NIL;
    }
    int index =
      std::clamp(tile_ref->num().get_int(), 0, static_cast<int>(found->second.size()) - 1);
    return found->second[index];
  }

  Roo::sptr_val TileLookup::terrain_tile(const Roo::sptr_val& terrain_set_id,
                                         const Roo::sptr_val& terrain_ref)
  {
    if (!terrain_ref || terrain_ref->type == Roo::Value::Type::NIL)
    {
      return Roo::Constant::NIL;
    }
    std::string cache_key = (terrain_set_id ? terrain_set_id->to_string() : "nil") + "\n" +
                            terrain_ref->to_string();
    if (auto found = terrain_tiles_.find(cache_key); found != terrain_tiles_.end())
    {
      return found->second;
    }

    Roo::sptr_val resolved = Roo::Constant::NIL;
    if (auto set = terrain_sets_.find(terrain_set_id ? terrain_set_id->to_string() : "nil");
        set != terrain_sets_.end())
    {
      auto terrains = Roo::Dict::get_property(*set->second, "terrains");
      if (terrains->type == Roo::Value::Type::VECTOR ||
          terrains->type == Roo::Value::Type::LIST)
      {
        auto definitions = Roo::get_children(*terrains);
        Roo::sptr_val terrain = Roo::Constant::NIL;
        if (terrain_ref->type == Roo::Value::Type::KEYWORD)
        {
          for (const auto& candidate : definitions)
          {
            if (Roo::Dict::get_property(*candidate, "id")->to_string() ==
                terrain_ref->to_string())
            {
              terrain = candidate;
              break;
            }
          }
        }
        else if (terrain_ref->type == Roo::Value::Type::NUMBER && !definitions.empty())
        {
          int index = std::clamp(terrain_ref->num().get_int(),
                                 0,
                                 static_cast<int>(definitions.size()) - 1);
          terrain = definitions[index];
        }
        if (terrain->type != Roo::Value::Type::NIL)
        {
          auto tileset = Roo::Dict::get_property(*terrain, "tileset");
          if (tileset->type == Roo::Value::Type::NIL)
          {
            tileset = Roo::Dict::get_property(*set->second, "tileset");
          }
          auto preview = Roo::Dict::get_property(*terrain, "tile");
          if (preview->type == Roo::Value::Type::NIL)
          {
            preview = Roo::Dict::get_property(*terrain, "preview-tile");
          }
          if (preview->type == Roo::Value::Type::NIL)
          {
            preview = Roo::Dict::get_property(*terrain, "preview");
          }
          resolved = raw_tile_definition(tileset, preview);
        }
      }
    }
    terrain_tiles_.emplace(cache_key, resolved);
    return resolved;
  }

  Roo::sptr_val TileLookup::substitution_for(const Roo::sptr_val& tile_ref) const
  {
    if (!substitutions_ || substitutions_->type != Roo::Value::Type::MAP)
    {
      return Roo::Constant::NIL;
    }
    return Roo::Dict::get_property(substitutions_, tile_ref);
  }

  Roo::sptr_val TileLookup::tile_for_ref(const Roo::sptr_val& layer,
                                         const Roo::sptr_val& tile_ref)
  {
    auto data_kind = Roo::Dict::get_property(*layer, "data-kind");
    if (data_kind->type == Roo::Value::Type::KEYWORD && data_kind->str() == "terrain")
    {
      return terrain_tile(Roo::Dict::get_property(*layer, "terrain-set"), tile_ref);
    }
    return tile_definition(Roo::Dict::get_property(*layer, "tileset"), tile_ref);
  }

  ResolvedTileRef TileLookup::resolve_tile_ref(const Roo::sptr_val& layer,
                                               const Roo::sptr_val& stack_ref)
  {
    Roo::sptr_val tile_ref = tile_ref_value(stack_ref);
    Roo::sptr_val substitution = substitution_for(tile_ref);
    Roo::sptr_val effective_layer = stack_ref_layer(layer, stack_ref);
    Roo::sptr_val substituted_ref = substituted_tile_ref(tile_ref, substitution);
    return {tile_for_ref(effective_layer, substituted_ref),
            tile_ref,
            stack_ref,
            effective_layer,
            substitution};
  }

  std::vector<ResolvedTileRef> TileLookup::layer_cell_tiles(const Roo::sptr_val& layer,
                                                            const Roo::sptr_val& cell)
  {
    auto kind = Roo::Dict::get_property(*layer, "kind");
    if (kind->type == Roo::Value::Type::KEYWORD && kind->str() == "tile-stack")
    {
      std::vector<ResolvedTileRef> tiles;
      auto refs = cell && (cell->type == Roo::Value::Type::VECTOR ||
                           cell->type == Roo::Value::Type::LIST)
                    ? Roo::get_children(*cell)
                    : std::vector<Roo::sptr_val>{cell};
      for (const auto& tile_ref : refs)
      {
        if (!supported_ref_for_layer(layer, tile_ref)) continue;
        auto resolved = resolve_tile_ref(layer, tile_ref);
        if (resolved.tile && resolved.tile->type != Roo::Value::Type::NIL)
        {
          tiles.push_back(resolved);
        }
      }
      return tiles;
    }
    if (!supported_ref_for_layer(layer, cell)) return {};
    auto resolved = resolve_tile_ref(layer, cell);
    return !resolved.tile || resolved.tile->type == Roo::Value::Type::NIL
             ? std::vector<ResolvedTileRef>{}
             : std::vector<ResolvedTileRef>{resolved};
  }

  Roo::sptr_val resolve_tile(const Roo::sptr_val& tileset, const Roo::sptr_val& tile_ref)
  {
    auto tilemap = Roo::map({Roo::keyword("tilesets"), Roo::vector({tileset})});
    TileLookup lookup(tilemap, Roo::Constant::NIL);
    return lookup.tile_definition(Roo::Dict::get_property(*tileset, "id"), tile_ref);
  }
} // namespace Pixils::Tilemap
