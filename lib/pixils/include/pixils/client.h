
#ifndef __PIXILS__CLIENT_H_
#define __PIXILS__CLIENT_H_

#include "pixils/console.h"
#include <pixils/frame_events.h>
#include <pixils/hook_context.h>
#include <pixils/runtime/session.h>
#include <pixils/ui/style.h>
#include <pixils/virtual_gamepad.h>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_mouse.h>
#include <map>
#include <roo/runtime/value.h>
#include <stddef.h>
#include <string>

namespace Roo
{
  class Array;
  class Runtime;
} // namespace Roo

namespace Pixils
{
  namespace Runtime
  {
    struct Mode;
  }

  namespace Script
  {
    class ModeAdapter;
  }

  class Program;
  struct RenderContext;

  class Client
  {
    enum class Tool
    {
      NONE,
      CONSOLE,
      FRAME_INFO
    };

    struct GamepadConnection
    {
      SDL_Gamepad* handle = nullptr;
      Roo::sptr_val source = Roo::Constant::NIL;
      bool virtual_device = false;
    };

    Roo::Runtime& roo;
    RenderContext& ctx;
    FrameEvents events;
    HookContext hook_ctx;
    Runtime::Session session;
    Program* program = nullptr;

    std::unique_ptr<ConsoleOverlay> console = nullptr;
    std::unique_ptr<VirtualGamepad> virtual_gamepad = nullptr;
    std::unique_ptr<Text::Renderer> stats_text_renderer = nullptr;
    bool stats_overlay_visible = false;
    double last_frame_time_ms = 0.0;
    double last_frame_rate = 0.0;
    double last_update_time_ms = 0.0;
    double last_render_time_ms = 0.0;
    double last_present_time_ms = 0.0;
    double last_pacing_wait_ms = 0.0;
    std::map<UI::SystemCursor, SDL_Cursor*> cursor_cache;
    std::map<std::string, SDL_Cursor*> image_cursor_cache;
    std::optional<UI::CursorSpec> active_cursor = std::nullopt;
    std::map<SDL_JoystickID, GamepadConnection> gamepads;
    size_t next_gamepad_source = 1;

   public:
    Client(Roo::Runtime& roo_runtime, RenderContext& ctx);
    Client(Roo::Runtime& roo_runtime, RenderContext& ctx, Runtime::Mode& root_mode);
    ~Client();

    void run();

   private:
    Client(Roo::Runtime& roo_runtime, RenderContext& ctx, bool init_mode);

    void init_console();
    void main_loop();
    void render_stats_overlay();

    void handle_keydown(SDL_KeyboardEvent& event);
    void handle_keyup(SDL_KeyboardEvent& event);
    Tool bound_tool(const Roo::sptr_val& input) const;
    void activate_tool(Tool tool);
    void add_gamepad(SDL_JoystickID instance_id);
    void remove_gamepad(SDL_JoystickID instance_id);
    bool has_physical_gamepad() const;
    void reconcile_virtual_gamepad();
    Roo::sptr_val gamepad_source(SDL_JoystickID instance_id);
    void update_cursor();
    SDL_Cursor* system_cursor(UI::SystemCursor cursor);
    SDL_Cursor* image_cursor(const UI::ImageCursor& cursor);
    SDL_Cursor* resolved_cursor(const UI::CursorSpec& cursor);
    std::optional<UI::ImageCursor> app_rendered_cursor(const UI::CursorSpec& cursor) const;
    void render_app_cursor();
  };

} // namespace Pixils

#endif
