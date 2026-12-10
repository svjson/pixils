
#include <pixils/binding/point_namespace.h>
#include <pixils/frame_events.h>
#include <pixils/keyboard.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_mouse.h>
#include <algorithm>
#include <roo/runtime/seq.h>
#include <utility>

namespace Pixils
{
  namespace
  {
    Roo::sptr_val mouse_button_keyword(Uint8 button)
    {
      switch (button)
      {
      case SDL_BUTTON_LEFT:
        return Roo::keyword("left");
      case SDL_BUTTON_RIGHT:
        return Roo::keyword("right");
      case SDL_BUTTON_MIDDLE:
        return Roo::keyword("middle");
      default:
        return Roo::Constant::NIL;
      }
    }

    Roo::sptr_val gamepad_button_keyword(Uint8 button)
    {
      switch (static_cast<SDL_GamepadButton>(button))
      {
      case SDL_GAMEPAD_BUTTON_SOUTH:
        return Roo::keyword("gamepad/south");
      case SDL_GAMEPAD_BUTTON_EAST:
        return Roo::keyword("gamepad/east");
      case SDL_GAMEPAD_BUTTON_WEST:
        return Roo::keyword("gamepad/west");
      case SDL_GAMEPAD_BUTTON_NORTH:
        return Roo::keyword("gamepad/north");
      case SDL_GAMEPAD_BUTTON_BACK:
        return Roo::keyword("gamepad/back");
      case SDL_GAMEPAD_BUTTON_GUIDE:
        return Roo::keyword("gamepad/guide");
      case SDL_GAMEPAD_BUTTON_START:
        return Roo::keyword("gamepad/start");
      case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        return Roo::keyword("gamepad/left-stick");
      case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        return Roo::keyword("gamepad/right-stick");
      case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return Roo::keyword("gamepad/left-shoulder");
      case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return Roo::keyword("gamepad/right-shoulder");
      case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return Roo::keyword("gamepad/dpad-up");
      case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return Roo::keyword("gamepad/dpad-down");
      case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return Roo::keyword("gamepad/dpad-left");
      case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return Roo::keyword("gamepad/dpad-right");
      case SDL_GAMEPAD_BUTTON_MISC1:
        return Roo::keyword("gamepad/misc-1");
      case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1:
        return Roo::keyword("gamepad/right-paddle-1");
      case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1:
        return Roo::keyword("gamepad/left-paddle-1");
      case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2:
        return Roo::keyword("gamepad/right-paddle-2");
      case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2:
        return Roo::keyword("gamepad/left-paddle-2");
      case SDL_GAMEPAD_BUTTON_TOUCHPAD:
        return Roo::keyword("gamepad/touchpad");
      case SDL_GAMEPAD_BUTTON_MISC2:
        return Roo::keyword("gamepad/misc-2");
      case SDL_GAMEPAD_BUTTON_MISC3:
        return Roo::keyword("gamepad/misc-3");
      case SDL_GAMEPAD_BUTTON_MISC4:
        return Roo::keyword("gamepad/misc-4");
      case SDL_GAMEPAD_BUTTON_MISC5:
        return Roo::keyword("gamepad/misc-5");
      case SDL_GAMEPAD_BUTTON_MISC6:
        return Roo::keyword("gamepad/misc-6");
      default:
        return Roo::Constant::NIL;
      }
    }

    Roo::sptr_val gamepad_axis_keyword(Uint8 axis)
    {
      switch (static_cast<SDL_GamepadAxis>(axis))
      {
      case SDL_GAMEPAD_AXIS_LEFTX:
        return Roo::keyword("gamepad/left-x");
      case SDL_GAMEPAD_AXIS_LEFTY:
        return Roo::keyword("gamepad/left-y");
      case SDL_GAMEPAD_AXIS_RIGHTX:
        return Roo::keyword("gamepad/right-x");
      case SDL_GAMEPAD_AXIS_RIGHTY:
        return Roo::keyword("gamepad/right-y");
      case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
        return Roo::keyword("gamepad/left-trigger");
      case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
        return Roo::keyword("gamepad/right-trigger");
      default:
        return Roo::Constant::NIL;
      }
    }

    float normalized_gamepad_axis(const SDL_GamepadAxisEvent& event)
    {
      if (event.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
          event.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
      {
        return static_cast<float>(event.value) / 32767.0f;
      }
      return event.value < 0 ? static_cast<float>(event.value) / 32768.0f
                             : static_cast<float>(event.value) / 32767.0f;
    }
  } // namespace

  FrameEvents::FrameEvents()
    : mouse_pos(Script::PointAdapter::make_unique(0.0f, 0.0f))
    , mouse_button_down(Roo::Constant::NIL)
    , mouse_button_up(Roo::Constant::NIL)
    , mouse_wheel(Roo::Constant::NIL)
  {
  }

