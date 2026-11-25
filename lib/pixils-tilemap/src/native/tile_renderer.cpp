#include "tile_renderer.h"

#include <pixils/asset/registry.h>
#include <pixils/binding/color_namespace.h>
#include <pixils/sdl_render.h>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_render.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <roo/context.h>
#include <roo/exec.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/runtime/value.h>
#include <string>
#include <utility>
#include <vector>

namespace Pixils::Tilemap
{
  namespace
  {
    using Pixils::get_texture_size;
    using Pixils::render_fill_rect;
    using Pixils::render_texture;

    std::string tile_type(const Roo::sptr_val& tile)
    {
      if (!tile) return "";
      auto type = Roo::Dict::get_property(*tile, "type");
      if (type->type == Roo::Value::Type::NIL) return "";
      std::string name = type->str();
      if (!name.empty() && name.front() == ':') name = name.substr(1);
      return name;
    }

    Pixils::Rect rect_from_map(const Roo::sptr_val& map)
    {
      auto x = Roo::Dict::get_property(*map, "x");
      auto y = Roo::Dict::get_property(*map, "y");
      auto w = Roo::Dict::get_property(*map, "w");
      auto h = Roo::Dict::get_property(*map, "h");
      for (const auto& [key, field] :
           {std::pair{"x", x}, std::pair{"y", y}, std::pair{"w", w}, std::pair{"h", h}})
      {
        if (field->type != Roo::Value::Type::NIL && field->type != Roo::Value::Type::NUMBER)
        {
          throw Roo::TypeError(std::string(":") + key + " must be a number");
        }
      }
      return Pixils::Rect{x->type == Roo::Value::Type::NIL ? 0 : x->num().get_int(),
                          y->type == Roo::Value::Type::NIL ? 0 : y->num().get_int(),
                          w->type == Roo::Value::Type::NIL ? 0 : w->num().get_int(),
                          h->type == Roo::Value::Type::NIL ? 0 : h->num().get_int()};
    }

    TileDim tile_dim_value(const Roo::sptr_val& value, int fallback)
    {
      if (!value || value->type == Roo::Value::Type::NIL) return TileDim{fallback, fallback};
      if (value->type == Roo::Value::Type::NUMBER)
      {
        int size = std::max(1, value->num().get_int());
        return TileDim{size, size};
      }
      if (value->type == Roo::Value::Type::MAP)
      {
        auto width = Roo::Dict::get_property(*value, "w");
        auto height = Roo::Dict::get_property(*value, "h");
        if (width->type != Roo::Value::Type::NIL && width->type != Roo::Value::Type::NUMBER)
          throw Roo::TypeError(":w must be a number");
        if (height->type != Roo::Value::Type::NIL &&
            height->type != Roo::Value::Type::NUMBER)
          throw Roo::TypeError(":h must be a number");
        return TileDim{
          std::max(1,
                   width->type == Roo::Value::Type::NIL ? fallback : width->num().get_int()),
          std::max(
            1,
            height->type == Roo::Value::Type::NIL ? fallback : height->num().get_int())};
      }
      throw Roo::TypeError(":tile-size must be a number or dimension map");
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
      auto offset = Roo::Dict::get_property(*tile, "draw-offset");
      auto size = Roo::Dict::get_property(*tile, "draw-size");
      return offset->type != Roo::Value::Type::NIL || size->type != Roo::Value::Type::NIL;
    }

    TileDim tile_draw_size(const Roo::sptr_val& tile, int source_w, int source_h)
    {
      auto size = Roo::Dict::get_property(*tile, "draw-size");
      if ((size && size->type != Roo::Value::Type::NIL) &&
          size->type == Roo::Value::Type::MAP)
      {
        auto width = Roo::Dict::get_property(*size, "w");
        auto height = Roo::Dict::get_property(*size, "h");
        if (width->type != Roo::Value::Type::NIL && width->type != Roo::Value::Type::NUMBER)
          throw Roo::TypeError(":w must be a number");
        if (height->type != Roo::Value::Type::NIL &&
            height->type != Roo::Value::Type::NUMBER)
          throw Roo::TypeError(":h must be a number");
        return TileDim{
          std::max(1,
                   width->type == Roo::Value::Type::NIL ? source_w : width->num().get_int()),
          std::max(
            1,
            height->type == Roo::Value::Type::NIL ? source_h : height->num().get_int())};
      }
      return TileDim{std::max(1, source_w), std::max(1, source_h)};
    }

