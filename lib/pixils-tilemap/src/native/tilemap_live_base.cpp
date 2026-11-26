#include "tilemap_live_base.h"

#include <cstdint>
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
    bool same_value(const Roo::sptr_val& a, const Roo::sptr_val& b)
    {
      auto left = a ? a : Roo::Constant::NIL;
      auto right = b ? b : Roo::Constant::NIL;
      return *left == *right;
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

    std::unordered_set<std::string> value_filter(const Roo::sptr_val& values)
    {
      std::unordered_set<std::string> out;
      if (!values || values->type == Roo::Value::Type::NIL) return out;
      if (values->type == Roo::Value::Type::MAP)
      {
        for (const auto& key : Roo::Dict::keys(*values))
          out.insert(value_key(key));
        return out;
      }
      if (values->type == Roo::Value::Type::VECTOR || values->type == Roo::Value::Type::LIST)
      {
        for (const auto& value : Roo::get_children(*values))
          out.insert(value_key(value));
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

    int64_t packed_position_key(int x, int y)
    {
      return (static_cast<int64_t>(static_cast<uint32_t>(x)) << 32) |
             static_cast<uint32_t>(y);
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
        if (!overwrite &&
            Roo::Dict::get_property(target, key)->type != Roo::Value::Type::NIL)
          continue;
        Roo::Dict::set_property(target, key, Roo::Dict::get_property(properties, key));
      }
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
              (tile_ref->type != Roo::Value::Type::NIL &&
               filter_matches(masked_tile_refs, tile_ref)))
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
      Roo::Dict::set_property(layer, Roo::keyword("tiles"), rows_value(rows));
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

  } // namespace

  Roo::sptr_val live_base_tilemap(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;
    auto layers = prop(tilemap, "layers");
    auto base_layer_id = prop(opts, "base-layer-id");

    auto out = Roo::Dict::shallow_copy(tilemap);
    apply_properties(out, prop(opts, "tilemap-props"), true);
    Roo::Dict::set_property(
      out,
      Roo::keyword("layers"),
      live_base_tiled_layers(layers,
                             base_layer_id,
                             value_filter(prop(opts, "masked-tile-refs")),
                             position_filter(prop(opts, "masked-positions")),
                             prop(opts, "base-layer-props"),
                             prop(opts, "overlay-layer-defaults")));
    return out;
  }

} // namespace Pixils::Tilemap
