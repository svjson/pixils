
#ifndef PIXILS__PROGRAM_H
#define PIXILS__PROGRAM_H

#include "display.h"
#include "virtual_gamepad_config.h"

#include <optional>
#include <roo/runtime/value.h>
#include <string>
#include <vector>

namespace Roo
{
  class Runtime;
}

namespace Pixils
{
  namespace Runtime
  {
    struct Session;
  }

  class Program
  {
    std::string name;

   public:
    static constexpr int DEFAULT_TARGET_FRAME_RATE = 40;

    enum class FrameWait
    {
      PRECISE,
      SPIN
    };

    struct ToolBindings
    {
      std::optional<std::string> console = "key/F10";
      std::optional<std::string> frame_info = "key/F11";
    };

    Display display;
    std::string initial_mode;
    Roo::sptr_val initial_view_spec = Roo::Constant::NIL;
    std::optional<std::vector<std::string>> theme = std::nullopt;
    std::optional<std::string> theme_variant = std::nullopt;
    bool pointer_visible = true;
    VirtualGamepadConfig virtual_gamepad;
    ToolBindings tool_bindings;
    int target_frame_rate = DEFAULT_TARGET_FRAME_RATE;
    FrameWait frame_wait = FrameWait::PRECISE;
    std::optional<bool> vsync = std::nullopt;

    Program(const std::string& name,
            Display& display,
            const std::string& initial_mode,
            const Roo::sptr_val& initial_view_spec = Roo::Constant::NIL);

    const std::string& get_name() const;
    Display& get_display();
    void set_display(Display& display);
  };

  Program& load_program(Roo::Runtime& runtime, Runtime::Session& session);
} // namespace Pixils

#endif /* PROGRAM_H */
