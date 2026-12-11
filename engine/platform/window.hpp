#pragma once
#include <SDL3/SDL.h>
#include <array>
#include <memory>
#include <utility>
#include <vector>

namespace omg {
enum class WindowEvent { close, resize, minimize, restore, toggleScene };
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
    std::pair<int, int> pixels() const;

  private:
    using Gamepad = std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)>;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{nullptr, SDL_DestroyWindow};
    Gamepad pad_{nullptr, SDL_CloseGamepad};
    std::array<bool, SDL_SCANCODE_COUNT> keys_{};
    float drag_{};
};
} // namespace omg
