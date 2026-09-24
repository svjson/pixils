#pragma once

#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  Roo::sptr_val render_map(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts);
  Roo::sptr_val render_rect(const Roo::sptr_val& tilemap,
                            const Roo::sptr_val& rect,
                            const Roo::sptr_val& opts);
  Roo::sptr_val transition_mask_diagnostics(const Roo::sptr_val& tilemap,
                                            const Roo::sptr_val& opts);
  Roo::sptr_val transition_tile_definition(const Roo::sptr_val& request);
  Roo::sptr_val find_layer_cells(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts);
  Roo::sptr_val live_base_tilemap(const Roo::sptr_val& tilemap, const Roo::sptr_val& opts);
}
