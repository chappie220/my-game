#pragma once

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg {
struct FrameTiming {
    double elapsed;
    double fixedDelta;
    unsigned fixedSteps;
    double alpha;
    double variableDelta;
    double simulationTime;
    double realTime;
    double droppedTime;
};

class FrameClock {
public:
    explicit FrameClock(double step = 1.0 / 60.0, unsigned maxSteps = 8) : step_(step), maxSteps_(maxSteps) {
        if (!std::isfinite(step_) || step_ <= 0 || maxSteps_ == 0 ||
            !std::isfinite(step_ * (1.0 + maxSteps_))) {
            throw std::invalid_argument("invalid simulation clock settings");
        }
    }

    void setPaused(bool paused) noexcept { paused_ = paused; }
    bool paused() const noexcept { return paused_; }
    void setTimeScale(double scale) {
        if (!std::isfinite(scale) || scale < 0)
            throw std::invalid_argument("invalid time scale");
        scale_ = scale;
    }

    FrameTiming advance(double elapsed, bool suspended = false) {
        if (!std::isfinite(elapsed) || elapsed < 0) {
            throw std::invalid_argument("invalid elapsed time");
        }
        // Limit catch-up after debugger pauses or window suspension.
        const double scaled = paused_ || suspended ? 0.0 : elapsed * scale_;
        if (!std::isfinite(scaled) || !std::isfinite(realTime_ + elapsed))
            throw std::overflow_error("clock time overflow");
        const double accepted = std::min(scaled, step_ * maxSteps_);
        realTime_ += elapsed;
        accumulator_ += accepted;
        const auto count =
            static_cast<unsigned>(std::min<double>(std::floor(accumulator_ / step_), maxSteps_));
        accumulator_ = std::max(0.0, accumulator_ - count * step_);
        simulationTime_ += count * step_;
        return {elapsed, step_, count, std::min(accumulator_ / step_, 1.0),
                accepted, simulationTime_, realTime_, scaled - accepted};
    }

private:
    double step_;
    unsigned maxSteps_;
    double accumulator_{}, realTime_{}, simulationTime_{};
    double scale_{1.0};
    bool paused_{};
};
} // namespace omg
