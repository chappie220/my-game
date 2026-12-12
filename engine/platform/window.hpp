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
    explicit Window(int width = 960, int height = 640, bool resizable = true, bool headless = false);
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;
    SDL_Window *native() const { return window_.get(); }
    std::vector<WindowEvent> poll();
    Controls controls() const;
    const InputState &input() const noexcept { return input_; }
    InputMapping &mapping() noexcept { return mapping_; }
    bool headless() const noexcept { return headless_; }
    bool minimized() const {
        return headless_ ? suspended_ : (SDL_GetWindowFlags(native()) & SDL_WINDOW_MINIMIZED) != 0;
    }
    std::pair<int, int> pixels() const;

  private:
    void selectGamepad(SDL_JoystickID id);
    using Gamepad = std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)>;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{nullptr, SDL_DestroyWindow};
    Gamepad pad_{nullptr, SDL_CloseGamepad};
    InputState input_;
    InputMapping mapping_;
    bool headless_{}, suspended_{};
};
} // namespace omg
