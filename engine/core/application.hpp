#pragma once

#include "engine/core/event_dispatcher.hpp"
#include "engine/core/events.hpp"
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
    EventDispatcher<ApplicationEvent> &events() { return events_; }
    EventDispatcher<RuntimeEvent> &runtimeEvents() { return runtimeEvents_; }
    void run() {
        if (state_ != State::fresh)
            throw std::logic_error("application can only run once");
        state_ = State::initializing;
        std::exception_ptr error;
        try {
            hooks_.initialize();
            publish(events_, ApplicationEvent::initialized);
            if (!stopRequested_) {
                hooks_.startup();
                publish(events_, ApplicationEvent::started);
            }
            state_ = State::running;
            loop();
        } catch (...) {
            error = std::current_exception();
        }
        try {
            publish(events_, ApplicationEvent::stopping);
        } catch (...) {
            if (!error)
                error = std::current_exception();
        }
        finish();
        if (error)
            std::rethrow_exception(error);
    }
    void shutdown() noexcept {
        if (state_ != State::fresh)
            stopRequested_ = true;
    }

  private:
    enum class State { fresh, initializing, running, stopped };
    template <class E> static void publish(EventDispatcher<E> &channel, E event) {
        if (channel.observed()) {
            channel.post(event);
            channel.dispatch();
        }
    }
    void finish() noexcept {
        state_ = State::stopped;
        hooks_.shutdown();
    }
    void loop() {
        auto last = Clock::now();
        bool suspended = false;
        bool wasPaused = false;
        while (!stopRequested_) {
            const auto start = Clock::now();
            const auto action = hooks_.poll();
            if (stopRequested_ || action == FrameAction::quit)
                break;
            const double delta = std::chrono::duration<double>(start - last).count();
            last = start;
            const bool hidden = action == FrameAction::suspend;
            const bool paused = hidden || time_.paused();
            if (paused != wasPaused) {
                publish(runtimeEvents_, paused ? RuntimeEvent::paused : RuntimeEvent::resumed);
                wasPaused = paused;
                if (stopRequested_)
                    break;
            }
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
    EventDispatcher<ApplicationEvent> events_;
    EventDispatcher<RuntimeEvent> runtimeEvents_;
    std::chrono::nanoseconds framePeriod_{};
};
} // namespace omg
