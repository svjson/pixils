#include "projection_namespace.h"

#include "../tilemap_materializer.h"
#include "../tilemap_ops.h"

#include <roo/runtime/value.h>

namespace Pixils::Tilemap::Script
{
  namespace Function
  {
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

    FUNC_IMPL(LiveBaseTilemap,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&LiveBaseTilemap::exec_live_base_tilemap))));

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

    EXEC_BODY(LiveBaseTilemap, exec_live_base_tilemap)
    {
      return Pixils::Tilemap::live_base_tilemap(args[0], args[1]);
    }
  } // namespace Function

  ProjectionNamespace::ProjectionNamespace()
    : Roo::Namespace(std::string(NS__PIXILS__TILEMAP__PROJECTION))
  {
    values.emplace("render-map", Function::RenderMap::make());
    values.emplace("render-rect", Function::RenderRect::make());
    values.emplace("transition-mask-diagnostics",
                   Function::TransitionMaskDiagnostics::make());
    values.emplace("transition-tile-definition", Function::TransitionTileDefinition::make());
    values.emplace("live-base-tilemap", Function::LiveBaseTilemap::make());
  }
} // namespace Pixils::Tilemap::Script
