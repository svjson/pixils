#include "query_namespace.h"

#include "query/layer_cells.h"

namespace Pixils::Tilemap::Script
{
  namespace Function
  {
    FUNC_IMPL(FindLayerCells,
              SIG((FN_ARGS((&Roo::Type::MAP), (&Roo::Type::MAP)),
                   EXEC_DISPATCH(&FindLayerCells::exec_find_layer_cells))));

    EXEC_BODY(FindLayerCells, exec_find_layer_cells)
    {
      return Pixils::Tilemap::find_layer_cells(args[0], args[1]);
    }
  } // namespace Function

  QueryNamespace::QueryNamespace()
    : Roo::Namespace(std::string(NS__PIXILS__TILEMAP__QUERY))
  {
    values.emplace("find-layer-cells", Function::FindLayerCells::make());
  }
} // namespace Pixils::Tilemap::Script
