#include <pixils/virtual_gamepad.h>

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

namespace
{
  SDL_TouchFingerEvent touch(SDL_EventType type, SDL_FingerID finger, float x, float y)
  {
    SDL_TouchFingerEvent event{};
    event.type = type;
    event.touchID = 1;
    event.fingerID = finger;
    event.x = x;
    event.y = y;
    return event;
  }

  class VirtualGamepadTest : public ::testing::Test
  {
   protected:
    void SetUp() override { ASSERT_TRUE(SDL_Init(SDL_INIT_GAMEPAD)) << SDL_GetError(); }

    void TearDown() override { SDL_Quit(); }
  };
} // namespace

TEST_F(VirtualGamepadTest, attaches_a_standard_gamepad_and_releases_button_on_touch_up)
{
  SDL_JoystickID id = 0;
  {
    Pixils::VirtualGamepad overlay;
    overlay.configure({true, false}, false);
    id = overlay.id();
    ASSERT_TRUE(SDL_IsGamepad(id));
    SDL_Gamepad* gamepad = SDL_OpenGamepad(id);
    ASSERT_NE(gamepad, nullptr);

    EXPECT_FALSE(
      overlay.handle_touch(touch(SDL_EVENT_FINGER_DOWN, 1, 0.5f, 0.5f), 1000, 600));
    EXPECT_TRUE(
      overlay.handle_touch(touch(SDL_EVENT_FINGER_DOWN, 1, 0.82f, 0.94f), 1000, 600));
    SDL_UpdateJoysticks();
    EXPECT_TRUE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH));
    bool saw_gamepad_event = false;
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
      if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.which == id &&
          event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH)
        saw_gamepad_event = true;
    }
    EXPECT_TRUE(saw_gamepad_event);

    EXPECT_TRUE(overlay.handle_touch(touch(SDL_EVENT_FINGER_UP, 1, 0.5f, 0.5f), 1000, 600));
    SDL_UpdateJoysticks();
    EXPECT_FALSE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH));
    SDL_CloseGamepad(gamepad);
  }
  EXPECT_FALSE(SDL_IsJoystickVirtual(id));
}

TEST_F(VirtualGamepadTest, multiple_fingers_hold_one_button_until_both_release)
{
  Pixils::VirtualGamepad overlay;
  overlay.configure({true, false}, false);
  SDL_Gamepad* gamepad = SDL_OpenGamepad(overlay.id());
  ASSERT_NE(gamepad, nullptr);

  overlay.handle_touch(touch(SDL_EVENT_FINGER_DOWN, 1, 0.82f, 0.94f), 1000, 600);
  overlay.handle_touch(touch(SDL_EVENT_FINGER_DOWN, 2, 0.82f, 0.94f), 1000, 600);
  overlay.handle_touch(touch(SDL_EVENT_FINGER_UP, 1, 0.82f, 0.94f), 1000, 600);
  SDL_UpdateJoysticks();
  EXPECT_TRUE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH));

  overlay.handle_touch(touch(SDL_EVENT_FINGER_CANCELED, 2, 0.82f, 0.94f), 1000, 600);
  SDL_UpdateJoysticks();
  EXPECT_FALSE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH));
  SDL_CloseGamepad(gamepad);
}

TEST_F(VirtualGamepadTest, dragging_between_dpad_buttons_changes_sdl_button_state)
{
  Pixils::VirtualGamepad overlay;
  overlay.configure({true, false}, false);
  SDL_Gamepad* gamepad = SDL_OpenGamepad(overlay.id());
  ASSERT_NE(gamepad, nullptr);

  overlay.handle_touch(touch(SDL_EVENT_FINGER_DOWN, 1, 0.113f, 0.828f), 1000, 600);
  SDL_UpdateJoysticks();
  EXPECT_TRUE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT));

  overlay.handle_touch(touch(SDL_EVENT_FINGER_MOTION, 1, 0.247f, 0.828f), 1000, 600);
  SDL_UpdateJoysticks();
  EXPECT_FALSE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT));
  EXPECT_TRUE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT));
  SDL_CloseGamepad(gamepad);
}

