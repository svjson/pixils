#include "render_namespace.h"

#include "render/tile.h"
#include "render/tile_lookup.h"
#include "render/tilemap.h"
#include "render/viewport.h"
#include <pixils/binding/pixils_namespace.h>
#include <pixils/binding/point_namespace.h>
#include <pixils/binding/rect_namespace.h>

#include <algorithm>
#include <roo/host/schema.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap::Script
{
  NATIVE_ADAPTER_IMPL(RenderPreparationAdapter,
                      RenderPreparation,
                      &HostType::RENDER_PREPARATION);

  /**
   * @brief Read the tilemap's natural tile dimensions at the Roo boundary.
   *
   * @param ctx Roo context used to bind a dimension map.
   * @param tilemap Tilemap whose `:tile-size` is read.
   * @return Positive native dimensions, defaulting to 16 by 16.
   */
  TileDim read_tile_size(Roo::Context& ctx, const Roo::sptr_val& tilemap)
  {
    TileDim tile_size{16, 16};
    auto size_value = Roo::Dict::get_property(*tilemap, "tile-size");
    if (size_value->type == Roo::Value::Type::NUMBER)
    {
      int size = std::max(1, size_value->num().get_int());
      tile_size = TileDim{size, size};
    }
    else if (size_value->type == Roo::Value::Type::MAP)
    {
      static Roo::MapSchema size_schema(
        {}, {{"w", &Roo::Type::NUMBER}, {"h", &Roo::Type::NUMBER}});
      auto size = size_schema.bind(ctx, *size_value);
      tile_size = TileDim{std::max(1, size.i32("w", 16)),
                          std::max(1, size.i32("h", 16))};
    }
    else if (size_value->type != Roo::Value::Type::NIL)
    {
      throw Roo::TypeError(":tile-size must be a number or dimension map");
    }
    return tile_size;
  }

  namespace Function
  {
    FUNC_IMPL(PrepareRender,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&PrepareRender::exec_prepare))));

    EXEC_BODY(PrepareRender, exec_prepare)
    {
      Pixils::RenderContext& rc = Roo::obj<Pixils::RenderContext>(
        *ctx.lookup(Pixils::Script::ID__PIXILS__RENDER_CONTEXT));
      return RenderPreparationAdapter::make_unique(
        rc, args[0], args[1], read_tile_size(ctx, args[0]));
    }

    FUNC_IMPL(RenderTileBang,
              MULTI_SIG((FN_ARGS((&Roo::Type::ANY), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&RenderTileBang::exec_render_tile)),
                        (FN_ARGS((&Roo::Type::MAP), (&Roo::Type::ANY), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&RenderTileBang::exec_render_tile_ref))));

    EXEC_BODY(RenderTileBang, exec_render_tile)
    {
      const auto& opts = args[1];
      bool has_pos = Roo::Dict::contains_key(*opts, "pos");
      bool has_rect = Roo::Dict::contains_key(*opts, "rect");
      if (has_pos == has_rect)
      {
        throw Roo::TypeError("tile! requires exactly one of :pos or :rect");
      }
      if (Roo::Dict::contains_key(*opts, "target") || Roo::Dict::contains_key(*opts, "scale"))
      {
        throw Roo::TypeError("tile! uses :pos or :rect for placement and :zoom for scale");
      }

      auto normalized = Roo::Dict::shallow_copy(opts);
      if (has_pos)
      {
        auto position = Roo::Dict::get_property(*opts, "pos");
        auto coercion = Pixils::Script::HostType::POINT.coerce(ctx, position);
        if (!coercion.success) throw Roo::TypeError(":pos must be a point");
        Roo::Dict::set_property(normalized, Roo::keyword("pos"), coercion.result);
      }
      else
      {
        auto rect = Roo::Dict::get_property(*opts, "rect");
        auto coercion = Pixils::Script::HostType::RECT.coerce(ctx, rect);
        if (!coercion.success) throw Roo::TypeError(":rect must be a rect");
        Roo::Dict::set_property(normalized, Roo::keyword("rect"), coercion.result);
      }

      Pixils::RenderContext& rc = Roo::obj<Pixils::RenderContext>(
        *ctx.lookup(Pixils::Script::ID__PIXILS__RENDER_CONTEXT));
      return Pixils::Tilemap::render_tile(ctx, rc, args[0], normalized);
    }

    EXEC_BODY(RenderTileBang, exec_render_tile_ref)
    {
      auto tile = Pixils::Tilemap::resolve_tile(args[0], args[1]);
      Roo::sptr_val_v resolved_args{tile, args[2]};
      return exec_render_tile(ctx, resolved_args);
    }

    FUNC_IMPL(RenderLayersBang,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&RenderLayersBang::exec_render_layers))));

    EXEC_BODY(RenderLayersBang, exec_render_layers)
    {
      Pixils::RenderContext& rc = Roo::obj<Pixils::RenderContext>(
        *ctx.lookup(Pixils::Script::ID__PIXILS__RENDER_CONTEXT));

      static Roo::MapSchema tilemap_schema(
        {},
        {{"width", &Roo::Type::NUMBER}, {"height", &Roo::Type::NUMBER}});
      static Roo::MapSchema options_schema({},
                                           {{"offset", &Pixils::Script::HostType::POINT},
                                            {"zoom", &Roo::Type::NUMBER},
                                            {"target-rect", &Roo::Type::MAP}});
      auto tilemap = tilemap_schema.bind(ctx, *args[0]);
      auto options = options_schema.bind(ctx, *args[1]);

      TileDim tile_size = read_tile_size(ctx, args[0]);

      std::optional<Pixils::Rect> target_rect;
      auto target_value = options.val("target-rect");
      if (target_value->type != Roo::Value::Type::NIL)
      {
        static Roo::MapSchema rect_schema({},
                                          {{"x", &Roo::Type::NUMBER},
                                           {"y", &Roo::Type::NUMBER},
                                           {"w", &Roo::Type::NUMBER},
                                           {"h", &Roo::Type::NUMBER}});
        auto rect = rect_schema.bind(ctx, *target_value);
        target_rect = Pixils::Rect{rect.i32("x", 0),
                                   rect.i32("y", 0),
                                   rect.i32("w", 0),
                                   rect.i32("h", 0)};
      }

      Pixils::Point offset =
        options.optional_obj<Pixils::Point>("offset").value_or(Pixils::Point{0, 0});
      Pixils::Tilemap::Viewport viewport =
        Pixils::Tilemap::make_viewport(tilemap.i32("width", 0),
                                       tilemap.i32("height", 0),
                                       tile_size,
                                       options.optional<double>("zoom").value_or(1.0),
                                       offset,
                                       target_rect);

      Pixils::Tilemap::ScalingMode scaling_mode = Pixils::Tilemap::ScalingMode::TILEMAP;
      auto scaling = Roo::Dict::get_property(*args[1], "scaling");
      if (scaling->type != Roo::Value::Type::NIL)
      {
        if (scaling->type != Roo::Value::Type::MAP)
        {
          throw Roo::TypeError(":scaling must be a map");
        }
        auto mode = Roo::Dict::get_property(*scaling, "mode");
        if (mode->type != Roo::Value::Type::KEYWORD)
        {
          throw Roo::TypeError(":scaling :mode must be :tiles or :tilemap");
        }
        if (mode->str() == "tiles")
        {
          scaling_mode = Pixils::Tilemap::ScalingMode::TILES;
        }
        else if (mode->str() == "tilemap")
        {
          scaling_mode = Pixils::Tilemap::ScalingMode::TILEMAP;
        }
        else
        {
          throw Roo::TypeError(":scaling :mode must be :tiles or :tilemap");
        }
      }

      RenderPreparation* preparation = nullptr;
      auto prepared = Roo::Dict::get_property(*args[1], "preparation");
      if (prepared->type != Roo::Value::Type::NIL)
      {
        if (!HostType::RENDER_PREPARATION.is_type_of(*prepared))
        {
          throw Roo::TypeError(":preparation must be a render preparation");
        }
        preparation = &Roo::obj<RenderPreparation>(*prepared);
      }

      return Roo::Value::boolean(Pixils::Tilemap::render_layers(
        ctx, rc, args[0], args[1], viewport, scaling_mode, preparation));
    }
  } // namespace Function

  RenderNamespace::RenderNamespace()
    : Roo::Namespace(std::string(NS__PIXILS__TILEMAP__RENDER_IMPL))
  {
    values.emplace("prepare", Function::PrepareRender::make());
    values.emplace("tile!", Function::RenderTileBang::make());
    values.emplace("render-layers!", Function::RenderLayersBang::make());
  }
} // namespace Pixils::Tilemap::Script