    SDL_Rect explicit_draw_dest(const Roo::sptr_val& tile,
                                const Pixils::Rect& rect,
                                int source_w,
                                int source_h,
                                double zoom)
    {
      auto offset = Roo::Dict::get_property(*tile, "draw-offset");
      int offset_x = 0;
      int offset_y = 0;
      if ((offset && offset->type != Roo::Value::Type::NIL) &&
          offset->type == Roo::Value::Type::MAP)
      {
        auto x = Roo::Dict::get_property(*offset, "x");
        auto y = Roo::Dict::get_property(*offset, "y");
        if (x->type == Roo::Value::Type::NUMBER)
          offset_x = x->num().get_int();
        else if (x->type != Roo::Value::Type::NIL)
          throw Roo::TypeError(":x must be a number");
        if (y->type == Roo::Value::Type::NUMBER)
          offset_y = y->num().get_int();
        else if (y->type != Roo::Value::Type::NIL)
          throw Roo::TypeError(":y must be a number");
      }

      TileDim size = tile_draw_size(tile, source_w, source_h);
      return SDL_Rect{rect.x + static_cast<int>(std::round(offset_x * zoom)),
                      rect.y + static_cast<int>(std::round(offset_y * zoom)),
                      static_cast<int>(std::round(size.w * zoom)),
                      static_cast<int>(std::round(size.h * zoom))};
    }

    bool image_key(const Roo::sptr_val& tile, std::string* bundle, std::string* asset)
    {
      auto image = Roo::Dict::get_property(*tile, "image");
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
      auto source = Roo::Dict::get_property(*tile, "source");
      if (!source || source->type == Roo::Value::Type::NIL) return std::nullopt;
      if (source->type != Roo::Value::Type::MAP) return std::nullopt;
      Pixils::Rect rect = rect_from_map(source);
      if (rect.w <= 0 || rect.h <= 0) return std::nullopt;
      return rect.to_SDL_rect();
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

      auto draw_size = Roo::Dict::get_property(*tile, "draw-size");
      if ((draw_size && draw_size->type != Roo::Value::Type::NIL) &&
          draw_size->type == Roo::Value::Type::MAP)
      {
        auto width = Roo::Dict::get_property(*draw_size, "w");
        auto height = Roo::Dict::get_property(*draw_size, "h");
        if (width->type != Roo::Value::Type::NIL && width->type != Roo::Value::Type::NUMBER)
          throw Roo::TypeError(":w must be a number");
        if (height->type != Roo::Value::Type::NIL &&
            height->type != Roo::Value::Type::NUMBER)
          throw Roo::TypeError(":h must be a number");
        *source_w = width->type == Roo::Value::Type::NIL ? 0 : width->num().get_int();
        *source_h = height->type == Roo::Value::Type::NIL ? 0 : height->num().get_int();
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
      std::string type = tile_type(tile);
      if (type == "image" || type == "sprite")
      {
        return tile_source_size(rc, tile, width, height);
      }
      if (type != "transition-mask" && type != "transition-overlay") return false;

      auto size = Roo::Dict::get_property(*tile, "size");
      if (!size || size->type == Roo::Value::Type::NIL)
      {
        auto mask_source = Roo::Dict::get_property(*tile, "mask-source");
        size = Roo::Dict::get_property(*mask_source, "size");
      }
      if ((!size || size->type == Roo::Value::Type::NIL) ||
          size->type != Roo::Value::Type::MAP)
        return false;
      auto width_field = Roo::Dict::get_property(*size, "w");
      auto height_field = Roo::Dict::get_property(*size, "h");
      if (width_field->type != Roo::Value::Type::NIL &&
          width_field->type != Roo::Value::Type::NUMBER)
        throw Roo::TypeError(":w must be a number");
      if (height_field->type != Roo::Value::Type::NIL &&
          height_field->type != Roo::Value::Type::NUMBER)
        throw Roo::TypeError(":h must be a number");
      *width = width_field->type == Roo::Value::Type::NIL ? 0 : width_field->num().get_int();
      *height =
        height_field->type == Roo::Value::Type::NIL ? 0 : height_field->num().get_int();
      return *width > 0 && *height > 0;
    }

  } // namespace

