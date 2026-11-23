#include <pixils/asset/registry.h>
#include <pixils/binding/color_namespace.h>
#include <pixils/binding/pixils_namespace.h>
#include <pixils/binding/point_namespace.h>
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
#include <roo/context.h>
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

    const Pixils::Color DEFAULT_GRID_COLOR{0x12, 0x15, 0x18};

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

  std::string value_key(const Roo::sptr_val& value)
  {
    return nil_value(value) ? "nil" : value->to_string();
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

  double number_prop(const Roo::sptr_val& map, const std::string& key, double fallback)
  {
    auto value = prop(map, key);
    if (nil_value(value)) return fallback;
    if (value->type != Roo::Value::Type::NUMBER)
    {
      throw Roo::TypeError(":" + key + " must be a number");
    }
    return value->num().get_double();
  }

  void draw_tile(Pixils::RenderContext& rc,
                 const Roo::sptr_val& tile,
                 const Pixils::Rect& rect,
                 double zoom);

  void draw_tile(Roo::Context& roo_context,
                 Pixils::RenderContext& rc,
                 const Roo::sptr_val& tile,
                 const Pixils::Rect& rect,
                 double zoom,
                 const Roo::sptr_val& render_opts);

  Pixils::Rect rect_from_map(const Roo::sptr_val& map)
  {
    return Pixils::Rect{int_prop(map, "x", 0),
                        int_prop(map, "y", 0),
                        int_prop(map, "w", 0),
                        int_prop(map, "h", 0)};
  }

  std::optional<Pixils::Rect> optional_rect_prop(const Roo::sptr_val& map,
                                                 const std::string& key)
  {
    auto value = prop(map, key);
    if (nil_value(value)) return std::nullopt;
    if (value->type != Roo::Value::Type::MAP)
    {
      throw Roo::TypeError(":" + key + " must be a rect map");
    }
    return rect_from_map(value);
  }

  Pixils::Rect intersect_clip_rect(const std::optional<Pixils::Rect>& current,
                                   const Pixils::Rect& requested)
  {
    if (!current) return requested;

    int x1 = std::max(current->x, requested.x);
    int y1 = std::max(current->y, requested.y);
    int x2 = std::min(current->x + current->w, requested.x + requested.w);
    int y2 = std::min(current->y + current->h, requested.y + requested.h);

    return Pixils::Rect{x1, y1, std::max(0, x2 - x1), std::max(0, y2 - y1)};
  }

  int ceil_positive_div(int value, int divisor)
  {
    value = std::max(0, value);
    int q = value / divisor;
    return q * divisor == value ? q : q + 1;
  }

  struct AxisRange
  {
    int start = 0;
    int end = 0;
  };

  AxisRange render_axis_range(int size, int offset, int tile_size, int max_count)
  {
    if (size <= 0 || tile_size <= 0 || max_count <= 0) return {};

    int start = std::max(0, std::min(max_count, std::max(0, offset) / tile_size));
    int end = std::max(0, std::min(max_count, ceil_positive_div(size + offset, tile_size)));
    return AxisRange{start, std::max(start, end)};
  }

  struct RenderRanges
  {
    AxisRange x;
    AxisRange y;
  };

  struct DrawRangePadding
  {
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
  };

  struct TileDim
  {
    int w = 16;
    int h = 16;
  };

  struct FloatRect
  {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;

    SDL_FRect to_SDL_frect() const
    {
      return SDL_FRect{static_cast<float>(x),
                       static_cast<float>(y),
                       static_cast<float>(w),
                       static_cast<float>(h)};
    }
  };

  TileDim tile_dim_value(const Roo::sptr_val& value, int fallback)
  {
    if (nil_value(value)) return TileDim{fallback, fallback};
    if (value->type == Roo::Value::Type::NUMBER)
    {
      int size = std::max(1, value->num().get_int());
      return TileDim{size, size};
    }
    if (value->type == Roo::Value::Type::MAP)
    {
      return TileDim{std::max(1, int_prop(value, "w", fallback)),
                     std::max(1, int_prop(value, "h", fallback))};
    }
    throw Roo::TypeError(":tile-size must be a number or dimension map");
  }

  struct RenderInput
  {
    int map_width = 0;
    int map_height = 0;
    TileDim tile_size;
    double zoom = 1.0;
    Pixils::Rect target_rect{0, 0, 0, 0};
    bool has_target_rect = false;
    Pixils::Rect offset{0, 0, 0, 0};
    Pixils::Rect render_offset{0, 0, 0, 0};
    RenderRanges ranges;
  };

  TileDim scaled_tile_size(const RenderInput& input)
  {
    return TileDim{
      std::max(1, static_cast<int>(std::round(input.tile_size.w * input.zoom))),
      std::max(1, static_cast<int>(std::round(input.tile_size.h * input.zoom)))};
  }

  double scaled_tile_width(const RenderInput& input)
  {
    return static_cast<double>(input.tile_size.w) * input.zoom;
  }

  double scaled_tile_height(const RenderInput& input)
  {
    return static_cast<double>(input.tile_size.h) * input.zoom;
  }

  bool effectively_integer(double value)
  {
    return std::abs(value - std::round(value)) < 0.000001;
  }

  bool has_fractional_scaled_tile_size(const RenderInput& input)
  {
    return !effectively_integer(scaled_tile_width(input)) ||
           !effectively_integer(scaled_tile_height(input));
  }

  double integer_scaled_tile_zoom(const RenderInput& input)
  {
    double width_zoom =
      std::ceil(scaled_tile_width(input)) / static_cast<double>(input.tile_size.w);
    double height_zoom =
      std::ceil(scaled_tile_height(input)) / static_cast<double>(input.tile_size.h);
    return std::max(width_zoom, height_zoom);
  }

  RenderRanges render_ranges(const RenderInput& input)
  {
    TileDim size = scaled_tile_size(input);
    Pixils::Rect rect =
      input.has_target_rect
        ? input.target_rect
        : Pixils::Rect{0, 0, input.map_width * size.w, input.map_height * size.h};
    return RenderRanges{render_axis_range(rect.w, input.offset.x, size.w, input.map_width),
                        render_axis_range(rect.h, input.offset.y, size.h, input.map_height)};
  }

  RenderInput render_input(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    RenderInput input;
    input.map_width = int_prop(tilemap, "width", 0);
    input.map_height = int_prop(tilemap, "height", 0);
    input.tile_size = tile_dim_value(prop(tilemap, "tile-size"), 16);
    input.zoom = number_prop(opts, "zoom", 1.0);

    const Pixils::Point& offset = Roo::obj<Pixils::Point>(*prop(opts, "offset"));
    input.offset.x = static_cast<int>(offset.x);
    input.offset.y = static_cast<int>(offset.y);

    auto target_rect = optional_rect_prop(opts, "target-rect");
    if (target_rect)
    {
      input.has_target_rect = true;
      input.target_rect = *target_rect;
      input.render_offset.x = input.offset.x - input.target_rect.x;
      input.render_offset.y = input.offset.y - input.target_rect.y;
    }
    else
    {
      input.render_offset = input.offset;
    }

    input.ranges = render_ranges(input);
    return input;
  }

  bool int_vector_contains(const Roo::sptr_val& values, int target)
  {
    if (!seq_value(values)) return false;
    for (const auto& value : Roo::get_children(*values))
    {
      if (value && value->type == Roo::Value::Type::NUMBER &&
          value->num().get_int() == target)
      {
        return true;
      }
    }
    return false;
  }

  Roo::sptr_val layers_value(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    auto layers = prop(opts, "layers");
    if (!nil_value(layers)) return layers;
    return prop(tilemap, "layers");
  }

  bool supported_tile_ref(const Roo::sptr_val& tile_ref)
  {
    if (nil_value(tile_ref) || tile_ref->type == Roo::Value::Type::KEYWORD ||
        tile_ref->type == Roo::Value::Type::NUMBER)
    {
      return true;
    }
    if (!tile_ref || tile_ref->type != Roo::Value::Type::MAP) return false;

    auto data_kind = prop(tile_ref, "data-kind");
    if (!nil_value(data_kind) && !keyword_named(data_kind, "tile-ref") &&
        !keyword_named(data_kind, "terrain"))
    {
      return false;
    }
    auto tile = prop(tile_ref, "tile");
    return supported_tile_ref(nil_value(tile) ? prop(tile_ref, "tile-ref") : tile);
  }

  bool supported_terrain_ref(const Roo::sptr_val& terrain_ref)
  {
    return nil_value(terrain_ref) || terrain_ref->type == Roo::Value::Type::KEYWORD ||
           terrain_ref->type == Roo::Value::Type::NUMBER;
  }

  struct TileLookup
  {
    std::unordered_map<std::string, std::vector<Roo::sptr_val>> tiles;
    std::unordered_map<std::string, std::unordered_map<std::string, Roo::sptr_val>> by_id;
    Roo::sptr_val prepared;
    std::unordered_map<std::string, Roo::sptr_val> terrain_sets;
    std::unordered_map<std::string, Roo::sptr_val> terrain_tiles;
    Roo::sptr_val substitutions;
  };

  TileLookup tile_lookup(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts)
  {
    TileLookup out;
    out.prepared = prop(opts, "prepared-tilesets");
    out.substitutions = prop(opts, "tile-substitutions");

    for (const auto& tilesets : {prop(tilemap, "tilesets"), prop(opts, "tilesets")})
    {
      if (!seq_value(tilesets)) continue;
      for (const auto& tileset : Roo::get_children(*tilesets))
      {
        std::string tileset_key = value_key(prop(tileset, "id"));
        if (out.tiles.contains(tileset_key)) continue;
        auto& tiles = out.tiles[tileset_key];
        auto& by_id = out.by_id[tileset_key];
        auto tile_values = prop(tileset, "tiles");
        if (!seq_value(tile_values)) continue;
        for (const auto& tile : Roo::get_children(*tile_values))
        {
          tiles.push_back(tile);
          by_id[value_key(prop(tile, "id"))] = tile;
        }
      }
    }
    auto terrain_sets = prop(opts, "terrain-sets");
    if (seq_value(terrain_sets))
    {
      for (const auto& terrain_set : Roo::get_children(*terrain_sets))
      {
        std::string key = value_key(prop(terrain_set, "id"));
        if (!out.terrain_sets.contains(key)) out.terrain_sets.emplace(key, terrain_set);
      }
    }
    return out;
  }

  Roo::sptr_val tile_definition(const TileLookup& lookup,
                                const Roo::sptr_val& tileset,
                                const Roo::sptr_val& tile_ref)
  {
    if (nil_value(tile_ref)) return Roo::Constant::NIL;
    if (!nil_value(lookup.prepared))
    {
      auto prepared = Roo::Dict::get_property(lookup.prepared, tileset);
      if (nil_value(prepared)) return Roo::Constant::NIL;
      if (tile_ref->type == Roo::Value::Type::KEYWORD)
      {
        return Roo::Dict::get_property(prop(prepared, "tile-by-id"), tile_ref);
      }
      auto prepared_tiles = prop(prepared, "tiles");
      if (!seq_value(prepared_tiles)) return Roo::Constant::NIL;
      auto tiles = Roo::get_children(*prepared_tiles);
      if (tiles.empty() || tile_ref->type != Roo::Value::Type::NUMBER) return Roo::Constant::NIL;
      int index = std::clamp(tile_ref->num().get_int(), 0, static_cast<int>(tiles.size()) - 1);
      return tiles[index];
    }

    auto found = lookup.tiles.find(value_key(tileset));
    if (found == lookup.tiles.end()) return Roo::Constant::NIL;
    if (tile_ref->type == Roo::Value::Type::KEYWORD)
    {
      const auto& by_id = lookup.by_id.at(value_key(tileset));
      auto tile = by_id.find(value_key(tile_ref));
      return tile == by_id.end() ? Roo::Constant::NIL : tile->second;
    }
    if (tile_ref->type != Roo::Value::Type::NUMBER || found->second.empty()) return Roo::Constant::NIL;
    int index = std::clamp(tile_ref->num().get_int(), 0, static_cast<int>(found->second.size()) - 1);
    return found->second[index];
  }

  Roo::sptr_val raw_tile_definition(const TileLookup& lookup,
                                    const Roo::sptr_val& tileset,
                                    const Roo::sptr_val& tile_ref)
  {
    if (nil_value(tile_ref)) return Roo::Constant::NIL;
    auto found = lookup.tiles.find(value_key(tileset));
    if (found == lookup.tiles.end()) return Roo::Constant::NIL;
    if (tile_ref->type == Roo::Value::Type::KEYWORD)
    {
      const auto& by_id = lookup.by_id.at(value_key(tileset));
      auto tile = by_id.find(value_key(tile_ref));
      return tile == by_id.end() ? Roo::Constant::NIL : tile->second;
    }
    if (tile_ref->type != Roo::Value::Type::NUMBER || found->second.empty())
    {
      return Roo::Constant::NIL;
    }
    int index = std::clamp(tile_ref->num().get_int(),
                           0,
                           static_cast<int>(found->second.size()) - 1);
    return found->second[index];
  }

  Roo::sptr_val terrain_tile(TileLookup& lookup,
                             const Roo::sptr_val& terrain_set_id,
                             const Roo::sptr_val& terrain_ref)
  {
    if (nil_value(terrain_ref)) return Roo::Constant::NIL;
    std::string cache_key = value_key(terrain_set_id) + "\n" + value_key(terrain_ref);
    if (auto found = lookup.terrain_tiles.find(cache_key); found != lookup.terrain_tiles.end())
    {
      return found->second;
    }

    Roo::sptr_val resolved = Roo::Constant::NIL;
    if (auto set = lookup.terrain_sets.find(value_key(terrain_set_id));
        set != lookup.terrain_sets.end())
    {
      auto terrains = prop(set->second, "terrains");
      if (seq_value(terrains))
      {
        auto definitions = Roo::get_children(*terrains);
        Roo::sptr_val terrain = Roo::Constant::NIL;
        if (terrain_ref->type == Roo::Value::Type::KEYWORD)
        {
          for (const auto& candidate : definitions)
          {
            if (value_key(prop(candidate, "id")) == value_key(terrain_ref))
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
        if (!nil_value(terrain))
        {
          auto tileset = prop(terrain, "tileset");
          if (nil_value(tileset)) tileset = prop(set->second, "tileset");
          auto preview = prop(terrain, "tile");
          if (nil_value(preview)) preview = prop(terrain, "preview-tile");
          if (nil_value(preview)) preview = prop(terrain, "preview");
          resolved = raw_tile_definition(lookup, tileset, preview);
        }
      }
    }
    lookup.terrain_tiles.emplace(cache_key, resolved);
    return resolved;
  }

  Roo::sptr_val tile_ref_value(const Roo::sptr_val& tile_ref)
  {
    if (!tile_ref || tile_ref->type != Roo::Value::Type::MAP) return tile_ref;
    auto tile = prop(tile_ref, "tile");
    return nil_value(tile) ? prop(tile_ref, "tile-ref") : tile;
  }

  Roo::sptr_val substitution_for(const TileLookup& lookup, const Roo::sptr_val& tile_ref)
  {
    if (!lookup.substitutions || lookup.substitutions->type != Roo::Value::Type::MAP)
    {
      return Roo::Constant::NIL;
    }
    return Roo::Dict::get_property(lookup.substitutions, tile_ref);
  }

  Roo::sptr_val substituted_tile_ref(const Roo::sptr_val& tile_ref,
                                     const Roo::sptr_val& substitution)
  {
    if (substitution && substitution->type == Roo::Value::Type::MAP)
    {
      auto replacement = prop(substitution, "tile");
      return nil_value(replacement) ? tile_ref : replacement;
    }
    return nil_value(substitution) ? tile_ref : substitution;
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
    auto tile_ref = tile_ref_value(stack_ref);
    return keyword_named(prop(effective_layer, "data-kind"), "terrain")
             ? supported_terrain_ref(tile_ref)
             : supported_tile_ref(stack_ref);
  }

  Roo::sptr_val tile_for_ref(TileLookup& lookup,
                             const Roo::sptr_val& layer,
                             const Roo::sptr_val& tile_ref)
  {
    auto data_kind = prop(layer, "data-kind");
    if (keyword_named(data_kind, "terrain"))
    {
      return terrain_tile(lookup, prop(layer, "terrain-set"), tile_ref);
    }
    return tile_definition(lookup, prop(layer, "tileset"), tile_ref);
  }

  struct ResolvedTileRef
  {
    Roo::sptr_val tile;
    Roo::sptr_val tile_ref;
    Roo::sptr_val stack_ref;
    Roo::sptr_val layer;
    Roo::sptr_val substitution;
  };

  ResolvedTileRef resolve_tile_ref(TileLookup& lookup,
                                   const Roo::sptr_val& layer,
                                   const Roo::sptr_val& stack_ref)
  {
    Roo::sptr_val tile_ref = tile_ref_value(stack_ref);
    Roo::sptr_val substitution = substitution_for(lookup, tile_ref);
    Roo::sptr_val effective_layer = stack_ref_layer(layer, stack_ref);
    Roo::sptr_val substituted_ref = substituted_tile_ref(tile_ref, substitution);
    return {tile_for_ref(lookup, effective_layer, substituted_ref),
            tile_ref,
            stack_ref,
            effective_layer,
            substitution};
  }

  std::vector<ResolvedTileRef> layer_cell_tiles(TileLookup& lookup,
                                                const Roo::sptr_val& layer,
                                                const Roo::sptr_val& cell)
  {
    if (keyword_named(prop(layer, "kind"), "tile-stack"))
    {
      std::vector<ResolvedTileRef> tiles;
      auto refs = seq_value(cell) ? Roo::get_children(*cell)
                                  : std::vector<Roo::sptr_val>{cell};
      for (const auto& tile_ref : refs)
      {
        if (!supported_ref_for_layer(layer, tile_ref)) continue;
        auto resolved = resolve_tile_ref(lookup, layer, tile_ref);
        if (!nil_value(resolved.tile)) tiles.push_back(resolved);
      }
      return tiles;
    }
    if (!supported_ref_for_layer(layer, cell)) return {};
    auto resolved = resolve_tile_ref(lookup, layer, cell);
    return nil_value(resolved.tile) ? std::vector<ResolvedTileRef>{}
                                    : std::vector<ResolvedTileRef>{resolved};
  }

  bool supported_layer(const Roo::sptr_val& layer)
  {
    if (!layer || layer->type != Roo::Value::Type::MAP) return false;

    auto kind = prop(layer, "kind");
    if (keyword_named(kind, "prepared-tile-stack"))
    {
      return true;
    }

    auto data_kind = prop(layer, "data-kind");
    return nil_value(data_kind) || keyword_named(data_kind, "tile-ref") ||
           keyword_named(data_kind, "terrain");
  }

  Roo::sptr_val layer_cell(const Roo::sptr_val& tiles, int x, int y)
  {
    if (!seq_value(tiles)) return Roo::Constant::NIL;
    auto rows = Roo::get_children(*tiles);
    if (y < 0 || y >= static_cast<int>(rows.size())) return Roo::Constant::NIL;
    auto row = rows[y];
    if (!seq_value(row)) return Roo::Constant::NIL;
    auto cells = Roo::get_children(*row);
    if (x < 0 || x >= static_cast<int>(cells.size())) return Roo::Constant::NIL;
    return cells[x];
  }

  std::vector<Roo::sptr_val> tile_stack(const Roo::sptr_val& cell)
  {
    if (!seq_value(cell)) return {};
    return Roo::get_children(*cell);
  }

  Pixils::Rect tile_rect(const RenderInput& input, int x, int y)
  {
    TileDim size = scaled_tile_size(input);
    return Pixils::Rect{(x * size.w) - input.render_offset.x,
                        (y * size.h) - input.render_offset.y,
                        size.w,
                        size.h};
  }

  SDL_Rect centered_dest(const Pixils::Rect& rect, int source_w, int source_h)
  {
    double scale = std::min(static_cast<double>(rect.w) / static_cast<double>(source_w),
                            static_cast<double>(rect.h) / static_cast<double>(source_h));
    int width = static_cast<int>(std::round(source_w * scale));
    int height = static_cast<int>(std::round(source_h * scale));
    return SDL_Rect{rect.x + ((rect.w - width) / 2),
                    rect.y + ((rect.h - height) / 2),
                    width,
                    height};
  }

  bool explicit_draw_geometry(const Roo::sptr_val& tile)
  {
    return !nil_value(prop(tile, "draw-offset")) || !nil_value(prop(tile, "draw-size"));
  }

  TileDim tile_draw_size(const Roo::sptr_val& tile, int source_w, int source_h)
  {
    auto size = prop(tile, "draw-size");
    if (!nil_value(size) && size->type == Roo::Value::Type::MAP)
    {
      return TileDim{std::max(1, int_prop(size, "w", source_w)),
                     std::max(1, int_prop(size, "h", source_h))};
    }
    return TileDim{std::max(1, source_w), std::max(1, source_h)};
  }

  SDL_Rect explicit_draw_dest(const Roo::sptr_val& tile,
                              const Pixils::Rect& rect,
                              int source_w,
                              int source_h,
                              double zoom)
  {
    auto offset = prop(tile, "draw-offset");
    int offset_x = 0;
    int offset_y = 0;
    if (!nil_value(offset) && offset->type == Roo::Value::Type::MAP)
    {
      offset_x = int_prop(offset, "x", 0);
      offset_y = int_prop(offset, "y", 0);
    }

    TileDim size = tile_draw_size(tile, source_w, source_h);
    return SDL_Rect{rect.x + static_cast<int>(std::round(offset_x * zoom)),
                    rect.y + static_cast<int>(std::round(offset_y * zoom)),
                    static_cast<int>(std::round(size.w * zoom)),
                    static_cast<int>(std::round(size.h * zoom))};
  }

  bool image_key(const Roo::sptr_val& tile, std::string* bundle, std::string* asset)
  {
    auto image = prop(tile, "image");
    if (!image || image->type != Roo::Value::Type::KEYWORD) return false;
    auto [qualified_bundle, qualified_asset] = image->qual();
    *bundle = qualified_bundle;
    *asset = qualified_asset;
    return !bundle->empty() && !asset->empty();
  }

  std::pair<std::string, std::string> resource_key(const Roo::sptr_val& value)
  {
    if (!value || value->type != Roo::Value::Type::KEYWORD) return {"", ""};
    auto [bundle, asset] = value->qual();
    return {bundle, asset};
  }

  std::optional<SDL_Rect> source_rect(const Roo::sptr_val& tile)
  {
    auto source = prop(tile, "source");
    if (nil_value(source)) return std::nullopt;
    if (source->type != Roo::Value::Type::MAP) return std::nullopt;
    Pixils::Rect rect = rect_from_map(source);
    if (rect.w <= 0 || rect.h <= 0) return std::nullopt;
    return rect.to_SDL_rect();
  }

  DrawRangePadding max_padding(const DrawRangePadding& a, const DrawRangePadding& b)
  {
    return DrawRangePadding{std::max(a.left, b.left),
                            std::max(a.right, b.right),
                            std::max(a.top, b.top),
                            std::max(a.bottom, b.bottom)};
  }

  bool tile_source_size(Pixils::RenderContext& rc,
                        const Roo::sptr_val& tile,
                        int* source_w,
                        int* source_h)
  {
    if (auto source = source_rect(tile))
    {
      *source_w = source->w;
      *source_h = source->h;
      return true;
    }

    auto draw_size = prop(tile, "draw-size");
    if (!nil_value(draw_size) && draw_size->type == Roo::Value::Type::MAP)
    {
      *source_w = int_prop(draw_size, "w", 0);
      *source_h = int_prop(draw_size, "h", 0);
      return *source_w > 0 && *source_h > 0;
    }

    std::string bundle;
    std::string asset;
    if (!image_key(tile, &bundle, &asset) || !rc.asset_registry) return false;
    SDL_Texture* texture = rc.asset_registry->get_image(bundle, asset);
    if (!texture) return false;
    get_texture_size(texture, source_w, source_h);
    return *source_w > 0 && *source_h > 0;
  }

  bool intrinsic_tile_size(Pixils::RenderContext& rc,
                           const Roo::sptr_val& tile,
                           int* width,
                           int* height)
  {
    std::string type = value_name(prop(tile, "type"));
    if (type == "image" || type == "sprite")
    {
      return tile_source_size(rc, tile, width, height);
    }
    if (type != "transition-mask" && type != "transition-overlay") return false;

    auto size = prop(tile, "size");
    if (nil_value(size)) size = prop(prop(tile, "mask-source"), "size");
    if (nil_value(size) || size->type != Roo::Value::Type::MAP) return false;
    *width = int_prop(size, "w", 0);
    *height = int_prop(size, "h", 0);
    return *width > 0 && *height > 0;
  }

  DrawRangePadding draw_range_padding_for_tile(Pixils::RenderContext& rc,
                                               const Roo::sptr_val& tile,
                                               const RenderInput& input)
  {
    if (!tile || tile->type != Roo::Value::Type::MAP || !explicit_draw_geometry(tile))
    {
      return {};
    }

    std::string type = value_name(prop(tile, "type"));
    if (type != "sprite" && type != "image") return {};

    int source_w = 0;
    int source_h = 0;
    if (!tile_source_size(rc, tile, &source_w, &source_h)) return {};

    TileDim size = tile_draw_size(tile, source_w, source_h);
    auto offset = prop(tile, "draw-offset");
    int offset_x = 0;
    int offset_y = 0;
    if (!nil_value(offset) && offset->type == Roo::Value::Type::MAP)
    {
      offset_x = int_prop(offset, "x", 0);
      offset_y = int_prop(offset, "y", 0);
    }

    return DrawRangePadding{
      ceil_positive_div(std::max(0, -offset_x), input.tile_size.w),
      ceil_positive_div(std::max(0, (offset_x + size.w) - input.tile_size.w),
                        input.tile_size.w),
      ceil_positive_div(std::max(0, -offset_y), input.tile_size.h),
      ceil_positive_div(std::max(0, (offset_y + size.h) - input.tile_size.h),
                        input.tile_size.h)};
  }

  DrawRangePadding draw_range_padding_for_layers(Pixils::RenderContext& rc,
                                                 const Roo::sptr_val& layers,
                                                 const Roo::sptr_val& hidden,
                                                 TileLookup& lookup,
                                                 const RenderInput& input)
  {
    if (!seq_value(layers)) return {};

    DrawRangePadding padding;
    int index = 0;
    for (const auto& layer : Roo::get_children(*layers))
    {
      if (int_vector_contains(hidden, index))
      {
        index++;
        continue;
      }

      if (!supported_layer(layer))
      {
        index++;
        continue;
      }

      auto tiles = prop(layer, "tiles");
      if (seq_value(tiles))
      {
        for (const auto& row : Roo::get_children(*tiles))
        {
          if (!seq_value(row)) continue;
          for (const auto& cell : Roo::get_children(*row))
          {
            if (keyword_named(prop(layer, "kind"), "prepared-tile-stack"))
            {
              for (const auto& tile : tile_stack(cell))
              {
                padding = max_padding(padding, draw_range_padding_for_tile(rc, tile, input));
              }
            }
            else
            {
              for (const auto& tile : layer_cell_tiles(lookup, layer, cell))
              {
                padding = max_padding(padding, draw_range_padding_for_tile(rc, tile.tile, input));
              }
            }
          }
        }
      }
      index++;
    }
    return padding;
  }

  void pad_axis_range(AxisRange* range, int before, int after, int max_count)
  {
    range->start = std::max(0, range->start - before);
    range->end = std::min(max_count, range->end + after);
  }

  void pad_render_ranges(RenderInput* input, const DrawRangePadding& padding)
  {
    pad_axis_range(&input->ranges.x, padding.left, padding.right, input->map_width);
    pad_axis_range(&input->ranges.y, padding.top, padding.bottom, input->map_height);
  }

  void fill_rect(SDL_Renderer* renderer,
                 const Pixils::Rect& rect,
                 Uint8 r,
                 Uint8 g,
                 Uint8 b,
                 Uint8 a)
  {
    if (!renderer) return;
    SDL_Rect sdl_rect = rect.to_SDL_rect();
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, r, g, b, a);
    render_fill_rect(renderer, &sdl_rect);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
  }

  void draw_missing_tile(Pixils::RenderContext& rc, const Pixils::Rect& rect)
  {
    fill_rect(rc.renderer, rect, 0xff, 0x00, 0xff, 0xff);
  }

  struct MaskGrid
  {
    int left_w = 0;
    int middle_w = 0;
    int right_w = 0;
    int top_h = 0;
    int middle_h = 0;
    int bottom_h = 0;
    int middle_x = 0;
    int right_x = 0;
    int middle_y = 0;
    int bottom_y = 0;
  };

  MaskGrid mask_grid(const Pixils::Rect& rect)
  {
    MaskGrid grid;
    grid.left_w = rect.w / 3;
    grid.right_w = rect.w / 3;
    grid.middle_w = rect.w - grid.left_w - grid.right_w;
    grid.top_h = rect.h / 3;
    grid.bottom_h = rect.h / 3;
    grid.middle_h = rect.h - grid.top_h - grid.bottom_h;
    grid.middle_x = rect.x + grid.left_w;
    grid.right_x = grid.middle_x + grid.middle_w;
    grid.middle_y = rect.y + grid.top_h;
    grid.bottom_y = grid.middle_y + grid.middle_h;
    return grid;
  }

  Pixils::Rect edge_mask_rect(const std::string& part, const Pixils::Rect& rect)
  {
    MaskGrid grid = mask_grid(rect);

    if (part == "w") return Pixils::Rect{rect.x, grid.middle_y, grid.left_w, grid.middle_h};
    if (part == "e")
    {
      return Pixils::Rect{grid.right_x, grid.middle_y, grid.right_w, grid.middle_h};
    }
    if (part == "n") return Pixils::Rect{grid.middle_x, rect.y, grid.middle_w, grid.top_h};
    if (part == "s")
    {
      return Pixils::Rect{grid.middle_x, grid.bottom_y, grid.middle_w, grid.bottom_h};
    }

    return rect;
  }

  Pixils::Rect corner_mask_rect(const std::string& part, const Pixils::Rect& rect)
  {
    MaskGrid grid = mask_grid(rect);

    if (part == "nw") return Pixils::Rect{rect.x, rect.y, grid.left_w, grid.top_h};
    if (part == "ne") return Pixils::Rect{grid.right_x, rect.y, grid.right_w, grid.top_h};
    if (part == "sw") return Pixils::Rect{rect.x, grid.bottom_y, grid.left_w, grid.bottom_h};
    if (part == "se")
    {
      return Pixils::Rect{grid.right_x, grid.bottom_y, grid.right_w, grid.bottom_h};
    }

    return rect;
  }

  Pixils::Rect center_mask_rect(const std::string& part, const Pixils::Rect& rect)
  {
    MaskGrid grid = mask_grid(rect);

    if (part == "center")
    {
      return Pixils::Rect{grid.middle_x, grid.middle_y, grid.middle_w, grid.middle_h};
    }

    return rect;
  }

  Pixils::Rect quadrant_mask_rect(const std::string& part, const Pixils::Rect& rect)
  {
    int left_w = rect.w / 2;
    int right_w = rect.w - left_w;
    int top_h = rect.h / 2;
    int bottom_h = rect.h - top_h;
    int right_x = rect.x + left_w;
    int bottom_y = rect.y + top_h;

    if (part == "nw") return Pixils::Rect{rect.x, rect.y, left_w, top_h};
    if (part == "ne") return Pixils::Rect{right_x, rect.y, right_w, top_h};
    if (part == "sw") return Pixils::Rect{rect.x, bottom_y, left_w, bottom_h};
    if (part == "se") return Pixils::Rect{right_x, bottom_y, right_w, bottom_h};

    return rect;
  }

  Pixils::Rect tile_mask_rect(const Roo::sptr_val& tile, const Pixils::Rect& rect)
  {
    auto mask = prop(tile, "mask");
    if (nil_value(mask)) return rect;

    std::string kind = value_name(prop(mask, "kind"));
    std::string part = value_name(prop(mask, "part"));

    if (kind == "edges") return edge_mask_rect(part, rect);
    if (kind == "corners") return corner_mask_rect(part, rect);
    if (kind == "center") return center_mask_rect(part, rect);
    if (kind == "quadrants") return quadrant_mask_rect(part, rect);

    return rect;
  }

  void draw_color_tile(Pixils::RenderContext& rc,
                       const Roo::sptr_val& tile,
                       const Pixils::Rect& rect)
  {
    auto color = prop(tile, "color");
    if (nil_value(color))
    {
      draw_missing_tile(rc, rect);
      return;
    }

    if (Pixils::Script::HostType::COLOR.is_type_of(*color))
    {
      const Pixils::Color& native_color = Roo::obj<Pixils::Color>(*color);
      fill_rect(rc.renderer,
                tile_mask_rect(tile, rect),
                native_color.r,
                native_color.g,
                native_color.b,
                native_color.a);
      return;
    }

    fill_rect(rc.renderer,
              tile_mask_rect(tile, rect),
              static_cast<Uint8>(int_prop(color, "r", 0)),
              static_cast<Uint8>(int_prop(color, "g", 0)),
              static_cast<Uint8>(int_prop(color, "b", 0)),
              static_cast<Uint8>(int_prop(color, "a", 0xff)));
  }

  void draw_texture_tile(Pixils::RenderContext& rc,
                         const Roo::sptr_val& tile,
                         const Pixils::Rect& rect,
                         bool image_background,
                         double zoom)
  {
    std::string bundle;
    std::string asset;
    if (!image_key(tile, &bundle, &asset))
    {
      draw_missing_tile(rc, rect);
      return;
    }

    if (!rc.asset_registry) return;
    SDL_Texture* texture = rc.asset_registry->get_image(bundle, asset);
    if (!texture) return;

    std::optional<SDL_Rect> source = source_rect(tile);
    int source_w = 0;
    int source_h = 0;
    get_texture_size(texture, &source_w, &source_h);
    if (source)
    {
      source_w = source->w;
      source_h = source->h;
    }
    if (source_w <= 0 || source_h <= 0)
    {
      draw_missing_tile(rc, rect);
      return;
    }

    if (image_background)
    {
      fill_rect(rc.renderer, rect, 0x12, 0x15, 0x18, 0xff);
    }

    SDL_Rect dest = explicit_draw_geometry(tile)
                      ? explicit_draw_dest(tile, rect, source_w, source_h, zoom)
                      : centered_dest(rect, source_w, source_h);
    const SDL_Rect* source_ptr = source ? &*source : nullptr;
    render_texture(rc.renderer, texture, source_ptr, &dest);
  }

  Roo::sptr_val rect_value(const Pixils::Rect& rect)
  {
    return Roo::map({Roo::keyword("x"), Roo::number(rect.x),
                     Roo::keyword("y"), Roo::number(rect.y),
                     Roo::keyword("w"), Roo::number(rect.w),
                     Roo::keyword("h"), Roo::number(rect.h)});
  }

  Roo::sptr_val point_value(int x, int y)
  {
    return Roo::map({Roo::keyword("x"), Roo::number(x),
                     Roo::keyword("y"), Roo::number(y)});
  }

  Roo::sptr_val image_render_options(const Roo::sptr_val& render_opts)
  {
    if (nil_value(render_opts)) return Roo::map({});
    if (render_opts->type != Roo::Value::Type::MAP)
    {
      return Roo::map({Roo::keyword("pos"), render_opts});
    }
    if (Roo::Dict::contains_key(*render_opts, "pos"))
    {
      return Roo::Dict::shallow_copy(render_opts);
    }
    auto [has_x, _x] = Roo::Dict::find_property(render_opts, Roo::keyword("x"));
    auto [has_y, _y] = Roo::Dict::find_property(render_opts, Roo::keyword("y"));
    if (has_x && has_y)
    {
      return Roo::map({Roo::keyword("pos"), render_opts});
    }
    return Roo::Dict::shallow_copy(render_opts);
  }

  void merge_image_options(Roo::sptr_val& target, const Roo::sptr_val& source)
  {
    if (!source || source->type != Roo::Value::Type::MAP) return;
    for (const auto& key : Roo::Dict::keys(*source))
    {
      Roo::Dict::set_property(target, key, Roo::Dict::get_property(source, key));
    }
  }

  void draw_texture_tile_with_options(Roo::Context& roo_context,
                                      Pixils::RenderContext& rc,
                                      const Roo::sptr_val& tile,
                                      const Pixils::Rect& rect,
                                      bool image_background,
                                      double zoom,
                                      const Roo::sptr_val& render_opts)
  {
    std::string bundle;
    std::string asset;
    if (!image_key(tile, &bundle, &asset))
    {
      draw_missing_tile(rc, rect);
      return;
    }

    if (!rc.asset_registry) return;
    SDL_Texture* texture = rc.asset_registry->get_image(bundle, asset);
    if (!texture) return;

    std::optional<SDL_Rect> source = source_rect(tile);
    int source_w = 0;
    int source_h = 0;
    get_texture_size(texture, &source_w, &source_h);
    if (source)
    {
      source_w = source->w;
      source_h = source->h;
    }
    if (source_w <= 0 || source_h <= 0)
    {
      draw_missing_tile(rc, rect);
      return;
    }

    if (image_background)
    {
      fill_rect(rc.renderer, rect, 0x12, 0x15, 0x18, 0xff);
    }

    Roo::sptr_val defaults;
    if (explicit_draw_geometry(tile))
    {
      SDL_Rect target = explicit_draw_dest(tile, rect, source_w, source_h, zoom);
      defaults = Roo::map({Roo::keyword("target"),
                           rect_value(Pixils::Rect{target.x, target.y, target.w, target.h})});
    }
    else
    {
      SDL_Rect target = centered_dest(rect, source_w, source_h);
      double scale = std::min(static_cast<double>(rect.w) / static_cast<double>(source_w),
                              static_cast<double>(rect.h) / static_cast<double>(source_h));
      defaults = Roo::map({Roo::keyword("pos"),
                           point_value(target.x, target.y),
                           Roo::keyword("scale"),
                           Roo::Value::number(scale)});
    }

    Roo::sptr_val options = image_render_options(render_opts);
    if (!image_background && !source)
    {
      Roo::Dict::remove_property(options, Roo::keyword("source"));
    }
    else if (source && (!image_background || !Roo::Dict::contains_key(*options, "source")))
    {
      Roo::Dict::set_property(
        options,
        Roo::keyword("source"),
        rect_value(Pixils::Rect{source->x, source->y, source->w, source->h}));
    }
    merge_image_options(defaults, options);
    roo_context.call("pixils.render/image!", {prop(tile, "image"), defaults});
  }

  SDL_BlendMode erase_alpha_blend_mode()
  {
    static SDL_BlendMode mode =
      SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO,
                                 SDL_BLENDFACTOR_ONE,
                                 SDL_BLENDOPERATION_ADD,
                                 SDL_BLENDFACTOR_ZERO,
                                 SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                                 SDL_BLENDOPERATION_ADD);
    return mode;
  }

  void draw_color_tile_with_blend(Pixils::RenderContext& rc,
                                  const Roo::sptr_val& tile,
                                  const Pixils::Rect& rect,
                                  SDL_BlendMode blend_mode)
  {
    SDL_BlendMode previous = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(rc.renderer, &previous);
    SDL_SetRenderDrawBlendMode(rc.renderer, blend_mode);
    draw_color_tile(rc, tile, rect);
    SDL_SetRenderDrawBlendMode(rc.renderer, previous);
  }

  void draw_texture_source_to(Pixils::RenderContext& rc,
                              const Roo::sptr_val& tile,
                              const Pixils::Rect& rect,
                              SDL_BlendMode blend_mode)
  {
    std::string bundle;
    std::string asset;
    if (!image_key(tile, &bundle, &asset) || !rc.asset_registry) return;
    SDL_Texture* texture = rc.asset_registry->get_image(bundle, asset);
    if (!texture) return;

    std::optional<SDL_Rect> source = source_rect(tile);
    const SDL_Rect dest = rect.to_SDL_rect();
    const SDL_Rect* source_ptr = source ? &*source : nullptr;

    SDL_BlendMode previous = SDL_BLENDMODE_NONE;
    SDL_GetTextureBlendMode(texture, &previous);
    SDL_SetTextureBlendMode(texture, blend_mode);
    render_texture(rc.renderer, texture, source_ptr, &dest);
    SDL_SetTextureBlendMode(texture, previous);
  }

  TileDim transition_source_tile_dim(Pixils::RenderContext& rc,
                                     const Roo::sptr_val& tile,
                                     const TileDim& fallback)
  {
    std::string type = value_name(prop(tile, "type"));
    if (type == "sprite" || type == "image")
    {
      int w = 0;
      int h = 0;
      if (tile_source_size(rc, tile, &w, &h)) return TileDim{w, h};
    }
    return fallback;
  }

  void draw_transition_mask_source_item(Pixils::RenderContext& rc,
                                        const Roo::sptr_val& item,
                                        const TileDim& size)
  {
    auto tile = prop(item, "tile-definition");
    if (nil_value(tile) || tile->type != Roo::Value::Type::MAP) return;

    auto offset = prop(item, "offset");
    int offset_x = 0;
    int offset_y = 0;
    if (!nil_value(offset) && offset->type == Roo::Value::Type::MAP)
    {
      offset_x = int_prop(offset, "x", 0);
      offset_y = int_prop(offset, "y", 0);
    }

    TileDim dim = transition_source_tile_dim(rc, tile, size);
    Pixils::Rect target{offset_x, offset_y, dim.w, dim.h};
    std::string type = value_name(prop(tile, "type"));
    if (type == "color")
    {
      draw_color_tile_with_blend(rc, tile, target, erase_alpha_blend_mode());
    }
    else if (type == "sprite" || type == "image")
    {
      draw_texture_source_to(rc, tile, target, erase_alpha_blend_mode());
    }
  }

  void draw_transition_overlay_image(Pixils::RenderContext& rc,
                                     const Roo::sptr_val& tile,
                                     const TileDim& size)
  {
    auto overlay = prop(prop(tile, "overlay"), "tile-definition");
    if (!nil_value(overlay))
    {
      draw_tile(rc, overlay, Pixils::Rect{0, 0, size.w, size.h}, 1.0);
    }

    auto mask_items = prop(prop(tile, "mask-source"), "tiles");
    if (seq_value(mask_items))
    {
      for (const auto& item : mask_items->elements())
      {
        draw_transition_mask_source_item(rc, item, size);
      }
    }
  }

  SDL_Texture* ensure_transition_overlay_texture(Pixils::RenderContext& rc,
                                                 const Roo::sptr_val& tile,
                                                 const TileDim& size)
  {
    if (!rc.renderer || !rc.asset_registry || size.w <= 0 || size.h <= 0) return nullptr;

    auto [bundle, asset] = resource_key(prop(tile, "image"));
    if (bundle.empty() || asset.empty()) return nullptr;

    if (SDL_Texture* existing = rc.asset_registry->get_image(bundle, asset))
    {
      return existing;
    }

    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture(
      Pixils::create_texture_nearest(rc.renderer,
                                     SDL_PIXELFORMAT_RGBA8888,
                                     SDL_TEXTUREACCESS_TARGET,
                                     size.w,
                                     size.h),
      SDL_DestroyTexture);
    if (!texture) return nullptr;

    SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND);

    SDL_Texture* previous_target = rc.current_render_target;
    auto previous_clip = rc.current_clip_rect;
    rc.set_render_target(texture.get());
    rc.set_clip_rect(std::nullopt);
    SDL_SetRenderDrawColor(rc.renderer, 0, 0, 0, 0);
    SDL_RenderClear(rc.renderer);
    SDL_SetRenderDrawColor(rc.renderer, 0xff, 0xff, 0xff, 0xff);

    draw_transition_overlay_image(rc, tile, size);

    rc.set_render_target(previous_target);
    rc.set_clip_rect(previous_clip);

    try
    {
      rc.asset_registry->create_dynamic_bundle(bundle);
      SDL_Texture* committed = texture.get();
      rc.asset_registry->add_generated_image(bundle,
                                             asset,
                                             committed,
                                             nullptr,
                                             Pixils::Dimension{size.w, size.h});
      texture.release();
      return committed;
    }
    catch (...)
    {
      return nullptr;
    }
  }

  TileDim transition_canvas_size(const Roo::sptr_val& tile)
  {
    auto size = prop(prop(tile, "mask-source"), "size");
    if (nil_value(size)) size = prop(tile, "size");
    return tile_dim_value(size, 0);
  }

  void draw_transition_mask_tile(Pixils::RenderContext& rc,
                                 const Roo::sptr_val& tile,
                                 const Pixils::Rect& rect,
                                 double zoom)
  {
    auto base = prop(prop(tile, "base"), "tile-definition");
    auto overlay = prop(prop(tile, "overlay"), "tile-definition");
    if (!nil_value(base))
    {
      draw_tile(rc, base, rect, zoom);
    }

    SDL_Texture* image = ensure_transition_overlay_texture(rc,
                                                           tile,
                                                           transition_canvas_size(tile));
    if (image)
    {
      SDL_Rect dest = rect.to_SDL_rect();
      render_texture(rc.renderer, image, nullptr, &dest);
    }
    else if (!nil_value(overlay))
    {
      draw_tile(rc, overlay, rect, zoom);
    }
  }

  void draw_transition_overlay_tile(Pixils::RenderContext& rc,
                                    const Roo::sptr_val& tile,
                                    const Pixils::Rect& rect,
                                    double zoom)
  {
    auto base = prop(prop(tile, "base"), "tile-definition");
    auto overlay = prop(prop(tile, "overlay"), "tile-definition");
    if (!nil_value(base))
    {
      draw_tile(rc, base, rect, zoom);
    }
    if (!nil_value(overlay))
    {
      draw_tile(rc, overlay, rect, zoom);
    }
  }

  void draw_transition_mask_tile(Roo::Context& roo_context,
                                 Pixils::RenderContext& rc,
                                 const Roo::sptr_val& tile,
                                 const Pixils::Rect& rect,
                                 double zoom,
                                 const Roo::sptr_val& render_opts)
  {
    auto base = prop(prop(tile, "base"), "tile-definition");
    auto overlay = prop(prop(tile, "overlay"), "tile-definition");
    if (!nil_value(base))
    {
      draw_tile(rc, base, rect, zoom);
    }

    SDL_Texture* image = ensure_transition_overlay_texture(rc,
                                                           tile,
                                                           transition_canvas_size(tile));
    if (image)
    {
      draw_texture_tile_with_options(roo_context, rc, tile, rect, false, zoom, render_opts);
    }
    else if (!nil_value(overlay))
    {
      Roo::sptr_val overlay_opts = Roo::map({Roo::keyword("opacity"), Roo::number(0.5)});
      merge_image_options(overlay_opts, image_render_options(render_opts));
      draw_tile(roo_context, rc, overlay, rect, zoom, overlay_opts);
    }
  }

  void draw_transition_overlay_tile(Roo::Context& roo_context,
                                    Pixils::RenderContext& rc,
                                    const Roo::sptr_val& tile,
                                    const Pixils::Rect& rect,
                                    double zoom,
                                    const Roo::sptr_val& render_opts)
  {
    auto base = prop(prop(tile, "base"), "tile-definition");
    auto overlay = prop(prop(tile, "overlay"), "tile-definition");
    if (!nil_value(base))
    {
      draw_tile(rc, base, rect, zoom);
    }
    if (!nil_value(overlay))
    {
      draw_tile(roo_context, rc, overlay, rect, zoom, render_opts);
    }
  }

  void draw_tile(Pixils::RenderContext& rc,
                 const Roo::sptr_val& tile,
                 const Pixils::Rect& rect,
                 double zoom)
  {
    if (nil_value(tile) || tile->type != Roo::Value::Type::MAP)
    {
      draw_missing_tile(rc, rect);
      return;
    }

    std::string type = value_name(prop(tile, "type"));
    if (type == "color")
    {
      draw_color_tile(rc, tile, rect);
    }
    else if (type == "image")
    {
      draw_texture_tile(rc, tile, rect, true, zoom);
    }
    else if (type == "sprite")
    {
      draw_texture_tile(rc, tile, rect, false, zoom);
    }
    else if (type == "transition-mask")
    {
      draw_transition_mask_tile(rc, tile, rect, zoom);
    }
    else if (type == "transition-overlay")
    {
      draw_transition_overlay_tile(rc, tile, rect, zoom);
    }
    else
    {
      draw_missing_tile(rc, rect);
    }
  }

  Roo::sptr_val substitution_render_options(Roo::Context& roo_context,
                                            const ResolvedTileRef& resolved,
                                            const RenderInput& input,
                                            const Pixils::Rect& rect,
                                            int x,
                                            int y)
  {
    if (!resolved.substitution || resolved.substitution->type != Roo::Value::Type::MAP)
    {
      return Roo::Constant::NIL;
    }

    auto render_opts = prop(resolved.substitution, "render-opts");
    if (render_opts->type != Roo::Value::Type::FUNCTION) return render_opts;

    Roo::sptr_val render_context = Roo::map(
      {Roo::keyword("rect"), rect_value(rect),
       Roo::keyword("x"), Roo::number(x),
       Roo::keyword("y"), Roo::number(y),
       Roo::keyword("tile-ref"), resolved.tile_ref,
       Roo::keyword("stack-ref"), resolved.stack_ref,
       Roo::keyword("tile"), resolved.tile,
       Roo::keyword("layer"), resolved.layer,
       Roo::keyword("offset"), point_value(input.offset.x, input.offset.y),
       Roo::keyword("zoom"), Roo::Value::number(input.zoom)});
    Roo::sptr_val_v args{render_context};
    return Roo::invoke_indirect_callable(roo_context,
                                         render_opts,
                                         args,
                                         Roo::InvocationOperation::APPLYING);
  }

  void draw_tile(Roo::Context& roo_context,
                 Pixils::RenderContext& rc,
                 const Roo::sptr_val& tile,
                 const Pixils::Rect& rect,
                 double zoom,
                 const Roo::sptr_val& render_opts)
  {
    if (nil_value(render_opts))
    {
      draw_tile(rc, tile, rect, zoom);
      return;
    }

    std::string type = value_name(prop(tile, "type"));
    if (type == "image")
    {
      draw_texture_tile_with_options(roo_context, rc, tile, rect, true, zoom, render_opts);
    }
    else if (type == "sprite")
    {
      draw_texture_tile_with_options(roo_context, rc, tile, rect, false, zoom, render_opts);
    }
    else if (type == "transition-mask")
    {
      draw_transition_mask_tile(roo_context, rc, tile, rect, zoom, render_opts);
    }
    else if (type == "transition-overlay")
    {
      draw_transition_overlay_tile(roo_context, rc, tile, rect, zoom, render_opts);
    }
    else
    {
      draw_tile(rc, tile, rect, zoom);
    }
  }

  void render_layer(Roo::Context& roo_context,
                    Pixils::RenderContext& rc,
                    const RenderInput& input,
                    TileLookup& lookup,
                    const Roo::sptr_val& layer)
  {
    if (!supported_layer(layer)) return;

    auto tiles = prop(layer, "tiles");
    for (int y = input.ranges.y.start; y < input.ranges.y.end; y++)
    {
      for (int x = input.ranges.x.start; x < input.ranges.x.end; x++)
      {
        Roo::sptr_val cell = layer_cell(tiles, x, y);
        if (nil_value(cell)) continue;

        Pixils::Rect rect = tile_rect(input, x, y);
        if (keyword_named(prop(layer, "kind"), "prepared-tile-stack"))
        {
          for (const auto& tile : tile_stack(cell))
          {
            draw_tile(rc, tile, rect, input.zoom);
          }
        }
        else
        {
          for (const auto& resolved : layer_cell_tiles(lookup, layer, cell))
          {
            draw_tile(roo_context,
                      rc,
                      resolved.tile,
                      rect,
                      input.zoom,
                      substitution_render_options(roo_context, resolved, input, rect, x, y));
          }
        }
      }
    }
  }

  constexpr const char* FRACTIONAL_RENDER_CACHE_BUNDLE =
    "pixils-tilemap-fractional-render-cache";
  constexpr const char* FRACTIONAL_RENDER_CACHE_ASSET = "viewport";
  constexpr int FRACTIONAL_RENDER_CACHE_BUCKET_SIZE = 64;

  struct FractionalRenderCacheTexture
  {
    SDL_Texture* texture = nullptr;
    int w = 0;
    int h = 0;

    explicit operator bool() const { return texture != nullptr; }
  };

  struct FractionalRenderPlan
  {
    RenderInput source_input;
    TileDim source_tile_size;
    double scale_x = 1.0;
    double scale_y = 1.0;
    int source_start_x = 0;
    int source_start_y = 0;
    int source_w = 0;
    int source_h = 0;
  };

  int fractional_render_cache_capacity(int value)
  {
    if (value <= 0) return 0;
    int bucket = FRACTIONAL_RENDER_CACHE_BUCKET_SIZE;
    return ((value + bucket - 1) / bucket) * bucket;
  }

  int fractional_render_cache_grown_capacity(int required, int existing)
  {
    if (required <= existing) return existing;
    int rounded = fractional_render_cache_capacity(required);
    return existing > 0 ? std::max(rounded, existing * 2) : rounded;
  }

  std::optional<FractionalRenderPlan> fractional_render_plan(const RenderInput& input,
                                                             double source_zoom)
  {
    FractionalRenderPlan plan;
    plan.source_input = input;
    plan.source_input.zoom = source_zoom;
    plan.source_tile_size = scaled_tile_size(plan.source_input);
    plan.scale_x = scaled_tile_width(input) / static_cast<double>(plan.source_tile_size.w);
    plan.scale_y = scaled_tile_height(input) / static_cast<double>(plan.source_tile_size.h);
    if (plan.scale_x <= 0.0 || plan.scale_y <= 0.0) return std::nullopt;

    double source_x = static_cast<double>(input.offset.x) / plan.scale_x;
    double source_y = static_cast<double>(input.offset.y) / plan.scale_y;
    plan.source_start_x = static_cast<int>(std::floor(source_x));
    plan.source_start_y = static_cast<int>(std::floor(source_y));
    double frac_x = source_x - static_cast<double>(plan.source_start_x);
    double frac_y = source_y - static_cast<double>(plan.source_start_y);
    plan.source_w = std::max(
      1,
      static_cast<int>(
        std::ceil(static_cast<double>(input.target_rect.w) / plan.scale_x + frac_x)));
    plan.source_h = std::max(
      1,
      static_cast<int>(
        std::ceil(static_cast<double>(input.target_rect.h) / plan.scale_y + frac_y)));
    plan.source_input.offset.x = plan.source_start_x;
    plan.source_input.offset.y = plan.source_start_y;
    plan.source_input.render_offset = plan.source_input.offset;
    plan.source_input.has_target_rect = true;
    plan.source_input.target_rect = Pixils::Rect{0, 0, plan.source_w, plan.source_h};
    plan.source_input.ranges = render_ranges(plan.source_input);
    return plan;
  }

  bool fractional_render_plan_fits(const FractionalRenderPlan& plan,
                                   const FractionalRenderCacheTexture& cache)
  {
    return plan.source_w <= cache.w && plan.source_h <= cache.h;
  }

  FractionalRenderPlan best_fractional_render_plan_for_cache(
    const RenderInput& input,
    const FractionalRenderPlan& minimum_plan,
    const FractionalRenderCacheTexture& cache)
  {
    double minimum_zoom = minimum_plan.source_input.zoom;
    if (minimum_zoom >= 1.0) return minimum_plan;

    TileDim maximum_tile_size = input.tile_size;
    for (int candidate_w = maximum_tile_size.w;
         candidate_w > minimum_plan.source_tile_size.w;
         candidate_w--)
    {
      double candidate_zoom =
        static_cast<double>(candidate_w) / static_cast<double>(input.tile_size.w);
      if (auto candidate = fractional_render_plan(input, candidate_zoom);
          candidate && fractional_render_plan_fits(*candidate, cache))
      {
        return *candidate;
      }
    }
    return minimum_plan;
  }

  FractionalRenderCacheTexture fractional_render_cache_texture(Pixils::RenderContext& rc,
                                                               int required_w,
                                                               int required_h)
  {
    if (!rc.renderer || !rc.asset_registry || required_w <= 0 || required_h <= 0)
    {
      return {};
    }

    try
    {
      rc.asset_registry->create_dynamic_bundle(FRACTIONAL_RENDER_CACHE_BUNDLE);
      auto generated_sizes =
        rc.asset_registry->generated_image_sizes(FRACTIONAL_RENDER_CACHE_BUNDLE);
      auto generated_size = generated_sizes.find(FRACTIONAL_RENDER_CACHE_ASSET);
      SDL_Texture* existing = rc.asset_registry->get_image(FRACTIONAL_RENDER_CACHE_BUNDLE,
                                                           FRACTIONAL_RENDER_CACHE_ASSET);
      if (existing && generated_size != generated_sizes.end() &&
          generated_size->second.w >= required_w && generated_size->second.h >= required_h)
      {
        return FractionalRenderCacheTexture{existing,
                                            generated_size->second.w,
                                            generated_size->second.h};
      }

      if (existing || generated_size != generated_sizes.end())
      {
        rc.asset_registry->remove_image(FRACTIONAL_RENDER_CACHE_BUNDLE,
                                        FRACTIONAL_RENDER_CACHE_ASSET);
      }

      int existing_w =
        generated_size != generated_sizes.end() ? generated_size->second.w : 0;
      int existing_h =
        generated_size != generated_sizes.end() ? generated_size->second.h : 0;
      int capacity_w = fractional_render_cache_grown_capacity(required_w, existing_w);
      int capacity_h = fractional_render_cache_grown_capacity(required_h, existing_h);
      std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture(
        Pixils::create_texture_nearest(rc.renderer,
                                       SDL_PIXELFORMAT_RGBA8888,
                                       SDL_TEXTUREACCESS_TARGET,
                                       capacity_w,
                                       capacity_h),
        SDL_DestroyTexture);
      if (!texture) return {};

      SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND);
#if SDL_VERSION_ATLEAST(3, 0, 0)
      SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_LINEAR);
