#include "engine/platform/window.hpp"
#include "engine/core/event_queue.hpp"
#include <cmath>
#include <stdexcept>
#include <string>

namespace omg {
Window::Window() {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
        throw std::runtime_error(std::string("SDL_Init: ") + SDL_GetError());
    window_.reset(
        SDL_CreateWindow("Oh My Game", 960, 640,
                         SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY));
    if (!window_) {
        std::string error = SDL_GetError();
        SDL_Quit();
        throw std::runtime_error("SDL_CreateWindow: " + error);
    }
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
std::vector<WindowEvent> Window::poll() {
    EventQueue<WindowEvent> events;
    drag_ = 0;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            events.push(WindowEvent::close);
            break;
        case SDL_EVENT_WINDOW_RESTORED:
            events.push(WindowEvent::restore);
            break;
        case SDL_EVENT_WINDOW_MINIMIZED:
            events.push(WindowEvent::minimize);
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            events.push(WindowEvent::resize);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            keys_.fill(false);
            break;
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_KEY_DOWN:
            if (event.key.scancode > SDL_SCANCODE_UNKNOWN && event.key.scancode < SDL_SCANCODE_COUNT)
                keys_[event.key.scancode] = event.type == SDL_EVENT_KEY_DOWN;
            if (event.type == SDL_EVENT_KEY_UP)
                break;
            if (event.key.key == SDLK_ESCAPE)
                events.push(WindowEvent::close);
            if (event.key.key == SDLK_TAB && !event.key.repeat)
                events.push(WindowEvent::toggleScene);
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (event.motion.state & SDL_BUTTON_LMASK)
                drag_ += event.motion.xrel;
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (!pad_)
                pad_.reset(SDL_OpenGamepad(event.gdevice.which));
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (pad_ && SDL_GetGamepadID(pad_.get()) == event.gdevice.which)
                pad_.reset();
            break;
        default:
            break;
        }
    }
    return events.drain();
}
Controls Window::controls() const {
    auto axis = [this](SDL_GamepadAxis channel) {
        float value = pad_ ? SDL_GetGamepadAxis(pad_.get(), channel) / 32768.f : 0.f;
        return std::abs(value) > .18f ? value : 0.f;
    };
    return {keys_[SDL_SCANCODE_D] - keys_[SDL_SCANCODE_A] + axis(SDL_GAMEPAD_AXIS_LEFTX),
            keys_[SDL_SCANCODE_W] - keys_[SDL_SCANCODE_S] - axis(SDL_GAMEPAD_AXIS_LEFTY), drag_};
}
} // namespace omg
