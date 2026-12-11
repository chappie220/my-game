#pragma once
#include "engine/platform/window.hpp"
#include <chrono>

namespace omg {
// Desktop integration probe. Only advances after the window system acknowledges
// each request.
class WindowCheck {
  public:
    void update(Window &window, unsigned frames);
    void observe(WindowEvent event);
    bool complete() const { return stage_ == Stage::closed; }

  private:
    enum class Stage {
        initial,
        pressing,
        releasing,
        resizing,
        minimizing,
        minimized,
        restoring,
        presented,
        closing,
        closed
    };
    Stage stage_{Stage::initial};
    unsigned restoredFrame_{};
    bool resized_{};
    std::chrono::steady_clock::time_point start_{std::chrono::steady_clock::now()};
};
} // namespace omg
