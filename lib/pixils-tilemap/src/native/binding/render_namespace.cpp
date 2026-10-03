#include "render_namespace.h"

#include "../tilemap_renderer.h"
#include <pixils/binding/pixils_namespace.h>
#include <pixils/binding/point_namespace.h>
#include <pixils/binding/rect_namespace.h>

#include <roo/runtime/dict.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap::Script
{
  namespace Function
  {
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

      Roo::sptr_val opts = Roo::Dict::shallow_copy(args[1]);
      auto offset = Roo::Dict::get_property(*opts, "offset");
      if (*offset == *Roo::Constant::NIL)
      {
        offset = Pixils::Script::PointAdapter::make_unique(0, 0);
      }
      else if (!Pixils::Script::HostType::POINT.is_type_of(*offset))
      {
        auto coercion = Pixils::Script::HostType::POINT.coerce(ctx, offset);
        if (!coercion.success)
        {
          throw Roo::TypeError(":offset must be a point");
        }
        offset = coercion.result;
      }
      Roo::Dict::set_property(opts, Roo::keyword("offset"), offset);

      return Roo::Value::boolean(Pixils::Tilemap::render_layers(ctx, rc, args[0], opts));
    }
  } // namespace Function

  RenderNamespace::RenderNamespace()
    : Roo::Namespace(std::string(NS__PIXILS__TILEMAP__RENDER_IMPL))
  {
    values.emplace("tile!", Function::RenderTileBang::make());
    values.emplace("render-layers!", Function::RenderLayersBang::make());
  }
} // namespace Pixils::Tilemap::Script
