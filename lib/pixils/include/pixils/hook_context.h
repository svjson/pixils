
#ifndef __PIXILS__HOOK_CONTEXT_H_
#define __PIXILS__HOOK_CONTEXT_H_

#include <pixils/frame_events.h>

#include <memory>
#include <optional>

namespace Pixils
{
  struct RenderContext;
}

namespace Pixils::Runtime
{
  struct View;
  class ViewMutationTransaction;
} // namespace Pixils::Runtime

namespace Pixils
{
  /**
   * Bundles per-frame input state and render context info into the single
   * context object passed as the second argument to all mode hooks.
   */
  struct HookContext
  {
    FrameEvents* events;
    const RenderContext* render;
    std::shared_ptr<Runtime::View> current_view = nullptr;
    /** Invocation-local transaction for deferred definition changes. */
    Runtime::ViewMutationTransaction* view_mutation = nullptr;
    /** Concrete subtree currently receiving scoped passed interaction. */
    std::shared_ptr<Runtime::View> interaction_scope = nullptr;
    std::optional<int> available_width = std::nullopt;
    std::optional<int> available_height = std::nullopt;
  };

} // namespace Pixils

#endif /* __PIXILS__HOOK_CONTEXT_H_ */
