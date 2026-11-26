#include "tilemap_query.h"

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
      return Roo::Value::map({Roo::keyword("x"),
                              Roo::Value::number(x),
                              Roo::keyword("y"),
                              Roo::Value::number(y)});
    }

    Roo::sptr_val layer_cell_match_value(const Roo::sptr_val& layer,
                                         int layer_index,
                                         int x,
                                         int y,
                                         const Roo::sptr_val& tile_ref)
    {
      return Roo::Value::map({Roo::keyword("position"),
                              position_value(x, y),
                              Roo::keyword("x"),
                              Roo::Value::number(x),
                              Roo::keyword("y"),
                              Roo::Value::number(y),
                              Roo::keyword("layer-id"),
                              prop(layer, "id"),
                              Roo::keyword("layer-index"),
                              Roo::Value::number(layer_index),
                              Roo::keyword("tile-ref"),
                              tile_ref});
    }

  } // namespace

  Roo::sptr_val find_layer_cells(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    if (!tilemap || tilemap->type != Roo::Value::Type::MAP) return Roo::Constant::NIL;

    auto layer_selectors = prop(opts, "layers");
    auto role = value_filter(prop(opts, "role"));
    auto data_kind = value_filter(prop(opts, "data-kind"));
    auto tile_refs = value_filter(prop(opts, "tile-refs"));
    bool include_empty = Roo::is_truthy(*prop(opts, "include-empty?"));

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

      auto rows = seq_children(prop(layer, "tiles"));
      for (int y = 0; y < static_cast<int>(rows.size()); y++)
      {
        auto row = seq_children(rows[y]);
        for (int x = 0; x < static_cast<int>(row.size()); x++)
        {
          auto tile_ref = row[x];
          if (!include_empty && tile_ref->type == Roo::Value::Type::NIL) continue;
          if (!filter_matches(tile_refs, tile_ref)) continue;
          matches.push_back(layer_cell_match_value(layer, layer_index, x, y, tile_ref));
        }
      }
      layer_index++;
    }

    return Roo::Value::vector(matches);
  }

} // namespace Pixils::Tilemap
