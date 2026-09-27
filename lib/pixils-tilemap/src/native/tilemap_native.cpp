#include "tilemap_materializer.h"
#include "tilemap_ops.h"
#include "tilemap_renderer.h"
#include <pixils/binding/pixils_namespace.h>
#include <pixils/binding/point_namespace.h>

#include <exception>
#include <memory>
#include <roo-package/native_abi.h>
#include <roo/exec.h>
#include <roo/namespace.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/value.h>
#include <string>

namespace
{
  std::string package_last_error;

  namespace Function
  {
    FUNC(RenderLayersBang, render_layers);
    FUNC(RenderMap, native_render_map);
    FUNC(RenderRect, native_render_rect);
    FUNC(TransitionMaskDiagnostics, native_transition_mask_diagnostics);
    FUNC(TransitionTileDefinition, native_transition_tile_definition);
    FUNC(FindLayerCells, find_layer_cells);
    FUNC(LiveBaseTilemap, live_base_tilemap);

    FUNC_IMPL(RenderLayersBang,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&RenderLayersBang::exec_render_layers))));

    FUNC_IMPL(RenderMap,
              MULTI_SIG((FN_ARGS((&Roo::Type::MAP)),
                         EXEC_DISPATCH(&RenderMap::exec_native_render_map)),
                        (FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&RenderMap::exec_native_render_map))));

    FUNC_IMPL(RenderRect,
              MULTI_SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&RenderRect::exec_native_render_rect)),
                        (FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&RenderRect::exec_native_render_rect))));

    FUNC_IMPL(
      TransitionMaskDiagnostics,
      MULTI_SIG(
        (FN_ARGS((&Roo::Type::MAP)),
         EXEC_DISPATCH(&TransitionMaskDiagnostics::exec_native_transition_mask_diagnostics)),
        (FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
         EXEC_DISPATCH(
           &TransitionMaskDiagnostics::exec_native_transition_mask_diagnostics))));

    FUNC_IMPL(TransitionTileDefinition,
              SIG((FN_ARGS((&Roo::Type::MAP)),
                   EXEC_DISPATCH(
                     &TransitionTileDefinition::exec_native_transition_tile_definition))));

    FUNC_IMPL(FindLayerCells,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&FindLayerCells::exec_find_layer_cells))));

    FUNC_IMPL(LiveBaseTilemap,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&LiveBaseTilemap::exec_live_base_tilemap))));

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

    EXEC_BODY(RenderMap, exec_native_render_map)
    {
      return Pixils::Tilemap::render_map(args[0],
                                         args.size() > 1 ? args[1] : Roo::Constant::NIL);
    }

    EXEC_BODY(RenderRect, exec_native_render_rect)
    {
      return Pixils::Tilemap::render_rect(args[0],
                                          args[1],
                                          args.size() > 2 ? args[2] : Roo::Constant::NIL);
    }

    EXEC_BODY(TransitionMaskDiagnostics, exec_native_transition_mask_diagnostics)
    {
      return Pixils::Tilemap::transition_mask_diagnostics(
        args[0],
        args.size() > 1 ? args[1] : Roo::Constant::NIL);
    }

    EXEC_BODY(TransitionTileDefinition, exec_native_transition_tile_definition)
    {
      return Pixils::Tilemap::transition_tile_definition(args[0]);
    }

    EXEC_BODY(FindLayerCells, exec_find_layer_cells)
    {
      return Pixils::Tilemap::find_layer_cells(args[0], args[1]);
    }

    EXEC_BODY(LiveBaseTilemap, exec_live_base_tilemap)
    {
      return Pixils::Tilemap::live_base_tilemap(args[0], args[1]);
    }
  } // namespace Function

  class RenderImplNamespace : public Roo::Namespace
  {
   public:
    RenderImplNamespace()
      : Roo::Namespace("pixils.tilemap.render-impl")
    {
      values.emplace("render-layers!", Function::RenderLayersBang::make());
    }
  };

  class MaterializeNamespace : public Roo::Namespace
  {
   public:
    MaterializeNamespace()
      : Roo::Namespace("pixils.tilemap.materialize")
    {
      values.emplace("render-map", Function::RenderMap::make());
      values.emplace("render-rect", Function::RenderRect::make());
      values.emplace("transition-mask-diagnostics",
                     Function::TransitionMaskDiagnostics::make());
      values.emplace("transition-tile-definition",
                     Function::TransitionTileDefinition::make());
    }
  };

  class OpsImplNamespace : public Roo::Namespace
  {
   public:
    OpsImplNamespace()
      : Roo::Namespace("pixils.tilemap.ops-impl")
    {
      values.emplace("find-layer-cells", Function::FindLayerCells::make());
      values.emplace("live-base-tilemap", Function::LiveBaseTilemap::make());
    }
  };

  int load_native_package(const RooNativeHostV1* host)
  {
    package_last_error.clear();
    try
    {
      auto ns = std::make_unique<RenderImplNamespace>();
      ns->set_origin(Roo::Namespace::Origin::native());
      if (host->register_namespace(host->user, ns.release()) != 0)
      {
        return 1;
      }
      auto materialize_ns = std::make_unique<MaterializeNamespace>();
      materialize_ns->set_origin(Roo::Namespace::Origin::native());
      if (host->register_namespace(host->user, materialize_ns.release()) != 0)
      {
        return 1;
      }
      auto ops_ns = std::make_unique<OpsImplNamespace>();
      ops_ns->set_origin(Roo::Namespace::Origin::native());
      if (host->register_namespace(host->user, ops_ns.release()) != 0)
      {
        return 1;
      }
      return 0;
    }
    catch (const std::exception& e)
    {
      package_last_error = e.what();
      return 1;
    }
  }

  const char* last_error()
  {
    return package_last_error.c_str();
  }
} // namespace

extern "C" ROO_NATIVE_EXPORT const RooNativePackageV1* roo_native_package_v1()
{
  static const RooNativePackageV1 package{
    ROO_NATIVE_ABI_VERSION,
    sizeof(RooNativePackageV1),
    "pixils-tilemap-native",
    "0.1.0",
    ROO_NATIVE_CXX_ABI,
    load_native_package,
    last_error,
  };
  return &package;
}