  void FrameEvents::clear_keyboard_transients()
  {
    key_down = Roo::Constant::NIL;
    key_up = Roo::Constant::NIL;
  }

  void FrameEvents::clear_transients()
  {
    clear_keyboard_transients();
    mouse_button_down = Roo::Constant::NIL;
    mouse_button_up = Roo::Constant::NIL;
    mouse_wheel = Roo::Constant::NIL;
    mouse_button_down_clicks = 1;
    mouse_button_up_clicks = 1;
    mouse_moved = false;
    gamepad_transitions.clear();
  }

  void FrameEvents::set_mouse_position(int x, int y)
  {
    mouse_pos =
      Script::PointAdapter::make_unique(static_cast<float>(x), static_cast<float>(y));
  }

  void FrameEvents::do_mouse_motion(int x, int y)
  {
    set_mouse_position(x, y);
    mouse_moved = true;
  }

  void FrameEvents::do_mouse_button_down(const SDL_MouseButtonEvent& event)
  {
    auto btn = mouse_button_keyword(event.button);
    if (*btn == *Roo::Constant::NIL) return;
    mouse_button_down = btn;
    mouse_button_down_clicks = std::max<uint8_t>(event.clicks, 1);
    Roo::append(*mouse_held, btn);
  }

  void FrameEvents::do_mouse_button_up(const SDL_MouseButtonEvent& event)
  {
    auto btn = mouse_button_keyword(event.button);
    if (*btn == *Roo::Constant::NIL) return;
    mouse_button_up = btn;
    mouse_button_up_clicks = std::max<uint8_t>(event.clicks, 1);
    auto& children = mouse_held->mut_elements();
    auto it = std::remove_if(children.begin(),
                             children.end(),
                             [btn](const Roo::sptr_val& hbtn) { return *btn == *hbtn; });
    if (it != children.end()) children.erase(it);
  }

  void FrameEvents::do_mouse_wheel(const SDL_MouseWheelEvent& event)
  {
    if (mouse_wheel && mouse_wheel->type != Roo::Value::Type::NIL)
    {
      const Point& current = Roo::obj<Point>(*mouse_wheel);
      mouse_wheel =
        Script::PointAdapter::make_unique(current.x + event.x, current.y + event.y);
      return;
    }

    mouse_wheel = Script::PointAdapter::make_unique(event.x, event.y);
  }

  void FrameEvents::do_gamepad_button_down(const Roo::sptr_val& gamepad,
                                           const SDL_GamepadButtonEvent& event)
  {
    auto button = gamepad_button_keyword(event.button);
    if (*button == *Roo::Constant::NIL) return;
    gamepad_transitions.push_back({GamepadTransition::Kind::BUTTON_DOWN, gamepad, button});
  }

  void FrameEvents::do_gamepad_button_up(const Roo::sptr_val& gamepad,
                                         const SDL_GamepadButtonEvent& event)
  {
    auto button = gamepad_button_keyword(event.button);
    if (*button == *Roo::Constant::NIL) return;
    gamepad_transitions.push_back({GamepadTransition::Kind::BUTTON_UP, gamepad, button});
  }

  void FrameEvents::do_gamepad_axis_motion(const Roo::sptr_val& gamepad,
                                           const SDL_GamepadAxisEvent& event)
  {
    auto axis = gamepad_axis_keyword(event.axis);
    if (*axis == *Roo::Constant::NIL) return;
    gamepad_transitions.push_back(
      {GamepadTransition::Kind::AXIS_MOTION, gamepad, axis, normalized_gamepad_axis(event)});
  }

  std::vector<GamepadTransition> FrameEvents::take_gamepad_transitions()
  {
    return std::exchange(gamepad_transitions, {});
  }

  void FrameEvents::do_key_down(const SDL_KeyboardEvent& event)
  {
    auto key = Keyboard::key_event_to_roo_key(event);
    if (*key == *Roo::Constant::NIL)
    {
      return;
    }

    if (this->is_key_held(*key))
    {
      return;
    }

    Roo::append(*this->held_keys, key);
    this->key_down = key;
  }

  void FrameEvents::do_key_up(const SDL_KeyboardEvent& event)
  {
    auto key = Keyboard::key_event_to_roo_key(event);
    key_up = key;

    auto& children = this->held_keys->mut_elements();
    auto it = std::remove_if(children.begin(),
                             children.end(),
                             [key](const Roo::sptr_val& hkey) { return *key == *hkey; });

    if (it != children.end())
    {
      children.erase(it);
    }
  }

  bool FrameEvents::is_key_held(const Roo::Value& key) const
  {
    auto& children = this->held_keys->mut_elements();
    auto it = std::find_if(children.begin(),
                           children.end(),
                           [key](const Roo::sptr_val& hkey) { return key == *hkey; });

    return it != children.end();
  }
} // namespace Pixils
