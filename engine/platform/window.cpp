#include "engine/platform/window.hpp"
#include "engine/core/event_queue.hpp"
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>

namespace omg {
Window::Window(int width, int height, bool resizable, bool headless) : headless_(headless) {
    mapping_.bind("sideways", {{Button{Key::d}}, {Button{Key::a}, -1}, {PadAxis::leftX}});
    mapping_.bind("forward", {{Button{Key::w}}, {Button{Key::s}, -1}, {PadAxis::leftY, -1}});
    mapping_.bind("close", {{Button{Key::escape}}});
    mapping_.bind("toggleScene", {{Button{Key::tab}}});
    // An in-process SDL event target gives tests a real resize/input queue
    // without opening a display connection or sampling the player's devices.
    if (headless && !SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE))
        throw std::runtime_error("Cannot select SDL dummy driver");
    const bool initialized = SDL_Init(headless ? SDL_INIT_VIDEO : SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
    if (headless)
        SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
    if (!initialized)
        throw std::runtime_error(std::string("SDL_Init: ") + SDL_GetError());
    if (headless && (!SDL_GetCurrentVideoDriver() ||
                     std::string_view(SDL_GetCurrentVideoDriver()) != "dummy")) {
        SDL_Quit();
        throw std::runtime_error("Refusing a real video driver during a headless run");
    }
    SDL_WindowFlags flags = headless ? 0 : SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifndef OMG_DX12
    if (!headless) flags |= SDL_WINDOW_VULKAN;
#endif
    if (resizable) flags |= SDL_WINDOW_RESIZABLE;
    window_.reset(SDL_CreateWindow("Oh My Game", width, height, flags));
    if (!window_) {
        std::string error = SDL_GetError();
        SDL_Quit();
        throw std::runtime_error("SDL_CreateWindow: " + error);
    }
    input_.setFocus(SDL_GetWindowFlags(native()) & SDL_WINDOW_INPUT_FOCUS);
}
Window::~Window() {
    pad_.reset();
    window_.reset();
    SDL_Quit();
}
std::pair<int, int> Window::pixels() const {
    int width{}, height{};
    if (!SDL_GetWindowSizeInPixels(native(), &width, &height))
        throw std::runtime_error(SDL_GetError());
    return {width, height};
}
void Window::selectGamepad(SDL_JoystickID id) {
    // Tests may enable the gamepad subsystem for SDL's virtual joystick.
    // Ignore connected hardware both on initial discovery and on fallback.
    if (headless_ && !SDL_IsJoystickVirtual(id))
        return;
    pad_.reset(SDL_OpenGamepad(id));
    if (pad_)
        input_.setGamepad(id);
}

std::vector<WindowEvent> Window::poll() {
    static_assert(int(PadButton::misc6) == SDL_GAMEPAD_BUTTON_MISC6);
    static_assert(int(PadAxis::rightTrigger) == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    EventQueue<WindowEvent> events;
    input_.beginFrame();
    const auto button = [&](Button source, bool down) {
        const bool wasDown = input_.button(source).down;
        input_.apply(ButtonEvent{source, down});
        if (wasDown || !input_.button(source).down)
            return;
        if (mapping_.matches("close", source))
            events.push(WindowEvent::close);
        if (mapping_.matches("toggleScene", source))
            events.push(WindowEvent::toggleScene);
    };
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (auto *target = SDL_GetWindowFromEvent(&event); target && target != native())
            continue;
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            events.push(WindowEvent::close);
            break;
        case SDL_EVENT_WINDOW_RESTORED:
            suspended_ = false;
            events.push(WindowEvent::restore);
            break;
        case SDL_EVENT_WINDOW_MINIMIZED:
            suspended_ = true;
            events.push(WindowEvent::minimize);
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            events.push(WindowEvent::resize);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_WINDOW_FOCUS_GAINED: {
            const bool focused = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
            input_.setFocus(focused);
            events.push(focused ? WindowEvent::focusGained : WindowEvent::focusLost);
            break;
        }
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_KEY_DOWN:
            if (!event.key.repeat && event.key.scancode > SDL_SCANCODE_UNKNOWN &&
                event.key.scancode < SDL_SCANCODE_COUNT)
                button(Key(event.key.scancode), event.type == SDL_EVENT_KEY_DOWN);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            input_.apply(MotionEvent{event.button.x, event.button.y, 0, 0, false});
            button(MouseButton(event.button.button), event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            break;
        case SDL_EVENT_MOUSE_MOTION:
            input_.apply(MotionEvent{event.motion.x, event.motion.y, event.motion.xrel,
                                     event.motion.yrel,
                                     bool(event.motion.state & SDL_BUTTON_LMASK)});
            break;
        case SDL_EVENT_MOUSE_WHEEL: {
            const float sign = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
            input_.apply(WheelEvent{sign * event.wheel.x, sign * event.wheel.y});
            break;
        }
        case SDL_EVENT_GAMEPAD_ADDED:
            if (!pad_)
                selectGamepad(event.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (input_.gamepad() == event.gdevice.which) {
                pad_.reset();
                input_.setGamepad({});
                int count{};
                std::unique_ptr<SDL_JoystickID, decltype(&SDL_free)> ids(SDL_GetGamepads(&count),
                                                                         SDL_free);
                for (int i = 0; ids && !pad_ && i < count; ++i)
                    if (ids.get()[i] != event.gdevice.which)
                        selectGamepad(ids.get()[i]);
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            if (input_.gamepad() == event.gbutton.which)
                button(PadButton(event.gbutton.button),
                       event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (input_.gamepad() == event.gaxis.which) {
                const auto raw = event.gaxis.value;
                input_.apply(
                    AxisEvent{PadAxis(event.gaxis.axis), raw / (raw < 0 ? 32768.f : 32767.f)});
            }
            break;
        default:
            break;
        }
    }
    return events.drain();
}
Controls Window::controls() const {
    return {mapping_.value("sideways", input_), mapping_.value("forward", input_), input_.dragX()};
}
} // namespace omg
