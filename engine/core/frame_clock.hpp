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
};

class FrameClock {
public:
    explicit FrameClock(double step = 1.0 / 60.0, unsigned maxSteps = 8) : step_(step), maxSteps_(maxSteps) {
        if (!std::isfinite(step_) || step_ <= 0 || maxSteps_ == 0 ||
            !std::isfinite(step_ * (1.0 + maxSteps_))) {
            throw std::invalid_argument("invalid simulation clock settings");
        }
    }

    FrameTiming advance(double elapsed) {
        if (!std::isfinite(elapsed) || elapsed < 0) {
            throw std::invalid_argument("invalid elapsed time");
        }
        // Limit catch-up after debugger pauses or window suspension.
        accumulator_ += std::min(elapsed, step_ * maxSteps_);
        const auto count =
            static_cast<unsigned>(std::min<double>(std::floor(accumulator_ / step_), maxSteps_));
        accumulator_ = std::max(0.0, accumulator_ - count * step_);
        return {elapsed, step_, count, std::min(accumulator_ / step_, 1.0)};
    }

private:
    double step_;
    unsigned maxSteps_;
    double accumulator_{};
};
} // namespace omg
