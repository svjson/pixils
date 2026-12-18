#include <pixils/virtual_gamepad.h>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_render.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

namespace Pixils
{
  namespace
  {
    struct Circle
    {
      float x;
      float y;
      float radius;
    };

    struct Button
    {
      SDL_GamepadButton code;
      Circle circle;
    };

    struct Layout
    {
      std::array<Button, 12> buttons;
      Circle stick;
    };

    Layout layout(int width, int height)
    {
      float radius = std::clamp(std::min(width, height) * 0.052f, 18.0f, 42.0f);
      float step = radius * 2.15f;
      float left = std::max(radius * 3.3f, width * 0.18f);
      float right = std::min(width - radius * 3.3f, width * 0.82f);
      float bottom = height - radius * 3.3f;
      float top = radius * 1.6f;
      float center = width * 0.5f;
      return {{Button{SDL_GAMEPAD_BUTTON_DPAD_UP, {left, bottom - step, radius}},
               Button{SDL_GAMEPAD_BUTTON_DPAD_DOWN, {left, bottom + step, radius}},
               Button{SDL_GAMEPAD_BUTTON_DPAD_LEFT, {left - step, bottom, radius}},
               Button{SDL_GAMEPAD_BUTTON_DPAD_RIGHT, {left + step, bottom, radius}},
               Button{SDL_GAMEPAD_BUTTON_NORTH, {right, bottom - step, radius}},
               Button{SDL_GAMEPAD_BUTTON_SOUTH, {right, bottom + step, radius}},
               Button{SDL_GAMEPAD_BUTTON_WEST, {right - step, bottom, radius}},
               Button{SDL_GAMEPAD_BUTTON_EAST, {right + step, bottom, radius}},
               Button{SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, {left, top, radius}},
               Button{SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, {right, top, radius}},
               Button{SDL_GAMEPAD_BUTTON_BACK, {center - step, top, radius * 0.72f}},
               Button{SDL_GAMEPAD_BUTTON_START, {center + step, top, radius * 0.72f}}},
              {left, bottom - step * 3.0f, radius * 1.35f}};
    }

    bool contains(const Circle& circle, float x, float y)
    {
      float dx = x - circle.x;
      float dy = y - circle.y;
      return dx * dx + dy * dy <= circle.radius * circle.radius;
    }

    void draw_circle(SDL_Renderer* renderer, const Circle& circle, bool held)
    {
      constexpr int segments = 28;
      constexpr float pi = 3.14159265358979323846f;
      SDL_FColor fill{1.0f, 1.0f, 1.0f, held ? 0.34f : 0.15f};
      std::array<SDL_Vertex, segments + 1> vertices{};
      std::array<SDL_FPoint, segments + 1> outline{};
      vertices[0] = {{circle.x, circle.y}, fill, {0.0f, 0.0f}};
      for (int i = 0; i < segments; ++i)
      {
        float angle = 2.0f * pi * i / segments;
        float x = circle.x + std::cos(angle) * circle.radius;
        float y = circle.y + std::sin(angle) * circle.radius;
        vertices[i + 1] = {{x, y}, fill, {0.0f, 0.0f}};
        outline[i] = {x, y};
      }
      outline[segments] = outline[0];

      std::array<int, segments * 3> indices{};
      for (int i = 0; i < segments; ++i)
      {
        indices[i * 3] = 0;
        indices[i * 3 + 1] = i + 1;
        indices[i * 3 + 2] = (i + 1) % segments + 1;
      }
      SDL_RenderGeometry(renderer,
                         nullptr,
                         vertices.data(),
                         vertices.size(),
                         indices.data(),
                         indices.size());
      SDL_SetRenderDrawColor(renderer, 255, 255, 255, held ? 220 : 150);
      SDL_RenderLines(renderer, outline.data(), outline.size());
    }
  } // namespace

  VirtualGamepad::VirtualGamepad() = default;

  VirtualGamepad::~VirtualGamepad()
  {
    configure({}, false);
  }

  void VirtualGamepad::configure(const VirtualGamepadConfig& config,
                                 bool controller_connected)
  {
    bool requested =
      config.enabled && (!config.disable_when_controller_connected || !controller_connected);
    if (requested == active()) return;
    if (!requested)
    {
      release_all();
      SDL_UpdateJoysticks();
      SDL_CloseJoystick(joystick);
      SDL_DetachVirtualJoystick(instance_id);
      joystick = nullptr;
      instance_id = 0;
      touch_mouse_captured = false;
      return;
    }

    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    desc.name = "Pixils Virtual Gamepad";
    instance_id = SDL_AttachVirtualJoystick(&desc);
    if (!instance_id)
      throw std::runtime_error(std::string("Could not attach virtual gamepad: ") +
                               SDL_GetError());

    joystick = SDL_OpenJoystick(instance_id);
    if (!joystick)
    {
      SDL_DetachVirtualJoystick(instance_id);
      throw std::runtime_error(std::string("Could not open virtual gamepad: ") +
                               SDL_GetError());
    }
  }