  DrawRangePadding draw_range_padding_for_tile(Pixils::RenderContext& rc,
                                               const Roo::sptr_val& tile,
                                               const Viewport& input)
  {
    if (!tile || tile->type != Roo::Value::Type::MAP || !explicit_draw_geometry(tile))
    {
      return {};
    }

    std::string type = tile_type(tile);
    if (type != "sprite" && type != "image") return {};

    int source_w = 0;
    int source_h = 0;
    if (!tile_source_size(rc, tile, &source_w, &source_h)) return {};

    TileDim size = tile_draw_size(tile, source_w, source_h);
    auto offset = Roo::Dict::get_property(*tile, "draw-offset");
    int offset_x = 0;
    int offset_y = 0;
    if ((offset && offset->type != Roo::Value::Type::NIL) &&
        offset->type == Roo::Value::Type::MAP)
    {
      auto x = Roo::Dict::get_property(*offset, "x");
      auto y = Roo::Dict::get_property(*offset, "y");
      if (x->type == Roo::Value::Type::NUMBER)
        offset_x = x->num().get_int();
      else if (x->type != Roo::Value::Type::NIL)
        throw Roo::TypeError(":x must be a number");
      if (y->type == Roo::Value::Type::NUMBER)
        offset_y = y->num().get_int();
      else if (y->type != Roo::Value::Type::NIL)
        throw Roo::TypeError(":y must be a number");
    }

    return DrawRangePadding{
      ceil_positive_div(std::max(0, -offset_x), input.tile_size.w),
      ceil_positive_div(std::max(0, (offset_x + size.w) - input.tile_size.w),
                        input.tile_size.w),
      ceil_positive_div(std::max(0, -offset_y), input.tile_size.h),
      ceil_positive_div(std::max(0, (offset_y + size.h) - input.tile_size.h),
                        input.tile_size.h)};
  }

  namespace
  {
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

      if (part == "w")
        return Pixils::Rect{rect.x, grid.middle_y, grid.left_w, grid.middle_h};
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
      if (part == "sw")
        return Pixils::Rect{rect.x, grid.bottom_y, grid.left_w, grid.bottom_h};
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
      auto mask = Roo::Dict::get_property(*tile, "mask");
      if (!mask || mask->type == Roo::Value::Type::NIL) return rect;

      auto kind_value = Roo::Dict::get_property(*mask, "kind");
      auto part_value = Roo::Dict::get_property(*mask, "part");
      std::string kind = kind_value->type == Roo::Value::Type::NIL ? "" : kind_value->str();
      std::string part = part_value->type == Roo::Value::Type::NIL ? "" : part_value->str();
      if (!kind.empty() && kind.front() == ':') kind.erase(0, 1);
      if (!part.empty() && part.front() == ':') part.erase(0, 1);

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
      auto color = Roo::Dict::get_property(*tile, "color");
      if (!color || color->type == Roo::Value::Type::NIL)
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

      std::array<Uint8, 4> channels{0, 0, 0, 0xff};
      const std::array<const char*, 4> names{"r", "g", "b", "a"};
      for (size_t i = 0; i < names.size(); ++i)
      {
        auto channel = Roo::Dict::get_property(*color, names[i]);
        if (channel->type == Roo::Value::Type::NIL) continue;
        if (channel->type != Roo::Value::Type::NUMBER)
          throw Roo::TypeError(std::string(":") + names[i] + " must be a number");
        channels[i] = static_cast<Uint8>(channel->num().get_int());
      }
      fill_rect(rc.renderer,
                tile_mask_rect(tile, rect),
                channels[0],
                channels[1],
                channels[2],
                channels[3]);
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
      return Roo::map({Roo::keyword("x"),
                       Roo::number(rect.x),
                       Roo::keyword("y"),
                       Roo::number(rect.y),
                       Roo::keyword("w"),
                       Roo::number(rect.w),
                       Roo::keyword("h"),
                       Roo::number(rect.h)});
    }

