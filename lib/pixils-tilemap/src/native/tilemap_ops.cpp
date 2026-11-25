#include "tilemap_ops.h"

#include <algorithm>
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
    std::string package_last_error;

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

    [[maybe_unused]] bool keyword_named(const Roo::sptr_val& value,
                                        const std::string& expected)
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

    bool truthy_prop(const Roo::sptr_val& map, const std::string& key)
    {
      auto value = prop(map, key);
      return value && Roo::is_truthy(*value);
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

    [[maybe_unused]] Roo::sptr_val render_layer_id_value(
      const Roo::sptr_val& source_layer_id,
      const Roo::sptr_val& tileset)
    {
      return keyword_value(id_label(source_layer_id) + "/" + id_label(tileset));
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

    [[maybe_unused]] std::vector<std::vector<Roo::sptr_val>> empty_rows(int width,
                                                                        int height)
    {
      std::vector<std::vector<Roo::sptr_val>> rows;
      rows.reserve(std::max(0, height));
      for (int y = 0; y < height; y++)
      {
        rows.emplace_back(std::max(0, width), Roo::Constant::NIL);
      }
      return rows;
    }

    [[maybe_unused]] Roo::sptr_val tile_at(
      const std::vector<std::vector<Roo::sptr_val>>& rows,
      int x,
      int y)
    {
      if (y < 0 || y >= static_cast<int>(rows.size())) return Roo::Constant::NIL;
      const auto& row = rows[y];
      if (x < 0 || x >= static_cast<int>(row.size())) return Roo::Constant::NIL;
      return row[x];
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
      if (!selectors || selectors->type == Roo::Value::Type::NIL) return true;
      if (selectors->type == Roo::Value::Type::VECTOR ||
          selectors->type == Roo::Value::Type::LIST)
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

    Roo::sptr_val find_layer_cells_impl(const Roo::sptr_val& tilemap,
                                        const Roo::sptr_val& opts)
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
            if (!include_empty && tile_ref->type == Roo::Value::Type::NIL) continue;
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

    Roo::sptr_val live_base_tilemap_impl(const Roo::sptr_val& tilemap,
                                         const Roo::sptr_val& opts)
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

  } // namespace

  Roo::sptr_val find_layer_cells(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    return find_layer_cells_impl(tilemap, opts);
  }

  Roo::sptr_val live_base_tilemap(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    return live_base_tilemap_impl(tilemap, opts);
  }
} // namespace Pixils::Tilemap
