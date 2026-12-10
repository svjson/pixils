#ifndef PIXILS__TEST__INPUT_SIMULATOR_H
#define PIXILS__TEST__INPUT_SIMULATOR_H

#include <pixils/frame_events.h>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <string>
#include <utility>

class InputSimulator
{
 public:
  using Coord = std::pair<int, int>;

  explicit InputSimulator(Pixils::FrameEvents& events);

  void mouse_move(Coord position);
  void mouse_move(int x, int y);
  void mouse_down(Uint8 button = SDL_BUTTON_LEFT, Uint8 clicks = 1);
  void mouse_down(Coord position, Uint8 button = SDL_BUTTON_LEFT, Uint8 clicks = 1);
  void mouse_up(Uint8 button = SDL_BUTTON_LEFT, Uint8 clicks = 1);
  void mouse_up(Coord position, Uint8 button = SDL_BUTTON_LEFT, Uint8 clicks = 1);
  void mouse_wheel(float x, float y);
  void mouse_wheel(Coord position, float x, float y);
  void key_down(SDL_Keycode key);
  void key_up(SDL_Keycode key);
  void gamepad_button_down(const std::string& gamepad, SDL_GamepadButton button);
  void gamepad_button_up(const std::string& gamepad, SDL_GamepadButton button);
  void gamepad_axis_motion(const std::string& gamepad, SDL_GamepadAxis axis, Sint16 value);

  /**
   * Clear per-frame transient events while preserving held buttons/keys.
   */
  void clear_transients();

 private:
  Pixils::FrameEvents& _events;
  Coord _mouse_pos = {0, 0};
};

#endif