    Roo::sptr_val point_value(int x, int y)
    {
      return Roo::map(
        {Roo::keyword("x"), Roo::number(x), Roo::keyword("y"), Roo::number(y)});
    }

    Roo::sptr_val image_render_options(const Roo::sptr_val& render_opts)
    {
      if (!render_opts || render_opts->type == Roo::Value::Type::NIL) return Roo::map({});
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
        defaults =
          Roo::map({Roo::keyword("target"),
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
      roo_context.call("pixils.render/image!",
                       {Roo::Dict::get_property(*tile, "image"), defaults});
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
      std::string type = tile_type(tile);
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
      auto tile = Roo::Dict::get_property(*item, "tile-definition");
      if ((!tile || tile->type == Roo::Value::Type::NIL) ||
          tile->type != Roo::Value::Type::MAP)
        return;

      auto offset = Roo::Dict::get_property(*item, "offset");
      int offset_x = 0;
      int offset_y = 0;
      if ((offset && offset->type != Roo::Value::Type::NIL) &&
          offset->type == Roo::Value::Type::MAP)
      {
        auto x = Roo::Dict::get_property(*offset, "x");
        auto y = Roo::Dict::get_property(*offset, "y");
        if (x->type == Roo::Value::Type::NUMBER)
          offset_x = x->num().get_int();
        else if (x->type != Roo::Value::Type::NIL)
          throw Roo::TypeError(":x must be a number");
        if (y->type == Roo::Value::Type::NUMBER)
          offset_y = y->num().get_int();
        else if (y->type != Roo::Value::Type::NIL)
          throw Roo::TypeError(":y must be a number");
      }

      TileDim dim = transition_source_tile_dim(rc, tile, size);
      Pixils::Rect target{offset_x, offset_y, dim.w, dim.h};
      std::string type = tile_type(tile);
      if (type == "color")
      {
        draw_color_tile_with_blend(rc, tile, target, erase_alpha_blend_mode());
      }
      else if (type == "sprite" || type == "image")
      {
        draw_texture_source_to(rc, tile, target, erase_alpha_blend_mode());
      }
    }

    Roo::sptr_val transition_component_tile(const Roo::sptr_val& tile, const char* component)
    {
      auto part = Roo::Dict::get_property(*tile, component);
      return Roo::Dict::get_property(*part, "tile-definition");
    }

    void draw_transition_overlay_image(Pixils::RenderContext& rc,
                                       const Roo::sptr_val& tile,
                                       const TileDim& size)
    {
      auto overlay = transition_component_tile(tile, "overlay");
      if (overlay && overlay->type != Roo::Value::Type::NIL)
      {
        draw_tile(rc, overlay, Pixils::Rect{0, 0, size.w, size.h}, 1.0);
      }

      auto mask_source = Roo::Dict::get_property(*tile, "mask-source");
      auto mask_items = Roo::Dict::get_property(*mask_source, "tiles");
      if ((mask_items && (mask_items->type == Roo::Value::Type::VECTOR ||
                          mask_items->type == Roo::Value::Type::LIST)))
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

      auto [bundle, asset] = resource_key(Roo::Dict::get_property(*tile, "image"));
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
      auto mask_source = Roo::Dict::get_property(*tile, "mask-source");
      auto size = Roo::Dict::get_property(*mask_source, "size");
      if (!size || size->type == Roo::Value::Type::NIL)
        size = Roo::Dict::get_property(*tile, "size");
      return tile_dim_value(size, 0);
    }

    void draw_transition_mask_tile(Pixils::RenderContext& rc,
                                   const Roo::sptr_val& tile,
                                   const Pixils::Rect& rect,
                                   double zoom)
    {
      auto base = transition_component_tile(tile, "base");
      auto overlay = transition_component_tile(tile, "overlay");
      if (base && base->type != Roo::Value::Type::NIL)
      {
        draw_tile(rc, base, rect, zoom);
      }

      SDL_Texture* image =
        ensure_transition_overlay_texture(rc, tile, transition_canvas_size(tile));
      if (image)
      {
        SDL_Rect dest = rect.to_SDL_rect();
        render_texture(rc.renderer, image, nullptr, &dest);
      }
      else if (overlay && overlay->type != Roo::Value::Type::NIL)
      {
        draw_tile(rc, overlay, rect, zoom);
      }
    }

    void draw_transition_overlay_tile(Pixils::RenderContext& rc,
                                      const Roo::sptr_val& tile,
                                      const Pixils::Rect& rect,
                                      double zoom)
    {
      auto base = transition_component_tile(tile, "base");
      auto overlay = transition_component_tile(tile, "overlay");
      if (base && base->type != Roo::Value::Type::NIL)
      {
        draw_tile(rc, base, rect, zoom);
      }
      if (overlay && overlay->type != Roo::Value::Type::NIL)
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
      auto base = transition_component_tile(tile, "base");
      auto overlay = transition_component_tile(tile, "overlay");
      if (base && base->type != Roo::Value::Type::NIL)
      {
        draw_tile(rc, base, rect, zoom);
      }

      SDL_Texture* image =
        ensure_transition_overlay_texture(rc, tile, transition_canvas_size(tile));
      if (image)
      {
        draw_texture_tile_with_options(roo_context,
                                       rc,
                                       tile,
                                       rect,
                                       false,
                                       zoom,
                                       render_opts);
      }
      else if (overlay && overlay->type != Roo::Value::Type::NIL)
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
      auto base = transition_component_tile(tile, "base");
      auto overlay = transition_component_tile(tile, "overlay");
      if (base && base->type != Roo::Value::Type::NIL)
      {
        draw_tile(rc, base, rect, zoom);
      }
      if (overlay && overlay->type != Roo::Value::Type::NIL)
      {
        draw_tile(roo_context, rc, overlay, rect, zoom, render_opts);
      }
    }

  } // namespace

  void draw_tile(Pixils::RenderContext& rc,
                 const Roo::sptr_val& tile,
                 const Pixils::Rect& rect,
                 double zoom)
  {
    if ((!tile || tile->type == Roo::Value::Type::NIL) ||
        tile->type != Roo::Value::Type::MAP)
    {
      draw_missing_tile(rc, rect);
      return;
    }

    std::string type = tile_type(tile);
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

  void draw_tile(Roo::Context& roo_context,
                 Pixils::RenderContext& rc,
                 const Roo::sptr_val& tile,
                 const Pixils::Rect& rect,
                 double zoom,
                 const Roo::sptr_val& render_opts)
  {
    if (!render_opts || render_opts->type == Roo::Value::Type::NIL)
    {
      draw_tile(rc, tile, rect, zoom);
      return;
    }

    std::string type = tile_type(tile);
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

  Roo::sptr_val render_tile(Roo::Context& roo_context,
                            Pixils::RenderContext& context,
                            const Roo::sptr_val& tile,
                            const Roo::sptr_val& opts)
  {
    auto zoom_value = Roo::Dict::get_property(*opts, "zoom");
    if (zoom_value->type != Roo::Value::Type::NIL &&
        zoom_value->type != Roo::Value::Type::NUMBER)
      throw Roo::TypeError(":zoom must be a number");
    double zoom =
      zoom_value->type == Roo::Value::Type::NIL ? 1.0 : zoom_value->num().get_double();
    if (!std::isfinite(zoom) || zoom <= 0.0)
    {
      throw Roo::TypeError(":zoom must be a positive finite number");
    }
    if (!tile || tile->type == Roo::Value::Type::NIL) return Roo::Constant::NIL;

    Pixils::Rect rect{};
    auto position = Roo::Dict::get_property(*opts, "pos");
    if (position && position->type != Roo::Value::Type::NIL)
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
      rect = Roo::obj<Pixils::Rect>(*Roo::Dict::get_property(*opts, "rect"));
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

} // namespace Pixils::Tilemap
