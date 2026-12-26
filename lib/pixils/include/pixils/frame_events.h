
#ifndef _PIXILS__FRAME_EVENTS_H_
#define _PIXILS__FRAME_EVENTS_H_

#include <SDL3/SDL_events.h>
#include <roo/runtime/value.h>
#include <vector>

namespace Pixils
{
  Roo::sptr_val gamepad_button_keyword(Uint8 button);

  struct GamepadTransition
  {
    enum class Kind
    {
      BUTTON_DOWN,
      BUTTON_UP,
      AXIS_MOTION
    };

    Kind kind;
    Roo::sptr_val gamepad;
    Roo::sptr_val control;
    float value = 0.0f;
  };

  struct FrameEvents
  {
    Roo::sptr_val held_keys = Roo::vector({});
    Roo::sptr_val key_down = Roo::Constant::NIL;
    Roo::sptr_val key_up = Roo::Constant::NIL;

    Roo::sptr_val mouse_pos;
    Roo::sptr_val mouse_button_down;
    Roo::sptr_val mouse_button_up;
    Roo::sptr_val mouse_wheel;
    uint8_t mouse_button_down_clicks = 1;
    uint8_t mouse_button_up_clicks = 1;
    Roo::sptr_val mouse_held = Roo::vector({});
    bool mouse_moved = false;
    std::vector<GamepadTransition> gamepad_transitions;

    FrameEvents();

    void clear_keyboard_transients();
    void clear_transients();

    bool is_key_held(const Roo::Value& key) const;

    void do_key_down(const SDL_KeyboardEvent& event);
    void do_key_up(const SDL_KeyboardEvent& event);

    void set_mouse_position(int x, int y);
    void do_mouse_motion(int x, int y);
    void do_mouse_button_down(const SDL_MouseButtonEvent& event);
    void do_mouse_button_up(const SDL_MouseButtonEvent& event);
    void do_mouse_wheel(const SDL_MouseWheelEvent& event);
    void do_gamepad_button_down(const Roo::sptr_val& gamepad,
                                const SDL_GamepadButtonEvent& event);
    void do_gamepad_button_up(const Roo::sptr_val& gamepad,
                              const SDL_GamepadButtonEvent& event);
    void do_gamepad_axis_motion(const Roo::sptr_val& gamepad,
                                const SDL_GamepadAxisEvent& event);
    std::vector<GamepadTransition> take_gamepad_transitions();
  };
} // namespace Pixils

#endif
