#include "projection_namespace.h"

#include "projection/live_base.h"
#include "projection/tilemap.h"
#include "projection/transition.h"

#include <roo/runtime/value.h>

namespace Pixils::Tilemap::Script
{
  namespace Function
  {
    FUNC_IMPL(PrepareTilemap,
              MULTI_SIG((FN_ARGS((&Roo::Type::MAP)),
                         EXEC_DISPATCH(&PrepareTilemap::exec_prepare_tilemap)),
                        (FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&PrepareTilemap::exec_prepare_tilemap))));

    FUNC_IMPL(PrepareRegion,
              MULTI_SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&PrepareRegion::exec_prepare_region)),
                        (FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP), (&Roo::Type::MAP)),
                         EXEC_DISPATCH(&PrepareRegion::exec_prepare_region))));

    FUNC_IMPL(
      TransitionMaskDiagnostics,
      MULTI_SIG(
        (FN_ARGS((&Roo::Type::MAP)),
         EXEC_DISPATCH(&TransitionMaskDiagnostics::exec_transition_mask_diagnostics)),
        (FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
         EXEC_DISPATCH(&TransitionMaskDiagnostics::exec_transition_mask_diagnostics))));

    FUNC_IMPL(
      TransitionTileDefinition,
      SIG((FN_ARGS((&Roo::Type::MAP)),
           EXEC_DISPATCH(&TransitionTileDefinition::exec_transition_tile_definition))));

    FUNC_IMPL(LiveBaseTilemap,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&LiveBaseTilemap::exec_live_base_tilemap))));

    EXEC_BODY(PrepareTilemap, exec_prepare_tilemap)
    {
      return Pixils::Tilemap::prepare_tilemap(
        args[0],
        args.size() > 1 ? args[1] : Roo::Constant::NIL);
    }

    EXEC_BODY(PrepareRegion, exec_prepare_region)
    {
      return Pixils::Tilemap::prepare_region(args[0],
                                             args[1],
                                             args.size() > 2 ? args[2] : Roo::Constant::NIL);
    }

    EXEC_BODY(TransitionMaskDiagnostics, exec_transition_mask_diagnostics)
    {
      return Pixils::Tilemap::transition_mask_diagnostics(
        args[0],
        args.size() > 1 ? args[1] : Roo::Constant::NIL);
    }

    EXEC_BODY(TransitionTileDefinition, exec_transition_tile_definition)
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
    values.emplace("prepare-tilemap", Function::PrepareTilemap::make());
    values.emplace("prepare-region", Function::PrepareRegion::make());
    values.emplace("transition-mask-diagnostics",
                   Function::TransitionMaskDiagnostics::make());
    values.emplace("transition-tile-definition", Function::TransitionTileDefinition::make());
    values.emplace("live-base-tilemap", Function::LiveBaseTilemap::make());
  }
} // namespace Pixils::Tilemap::Script
