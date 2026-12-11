#pragma once
#include "engine/core/events.hpp"
#include "engine/input/input.hpp"
#include <SDL3/SDL.h>
#include <memory>
#include <utility>
#include <vector>

namespace omg {
struct Controls {
    float sideways{};
    float forward{};
    float drag{};
};
class Window {
  public:
    Window();
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;
    SDL_Window *native() const { return window_.get(); }
    std::vector<WindowEvent> poll();
    Controls controls() const;
    const InputState &input() const noexcept { return input_; }
    InputMapping &mapping() noexcept { return mapping_; }
    bool minimized() const { return SDL_GetWindowFlags(native()) & SDL_WINDOW_MINIMIZED; }
    std::pair<int, int> pixels() const;

  private:
    void selectGamepad(SDL_JoystickID id);
    using Gamepad = std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)>;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{nullptr, SDL_DestroyWindow};
    Gamepad pad_{nullptr, SDL_CloseGamepad};
    InputState input_;
    InputMapping mapping_;
};
} // namespace omg