  VirtualGamepad::Control VirtualGamepad::hit(float x, float y, int width, int height) const
  {
    auto controls = layout(width, height);
    if (contains(controls.stick, x, y)) return {SDL_GAMEPAD_BUTTON_INVALID, true};
    for (const auto& button : controls.buttons)
    {
      if (contains(button.circle, x, y)) return {button.code, false};
    }
    return {};
  }

  void VirtualGamepad::set_button(int button, bool down)
  {
    if (button < 0 || button >= SDL_GAMEPAD_BUTTON_COUNT) return;
    int& holds = button_holds[button];
    if (down)
    {
      if (++holds == 1) SDL_SetJoystickVirtualButton(joystick, button, true);
    }
    else if (holds > 0 && --holds == 0)
    {
      SDL_SetJoystickVirtualButton(joystick, button, false);
    }
  }

  void VirtualGamepad::set_stick(float x, float y, int width, int height)
  {
    auto circle = layout(width, height).stick;
    float dx = std::clamp((x - circle.x) / circle.radius, -1.0f, 1.0f);
    float dy = std::clamp((y - circle.y) / circle.radius, -1.0f, 1.0f);
    stick_x = dx;
    stick_y = dy;
    SDL_SetJoystickVirtualAxis(joystick,
                               SDL_GAMEPAD_AXIS_LEFTX,
                               static_cast<Sint16>(std::lround(dx * 32767.0f)));
    SDL_SetJoystickVirtualAxis(joystick,
                               SDL_GAMEPAD_AXIS_LEFTY,
                               static_cast<Sint16>(std::lround(dy * 32767.0f)));
  }

  bool VirtualGamepad::handle_touch(const SDL_TouchFingerEvent& event, int width, int height)
  {
    if (!active()) return false;
    Finger finger{event.touchID, event.fingerID};
    float x = event.x * width;
    float y = event.y * height;
    if (event.type == SDL_EVENT_FINGER_DOWN)
    {
      auto control = hit(x, y, width, height);
      if (!control.stick && control.button == SDL_GAMEPAD_BUTTON_INVALID) return false;
      if (control.stick)
      {
        if (stick_held) return true;
        stick_held = true;
        set_stick(x, y, width, height);
      }
      else
      {
        set_button(control.button, true);
      }
      fingers[finger] = control;
      return true;
    }

    auto it = fingers.find(finger);
    if (it == fingers.end()) return false;
    if (event.type == SDL_EVENT_FINGER_MOTION)
    {
      if (it->second.stick)
      {
        set_stick(x, y, width, height);
      }
      else
      {
        auto next = hit(x, y, width, height);
        if (next.stick) next = {};
        if (next.button != it->second.button)
        {
          set_button(it->second.button, false);
          set_button(next.button, true);
          it->second = next;
        }
      }
    }
    else if (event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED)
    {
      if (it->second.stick)
      {
        SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
        SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, 0);
        stick_held = false;
        stick_x = 0.0f;
        stick_y = 0.0f;
      }
      else
      {
        set_button(it->second.button, false);
      }
      fingers.erase(it);
    }
    return true;
  }

  void VirtualGamepad::release_all()
  {
    for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; ++button)
    {
      if (button_holds[button] > 0)
      {
        button_holds[button] = 0;
        if (joystick) SDL_SetJoystickVirtualButton(joystick, button, false);
      }
    }
    if (joystick)
    {
      SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
      SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, 0);
    }
    fingers.clear();
    stick_held = false;
    stick_x = 0.0f;
    stick_y = 0.0f;
  }

  bool VirtualGamepad::consumes_touch_mouse(Uint32 type,
                                            float x,
                                            float y,
                                            int width,
                                            int height)
  {
    if (!active()) return false;
    auto control = hit(x, y, width, height);
    bool over_control = control.stick || control.button != SDL_GAMEPAD_BUTTON_INVALID;
    if (type == SDL_EVENT_MOUSE_BUTTON_DOWN)
    {
      touch_mouse_captured = over_control;
      return touch_mouse_captured;
    }
    bool consumed = touch_mouse_captured;
    if (type == SDL_EVENT_MOUSE_BUTTON_UP) touch_mouse_captured = false;
    return consumed;
  }

  void VirtualGamepad::render(SDL_Renderer* renderer, int width, int height) const
  {
    if (!active()) return;
    auto controls = layout(width, height);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    for (const auto& button : controls.buttons)
      draw_circle(renderer, button.circle, button_holds[button.code] > 0);
    draw_circle(renderer, controls.stick, stick_held);
    draw_circle(renderer,
                {controls.stick.x + stick_x * controls.stick.radius * 0.55f,
                 controls.stick.y + stick_y * controls.stick.radius * 0.55f,
                 controls.stick.radius * 0.46f},
                stick_held);
  }
} // namespace Pixils
