#include "engine/platform/window.hpp"
#include <algorithm>
#include <gtest/gtest.h>

TEST(Platform, KeyboardMouseFocusAndGamepadLifecycle) {
    // SDL's hardware focus and these injected focus events are independent.
    ASSERT_TRUE(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"));
    omg::Window window(960, 640, true, true);
    ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
    ASSERT_EQ(SDL_WasInit(SDL_INIT_GAMEPAD), 0u);
    ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_GAMEPAD)) << SDL_GetError();
    window.poll();
    ASSERT_FALSE(window.input().gamepad().has_value());
    SDL_Event focus{};
    focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    ASSERT_TRUE(SDL_PushEvent(&focus));
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.scancode = SDL_SCANCODE_W;
    key.key.key = SDLK_W;
    ASSERT_TRUE(SDL_PushEvent(&key));
    SDL_Event mouse{};
    mouse.type = SDL_EVENT_MOUSE_MOTION;
    mouse.motion.state = SDL_BUTTON_LMASK;
    mouse.motion.xrel = 18;
    ASSERT_TRUE(SDL_PushEvent(&mouse));
    window.poll();
    EXPECT_FLOAT_EQ(window.controls().forward, 1);
    EXPECT_FLOAT_EQ(window.controls().drag, 18);
    focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    ASSERT_TRUE(SDL_PushEvent(&focus));
    window.poll();
    EXPECT_FLOAT_EQ(window.controls().forward, 0);
    EXPECT_FLOAT_EQ(window.controls().drag, 0);
    focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    ASSERT_TRUE(SDL_PushEvent(&focus));
    window.poll();

    SDL_VirtualJoystickDesc desc{};
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "OMG test controller";
    const auto id = SDL_AttachVirtualJoystick(&desc);
    ASSERT_NE(id, 0u) << SDL_GetError();
    ASSERT_TRUE(SDL_IsJoystickVirtual(id));
    window.poll();
    EXPECT_EQ(window.input().gamepad(), id);
    auto *stick = SDL_OpenJoystick(id);
    ASSERT_NE(stick, nullptr);
    ASSERT_TRUE(SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTX, 16384));
    SDL_UpdateJoysticks();
    window.poll();
    EXPECT_NEAR(window.controls().sideways, .5f, .01f);
    ASSERT_TRUE(SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_SOUTH, true));
    SDL_UpdateJoysticks();
    window.poll();
    EXPECT_TRUE(window.input().button(omg::PadButton::south).pressed);
    SDL_CloseJoystick(stick);
    ASSERT_TRUE(SDL_DetachVirtualJoystick(id));
    window.poll();
    EXPECT_FLOAT_EQ(window.controls().sideways, 0);
    EXPECT_TRUE(window.input().button(omg::PadButton::south).released);
    EXPECT_FALSE(window.input().gamepad().has_value());
    const auto replacement = SDL_AttachVirtualJoystick(&desc);
    ASSERT_NE(replacement, 0u) << SDL_GetError();
    window.poll();
    EXPECT_EQ(window.input().gamepad(), replacement);
    EXPECT_FALSE(window.input().button(omg::PadButton::south).down);
    ASSERT_TRUE(SDL_DetachVirtualJoystick(replacement));
    window.poll();
}
