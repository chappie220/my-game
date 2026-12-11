#pragma once

#include "engine/core/frame_clock.hpp"
#include <chrono>
#include <thread>

namespace omg {
// Hooks and the application are used on the window thread. Shutdown must also
// release partially initialized services when initialize or startup throws.
enum class FrameAction { render, suspend, quit };
class ApplicationHooks {
public:
  virtual ~ApplicationHooks() = default;
  virtual void initialize() = 0;
  virtual void startup() = 0;
  virtual FrameAction poll() = 0;
  virtual void update(const FrameTiming &timing) = 0;
  virtual void render() = 0;
  virtual void shutdown() noexcept = 0;
};

class Application {
public:
  using Clock = std::chrono::steady_clock;
  explicit Application(ApplicationHooks &hooks) : hooks_(hooks) {}
  Application(const Application &) = delete;
  Application &operator=(const Application &) = delete;
  FrameClock &time() { return time_; }
  void setFrameLimit(unsigned fps) {
    // Integer nanoseconds keep even an unrestricted unsigned input
    // representable.
    framePeriod_ = std::chrono::nanoseconds(fps ? 1'000'000'000 / fps : 0);
  }
  void run() {
    if (state_ != State::fresh)
      throw std::logic_error("application can only run once");
    state_ = State::initializing;
    try {
      hooks_.initialize();
      if (!stopRequested_)
        hooks_.startup();
      state_ = State::running;
      loop();
    } catch (...) {
      finish();
      throw;
    }
    finish();
  }
  void shutdown() noexcept {
    if (state_ != State::fresh)
      stopRequested_ = true;
  }

private:
  enum class State { fresh, initializing, running, stopped };
  void finish() noexcept {
    state_ = State::stopped;
    hooks_.shutdown();
  }
  void loop() {
    auto last = Clock::now();
    bool suspended = false;
    while (!stopRequested_) {
      const auto start = Clock::now();
      const auto action = hooks_.poll();
      if (stopRequested_ || action == FrameAction::quit)
        break;
      const double delta = std::chrono::duration<double>(start - last).count();
      last = start;
      const bool hidden = action == FrameAction::suspend;
      const auto timing = time_.advance(delta, hidden || suspended);
      suspended = hidden;
      if (hidden) {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        continue;
      }
      hooks_.update(timing);
      if (stopRequested_)
        break;
      hooks_.render();
      if (framePeriod_.count())
        std::this_thread::sleep_until(start + framePeriod_);
    }
  }
  ApplicationHooks &hooks_;
  State state_{State::fresh};
  bool stopRequested_{};
  FrameClock time_;
  std::chrono::nanoseconds framePeriod_{};
};
} // namespace omg
