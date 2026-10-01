#include "render_namespace.h"

#include "../tilemap_renderer.h"
#include <pixils/binding/pixils_namespace.h>
#include <pixils/binding/point_namespace.h>

#include <roo/runtime/dict.h>
#include <roo/runtime/value.h>

namespace Pixils::Tilemap::Script
{
  namespace Function
  {
    FUNC_IMPL(RenderTileBang,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::ANY), (&Roo::Type::ANY)),
                   EXEC_DISPATCH(&RenderTileBang::exec_render_tile))));

    EXEC_BODY(RenderTileBang, exec_render_tile)
    {
      return Pixils::Tilemap::render_tile(ctx, args[0], args[1], args[2]);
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