TEST_F(VirtualGamepadTest, stick_motion_and_focus_release_return_controls_to_neutral)
{
  Pixils::VirtualGamepad overlay;
  overlay.configure({true, false}, false);
  SDL_Gamepad* gamepad = SDL_OpenGamepad(overlay.id());
  ASSERT_NE(gamepad, nullptr);

  overlay.handle_touch(touch(SDL_EVENT_FINGER_DOWN, 1, 0.18f, 0.495f), 1000, 600);
  overlay.handle_touch(touch(SDL_EVENT_FINGER_MOTION, 1, 0.23f, 0.495f), 1000, 600);
  overlay.handle_touch(touch(SDL_EVENT_FINGER_DOWN, 2, 0.82f, 0.94f), 1000, 600);
  SDL_UpdateJoysticks();
  EXPECT_GT(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX), 0);
  EXPECT_TRUE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH));

  overlay.release_all();
  SDL_UpdateJoysticks();
  EXPECT_EQ(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX), 0);
  EXPECT_FALSE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH));
  SDL_CloseGamepad(gamepad);
}

TEST_F(VirtualGamepadTest, captured_touch_mouse_sequence_does_not_reach_application)
{
  Pixils::VirtualGamepad overlay;
  overlay.configure({true, false}, false);
  EXPECT_TRUE(
    overlay.consumes_touch_mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 820, 564, 1000, 600));
  EXPECT_TRUE(overlay.consumes_touch_mouse(SDL_EVENT_MOUSE_MOTION, 500, 300, 1000, 600));
  EXPECT_TRUE(overlay.consumes_touch_mouse(SDL_EVENT_MOUSE_BUTTON_UP, 500, 300, 1000, 600));
  EXPECT_FALSE(overlay.consumes_touch_mouse(SDL_EVENT_MOUSE_MOTION, 500, 300, 1000, 600));

  EXPECT_FALSE(
    overlay.consumes_touch_mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 500, 300, 1000, 600));
  EXPECT_FALSE(overlay.consumes_touch_mouse(SDL_EVENT_MOUSE_MOTION, 820, 564, 1000, 600));
  EXPECT_FALSE(overlay.consumes_touch_mouse(SDL_EVENT_MOUSE_BUTTON_UP, 820, 564, 1000, 600));
}

TEST_F(VirtualGamepadTest, controller_policy_suppresses_and_restores_requested_overlay)
{
  Pixils::VirtualGamepad overlay;
  EXPECT_FALSE(overlay.active());
  overlay.configure({false, true}, false);
  EXPECT_FALSE(overlay.active());

  overlay.configure({true, true}, true);
  EXPECT_FALSE(overlay.active());
  overlay.configure({true, true}, false);
  ASSERT_TRUE(overlay.active());
  SDL_JoystickID first_id = overlay.id();
  EXPECT_TRUE(SDL_IsJoystickVirtual(first_id));

  overlay.configure({true, false}, true);
  EXPECT_EQ(overlay.id(), first_id);
  overlay.configure({true, true}, true);
  EXPECT_FALSE(overlay.active());
  EXPECT_FALSE(SDL_IsJoystickVirtual(first_id));

  overlay.configure({false, true}, false);
  EXPECT_FALSE(overlay.active());
  overlay.configure({true, true}, false);
  EXPECT_TRUE(overlay.active());
}

TEST_F(VirtualGamepadTest, disabling_releases_held_controls_and_touch_capture)
{
  Pixils::VirtualGamepad overlay;
  overlay.configure({true, false}, false);
  SDL_Gamepad* gamepad = SDL_OpenGamepad(overlay.id());
  ASSERT_NE(gamepad, nullptr);
  overlay.handle_touch(touch(SDL_EVENT_FINGER_DOWN, 1, 0.82f, 0.94f), 1000, 600);
  SDL_UpdateJoysticks();
  ASSERT_TRUE(SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH));
  SDL_Event event;
  while (SDL_PollEvent(&event))
  {
  }
  EXPECT_TRUE(
    overlay.consumes_touch_mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 820, 564, 1000, 600));

  SDL_JoystickID id = overlay.id();
  overlay.configure({false, false}, false);
  EXPECT_FALSE(overlay.active());
  EXPECT_FALSE(SDL_IsJoystickVirtual(id));
  bool released_button = false;
  while (SDL_PollEvent(&event))
  {
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_UP && event.gbutton.which == id &&
        event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH)
      released_button = true;
  }
  EXPECT_TRUE(released_button);
  EXPECT_FALSE(overlay.handle_touch(touch(SDL_EVENT_FINGER_UP, 1, 0.82f, 0.94f), 1000, 600));
  EXPECT_FALSE(overlay.consumes_touch_mouse(SDL_EVENT_MOUSE_BUTTON_UP, 820, 564, 1000, 600));
  overlay.configure({true, false}, false);
  EXPECT_TRUE(overlay.active());
  EXPECT_FALSE(overlay.handle_touch(touch(SDL_EVENT_FINGER_UP, 1, 0.82f, 0.94f), 1000, 600));
  SDL_CloseGamepad(gamepad);
}
