#include "tilemap_substitution.h"

#include <optional>
#include <roo/exception.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <string>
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
        if (out_choice.tile->type != Roo::Value::Type::NIL && out_choice.weight > 0)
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

    Roo::sptr_val substitution_config(const Roo::sptr_val& tile)
    {
      auto config = prop(tile, "substitution");
      if (config->type != Roo::Value::Type::NIL) return config;
      config = prop(tile, "tile-substitution");
      if (config->type != Roo::Value::Type::NIL) return config;
      return prop(tile, "substitutions");
    }

    std::vector<TileSubstitutionRule> substitution_rules(const Roo::sptr_val& tilemap,
                                                         const Roo::sptr_val& opts)
    {
      std::vector<TileSubstitutionRule> out;
      auto explicit_rules = prop(opts, "tile-substitution-rules");
      if (explicit_rules->type == Roo::Value::Type::NIL)
        explicit_rules = prop(tilemap, "tile-substitution-rules");
      for (const auto& rule_value : seq_children(explicit_rules))
      {
        TileSubstitutionRule rule;
        rule.tileset = prop(rule_value, "tileset");
        rule.tile = prop(rule_value, "tile")->type == Roo::Value::Type::NIL
                      ? prop(rule_value, "source-tile")
                      : prop(rule_value, "tile");
        rule.algorithm = prop(rule_value, "algorithm");
        rule.seed = int_prop(rule_value, "seed", 0);
        rule.choices = substitution_choices(rule_value);
        out.push_back(rule);
      }

      auto tilesets = prop(opts, "tilesets");
      if (tilesets->type == Roo::Value::Type::NIL) tilesets = prop(tilemap, "tilesets");
      for (const auto& tileset : seq_children(tilesets))
      {
        for (const auto& tile : seq_children(prop(tileset, "tiles")))
        {
          if (auto rule = substitution_rule_from_config(prop(tileset, "id"),
                                                        prop(tile, "id"),
                                                        substitution_config(tile)))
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
      if (rule.algorithm->type != Roo::Value::Type::NIL &&
          !keyword_named(rule.algorithm, "weighted-random"))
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
      if (tile_ref->type == Roo::Value::Type::NIL) return tile_ref;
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

    Roo::sptr_val substitute_layer_tile_refs(const std::vector<TileSubstitutionRule>& rules,
                                             const Roo::sptr_val& layer,
                                             int origin_x,
                                             int origin_y)
    {
      if (!keyword_named(prop(layer, "data-kind"), "tile-ref")) return layer;
      auto source_rows = seq_children(prop(layer, "tiles"));
      Roo::sptr_val_v rows;
      rows.reserve(source_rows.size());
      for (int y = 0; y < static_cast<int>(source_rows.size()); y++)
      {
        auto row = seq_children(source_rows[y]);
        for (int x = 0; x < static_cast<int>(row.size()); x++)
        {
          row[x] = apply_substitution_rules_to_cell(rules,
                                                    layer,
                                                    row[x],
                                                    origin_x + x,
                                                    origin_y + y);
        }
        rows.push_back(Roo::Value::vector(row));
      }
      auto result = Roo::Dict::shallow_copy(layer);
      Roo::Dict::set_property(result, Roo::keyword("tiles"), Roo::Value::vector(rows));
      return result;
    }

  } // namespace

  void substitute_tile_refs(const Roo::sptr_val& tilemap,
                            const Roo::sptr_val& opts,
                            std::vector<Roo::sptr_val>& layers,
                            int origin_x,
                            int origin_y)
  {
    auto rules = substitution_rules(tilemap, opts);
    if (rules.empty()) return;
    for (auto& layer : layers)
    {
      layer = substitute_layer_tile_refs(rules, layer, origin_x, origin_y);
    }
  }
} // namespace Pixils::Tilemap
