#pragma once

#include <pixils/context.h>

#include <roo/runtime/value.h>

namespace Pixils::Tilemap
{
  bool render_layers(Pixils::RenderContext& context,
                     const Roo::sptr_val& tilemap,
                     const Roo::sptr_val& opts);
}
