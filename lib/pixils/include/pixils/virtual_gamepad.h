#ifndef PIXILS_VIRTUAL_GAMEPAD_H
#define PIXILS_VIRTUAL_GAMEPAD_H

#include <pixils/virtual_gamepad_config.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>
#include <array>
#include <map>
#include <utility>

struct SDL_Renderer;

namespace Pixils
{
  /** A window overlay backed by an SDL virtual gamepad. */
  class VirtualGamepad
  {
    struct Control
    {
      int button = SDL_GAMEPAD_BUTTON_INVALID;
      bool stick = false;
    };

    using Finger = std::pair<SDL_TouchID, SDL_FingerID>;

    SDL_JoystickID instance_id = 0;
    SDL_Joystick* joystick = nullptr;
    std::map<Finger, Control> fingers;
    std::array<int, SDL_GAMEPAD_BUTTON_COUNT> button_holds{};
    bool stick_held = false;
    float stick_x = 0.0f;
    float stick_y = 0.0f;
    bool touch_mouse_captured = false;

   public:
    VirtualGamepad();
    ~VirtualGamepad();
    VirtualGamepad(const VirtualGamepad&) = delete;
    VirtualGamepad& operator=(const VirtualGamepad&) = delete;

    /** Apply requested enablement and the current physical controller state. */
    void configure(const VirtualGamepadConfig& config, bool controller_connected);

    bool active() const { return joystick != nullptr; }

    /** Handle a touch transition and report whether it belongs to the overlay. */
    bool handle_touch(const SDL_TouchFingerEvent& event, int width, int height);

    /** Release every active control, including a stick returned to center. */
    void release_all();

    /** Report whether a synthesized touch mouse event should be consumed. */
    bool consumes_touch_mouse(Uint32 type, float x, float y, int width, int height);

    /** Draw controls over the completed application frame. */
    void render(SDL_Renderer* renderer, int width, int height) const;

    SDL_JoystickID id() const { return instance_id; }

   private:
    Control hit(float x, float y, int width, int height) const;
    void set_button(int button, bool down);
    void set_stick(float x, float y, int width, int height);
  };
} // namespace Pixils

#endif
