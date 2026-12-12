#include "game/runtime/window_check.hpp"
#include <stdexcept>

namespace omg {
namespace {
void pushWindowEvent(SDL_Window *window, SDL_EventType type) {
    SDL_Event event{};
    event.type = type;
    event.window.windowID = SDL_GetWindowID(window);
    if (!SDL_PushEvent(&event))
        throw std::runtime_error(SDL_GetError());
}
} // namespace
void WindowCheck::observe(WindowEvent event) {
    if (stage_ == Stage::resizing && event == WindowEvent::resize)
        resized_ = true;
    if (stage_ == Stage::minimizing && event == WindowEvent::minimize)
        stage_ = Stage::minimized;
    if (stage_ == Stage::restoring && event == WindowEvent::restore)
        stage_ = Stage::presented;
    if (stage_ == Stage::closing && event == WindowEvent::close)
        stage_ = Stage::closed;
}
void WindowCheck::update(Window &window, unsigned frames) {
    if (std::chrono::steady_clock::now() - start_ > std::chrono::seconds(15))
        throw std::runtime_error("Window lifecycle check timed out at stage " +
                                 std::to_string(int(stage_)));
    auto *handle = window.native();
    if (stage_ == Stage::initial && frames >= 2) {
        pushWindowEvent(handle, SDL_EVENT_WINDOW_FOCUS_GAINED);
        SDL_Event key{};
        key.type = SDL_EVENT_KEY_DOWN;
        key.key.windowID = SDL_GetWindowID(handle);
        key.key.scancode = SDL_SCANCODE_W;
        if (!SDL_PushEvent(&key))
            throw std::runtime_error(SDL_GetError());
        stage_ = Stage::pressing;
    } else if (stage_ == Stage::pressing) {
        if (!window.input().button(Key::w).pressed || window.controls().forward != 1)
            throw std::runtime_error("Mapped forward action was not observed");
        pushWindowEvent(handle, SDL_EVENT_WINDOW_FOCUS_LOST);
        stage_ = Stage::releasing;
    } else if (stage_ == Stage::releasing) {
        if (!window.input().button(Key::w).released || window.controls().forward != 0)
            throw std::runtime_error("Focus loss did not release forward");
        pushWindowEvent(handle, SDL_EVENT_WINDOW_FOCUS_GAINED);
        stage_ = Stage::resizing;
        if (!SDL_SetWindowSize(handle, 720, 480))
            throw std::runtime_error(SDL_GetError());
    } else if (stage_ == Stage::resizing && resized_) {
        int w{}, h{};
        SDL_GetWindowSize(handle, &w, &h);
        if (w == 720 && h == 480) {
            stage_ = Stage::minimizing;
            // The dummy driver resizes but has no window manager. Feed the
            // normal suspend/resume events through SDL for offscreen tests.
            if (window.headless())
                pushWindowEvent(handle, SDL_EVENT_WINDOW_MINIMIZED);
            else if (!SDL_MinimizeWindow(handle))
                throw std::runtime_error(SDL_GetError());
        }
    } else if (stage_ == Stage::minimized) {
        stage_ = Stage::restoring;
        restoredFrame_ = frames;
        if (window.headless())
            pushWindowEvent(handle, SDL_EVENT_WINDOW_RESTORED);
        else if (!SDL_RestoreWindow(handle))
            throw std::runtime_error(SDL_GetError());
    } else if (stage_ == Stage::presented && frames >= restoredFrame_ + 3) {
        SDL_Event close{};
        close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        close.window.windowID = SDL_GetWindowID(handle);
        if (!SDL_PushEvent(&close))
            throw std::runtime_error(SDL_GetError());
        stage_ = Stage::closing;
    }
}
} // namespace omg