#endif
      SDL_Texture* committed = texture.get();
      rc.asset_registry->add_generated_image(FRACTIONAL_RENDER_CACHE_BUNDLE,
                                             FRACTIONAL_RENDER_CACHE_ASSET,
                                             committed,
                                             nullptr,
                                             Pixils::Dimension{capacity_w, capacity_h});
      texture.release();
      return FractionalRenderCacheTexture{committed, capacity_w, capacity_h};
    }
    catch (...)
    {
      return {};
    }
  }

  bool render_fractional_scaled_layers(Roo::Context& roo_context,
                                      Pixils::RenderContext& rc,
                                      const Roo::sptr_val& layers,
                                       const Roo::sptr_val& hidden,
                                       TileLookup& lookup,
                                       const RenderInput& input)
  {
    if (!input.has_target_rect || input.zoom <= 0.0) return false;

    auto minimum_plan = fractional_render_plan(input, integer_scaled_tile_zoom(input));
    if (!minimum_plan) return false;

    FractionalRenderCacheTexture cache =
      fractional_render_cache_texture(rc, minimum_plan->source_w, minimum_plan->source_h);
    if (!cache) return false;
    FractionalRenderPlan plan =
      best_fractional_render_plan_for_cache(input, *minimum_plan, cache);

    SDL_Texture* previous_target = rc.current_render_target;
    auto previous_clip = rc.current_clip_rect;
    SDL_Rect previous_viewport{0, 0, 0, 0};
    SDL_GetRenderViewport(rc.renderer, &previous_viewport);

    pad_render_ranges(&plan.source_input,
                      draw_range_padding_for_layers(rc, layers, hidden, lookup, plan.source_input));

    try
    {
      rc.set_render_target(cache.texture);
      SDL_SetRenderViewport(rc.renderer, nullptr);
      rc.set_clip_rect(std::nullopt);
      SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
      SDL_SetRenderDrawColor(rc.renderer, 0, 0, 0, 0);
      SDL_RenderClear(rc.renderer);

      int index = 0;
      for (const auto& layer : Roo::get_children(*layers))
      {
        if (!int_vector_contains(hidden, index) && supported_layer(layer))
        {
          render_layer(roo_context, rc, plan.source_input, lookup, layer);
        }
        index++;
      }
    }
    catch (...)
    {
      rc.set_render_target(previous_target);
      SDL_SetRenderViewport(rc.renderer, &previous_viewport);
      rc.set_clip_rect(previous_clip);
      throw;
    }

    rc.set_render_target(previous_target);
    SDL_SetRenderViewport(rc.renderer, &previous_viewport);
    rc.set_clip_rect(previous_clip);

    Pixils::Rect effective_clip = intersect_clip_rect(previous_clip, input.target_rect);
    if (effective_clip.w <= 0 || effective_clip.h <= 0) return true;

    rc.set_clip_rect(effective_clip);
    FloatRect dest{(static_cast<double>(plan.source_start_x) * plan.scale_x) -
                     static_cast<double>(input.render_offset.x),
                   (static_cast<double>(plan.source_start_y) * plan.scale_y) -
                     static_cast<double>(input.render_offset.y),
                   static_cast<double>(plan.source_w) * plan.scale_x,
                   static_cast<double>(plan.source_h) * plan.scale_y};
    SDL_Rect source_rect{0, 0, plan.source_w, plan.source_h};
    SDL_FRect dest_rect = dest.to_SDL_frect();
    render_texture(rc.renderer, cache.texture, &source_rect, &dest_rect);
    rc.set_clip_rect(previous_clip);
    return true;
  }

  std::optional<Pixils::Color> grid_color(Roo::Context& roo_context,
                                          const Roo::sptr_val& opts)
  {
    auto value = prop(opts, "show-grid?");
    if (nil_value(value) || (value->type == Roo::Value::Type::BOOL &&
                             !Roo::is_truthy(*value)))
    {
      return std::nullopt;
    }
    if (value->type == Roo::Value::Type::BOOL) return DEFAULT_GRID_COLOR;

    if (!Pixils::Script::HostType::COLOR.is_type_of(*value))
    {
      auto coercion = Pixils::Script::HostType::COLOR.coerce(roo_context, value);
      if (!coercion.success)
      {
        throw Roo::TypeError(":show-grid? must be true, false, or a color");
      }
      value = coercion.result;
    }
    return Roo::obj<Pixils::Color>(*value);
  }

  int grid_line_position(int index, int max_count, int tile_size, int offset)
  {
    int position = (index * tile_size) - offset;
    return index == max_count ? position - 1 : position;
  }

  void draw_grid_overlay(Roo::Context& roo_context,
                         Pixils::RenderContext& rc,
                         const Roo::sptr_val& opts,
                         const RenderInput& input)
  {
    auto color = grid_color(roo_context, opts);
    if (!color || !rc.renderer) return;

    int x_count = input.ranges.x.end - input.ranges.x.start;
    int y_count = input.ranges.y.end - input.ranges.y.start;
    if (x_count <= 0 || y_count <= 0) return;

    TileDim tile_size = scaled_tile_size(input);
    SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(rc.renderer, color->r, color->g, color->b, color->a);

    int y_start = grid_line_position(input.ranges.y.start,
                                     input.map_height,
                                     tile_size.h,
                                     input.render_offset.y);
    int y_end = grid_line_position(input.ranges.y.end,
                                   input.map_height,
                                   tile_size.h,
                                   input.render_offset.y);
    for (int index = input.ranges.x.start; index <= input.ranges.x.end; index++)
    {
      int x = grid_line_position(index,
                                 input.map_width,
                                 tile_size.w,
                                 input.render_offset.x);
      SDL_RenderLine(rc.renderer, x, y_start, x, y_end);
    }

    int x_start = grid_line_position(input.ranges.x.start,
                                     input.map_width,
                                     tile_size.w,
                                     input.render_offset.x);
    int x_end = grid_line_position(input.ranges.x.end,
                                   input.map_width,
                                   tile_size.w,
                                   input.render_offset.x);
    for (int index = input.ranges.y.start; index <= input.ranges.y.end; index++)
    {
      int y = grid_line_position(index,
                                 input.map_height,
                                 tile_size.h,
                                 input.render_offset.y);
      SDL_RenderLine(rc.renderer, x_start, y, x_end, y);
    }
    SDL_SetRenderDrawBlendMode(rc.renderer, SDL_BLENDMODE_NONE);
  }

  void draw_grid_overlay_with_target_clip(Roo::Context& roo_context,
                                          Pixils::RenderContext& rc,
                                          const Roo::sptr_val& opts,
                                          const RenderInput& input)
  {
    if (!input.has_target_rect)
    {
      draw_grid_overlay(roo_context, rc, opts, input);
      return;
    }

    auto previous_clip = rc.current_clip_rect;
    Pixils::Rect effective_clip = intersect_clip_rect(previous_clip, input.target_rect);
    if (effective_clip.w <= 0 || effective_clip.h <= 0) return;
    rc.set_clip_rect(effective_clip);
    try
    {
      draw_grid_overlay(roo_context, rc, opts, input);
    }
    catch (...)
    {
      rc.set_clip_rect(previous_clip);
      throw;
    }
    rc.set_clip_rect(previous_clip);
  }

  bool render_layers_impl(Roo::Context& roo_context,
                          Pixils::RenderContext& rc,
                          const Roo::sptr_val& tilemap,
                          const Roo::sptr_val& opts)
  {
    RenderInput input = render_input(tilemap, opts);
    TileLookup lookup = tile_lookup(tilemap, opts);
    auto layers = layers_value(tilemap, opts);
    auto hidden = prop(opts, "hidden-layers");
    if (nil_value(layers))
    {
      draw_grid_overlay_with_target_clip(roo_context, rc, opts, input);
      return true;
    }
    if (!seq_value(layers))
    {
      draw_grid_overlay_with_target_clip(roo_context, rc, opts, input);
      return true;
    }
    pad_render_ranges(&input, draw_range_padding_for_layers(rc, layers, hidden, lookup, input));

    if (input.has_target_rect && has_fractional_scaled_tile_size(input) &&
        render_fractional_scaled_layers(roo_context, rc, layers, hidden, lookup, input))
    {
      draw_grid_overlay_with_target_clip(roo_context, rc, opts, input);
      return true;
    }

    std::optional<Pixils::Rect> previous_clip = rc.current_clip_rect;
    bool clipped = false;
    if (input.has_target_rect)
    {
      Pixils::Rect effective_clip = intersect_clip_rect(previous_clip, input.target_rect);
      if (effective_clip.w <= 0 || effective_clip.h <= 0) return true;
      rc.set_clip_rect(effective_clip);
      clipped = true;
    }

    try
    {
      int index = 0;
      for (const auto& layer : Roo::get_children(*layers))
      {
        if (!int_vector_contains(hidden, index) && supported_layer(layer))
        {
          render_layer(roo_context, rc, input, lookup, layer);
        }
        index++;
      }
      draw_grid_overlay(roo_context, rc, opts, input);
    }
    catch (...)
    {
      if (clipped) rc.set_clip_rect(previous_clip);
      throw;
    }

    if (clipped) rc.set_clip_rect(previous_clip);
    return true;
  }

  } // namespace

  Roo::sptr_val render_tile(Roo::Context& roo_context,
                            Pixils::RenderContext& context,
                            const Roo::sptr_val& tile,
                            const Roo::sptr_val& opts)
  {
    double zoom = number_prop(opts, "zoom", 1.0);
    if (!std::isfinite(zoom) || zoom <= 0.0)
    {
      throw Roo::TypeError(":zoom must be a positive finite number");
    }
    if (nil_value(tile)) return Roo::Constant::NIL;

    Pixils::Rect rect{};
    auto position = prop(opts, "pos");
    if (!nil_value(position))
    {
      int width = 0;
      int height = 0;
      if (!intrinsic_tile_size(context, tile, &width, &height))
      {
        throw Roo::TypeError("tile! requires :rect when the tile has no intrinsic size");
      }
      const Pixils::Point& point = Roo::obj<Pixils::Point>(*position);
      rect = Pixils::Rect{point.round_x(),
                          point.round_y(),
                          std::max(1, static_cast<int>(std::round(width * zoom))),
                          std::max(1, static_cast<int>(std::round(height * zoom)))};
    }
    else
    {
      rect = Roo::obj<Pixils::Rect>(*prop(opts, "rect"));
      if (rect.w <= 0 || rect.h <= 0)
        throw Roo::TypeError(":rect must have positive dimensions");
    }

    auto draw_opts = Roo::Dict::shallow_copy(opts);
    Roo::Dict::remove_property(draw_opts, Roo::keyword("pos"));
    Roo::Dict::remove_property(draw_opts, Roo::keyword("rect"));
    Roo::Dict::remove_property(draw_opts, Roo::keyword("zoom"));
    draw_tile(roo_context, context, tile, rect, zoom, draw_opts);
    return Roo::Constant::NIL;
  }

  Roo::sptr_val resolve_tile(const Roo::sptr_val& tileset,
                             const Roo::sptr_val& tile_ref)
  {
    auto tilemap = Roo::map({Roo::keyword("tilesets"), Roo::vector({tileset})});
    TileLookup lookup = tile_lookup(tilemap, Roo::Constant::NIL);
    return tile_definition(lookup, prop(tileset, "id"), tile_ref);
  }

  bool render_layers(Roo::Context& roo_context,
                     Pixils::RenderContext& context,
                     const Roo::sptr_val& tilemap,
                     const Roo::sptr_val& opts)
  {
    return render_layers_impl(roo_context, context, tilemap, opts);
  }
} // namespace Pixils::Tilemap
