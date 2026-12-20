#include "engine/animation/humanoid.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace omg::animation {
void blend(LocalPose &a, const LocalPose &b, float weight) {
    for (unsigned i = 0; i < a.size(); ++i) {
        a[i].translation = glm::mix(a[i].translation, b[i].translation, weight);
        a[i].scale = glm::mix(a[i].scale, b[i].scale, weight);
        a[i].rotation = glm::normalize(glm::slerp(a[i].rotation, b[i].rotation, weight));
    }
}

MotionGraph::MotionGraph(MotionBank bank, GraphConfig config)
    : bank_(std::move(bank)), config_(config), scratch_(bank_.workspace()) {
    const auto &c = config_;
    if (!(c.fadeSeconds > 0 && c.walk > 0 && c.jog > c.walk && c.sprint > c.jog && c.crouch > 0 && c.swim > 0 &&
          std::isfinite(c.fadeSeconds + c.sprint + c.crouch + c.swim)))
        throw std::invalid_argument("invalid blend space");
}
void MotionGraph::replace(MotionBank next) {
    scratch_.resize(next.workspace());
    bank_ = std::move(next);
    previous_ = output_;
    elapsed_ = 0;
}
BlendPoint MotionGraph::point(State state, float speed) const {
    using enum Action;
    auto single = [&](Action a) { return BlendPoint{a, a, 0, 1.f / bank_.duration(a), 0}; };
    auto pair = [&](Action a, float slow, Action b, float fast, float from, float to) {
        const float t = std::clamp((speed - slow) / (fast - slow), 0.f, 1.f);
        const float stride = std::lerp(slow * bank_.duration(a), fast * bank_.duration(b), t);
        // Both clips share a single clock. Between idle and walk the
        // reduced stride already accounts for the lower travel speed.
        const float frequency = speed == 0 ? 1.f / bank_.duration(a) : speed / stride;
        return BlendPoint{a, b, t, frequency, std::lerp(from, to, t)};
    };
    const auto &c = config_;
    switch (state) {
    case State::standing:
        return single(idle);
    case State::ground:
        if (speed < c.walk)
            return pair(idle, 0, walk, c.walk, .46f, .46f);
        if (speed < c.jog)
            return pair(walk, c.walk, jog, c.jog, .46f, .25f);
        return pair(jog, c.jog, sprint, c.sprint, .25f, .165f);
    case State::crouch:
        return pair(crouchIdle, 0, crouchWalk, c.crouch, .5f, .5f);
    case State::swim:
        return pair(swimIdle, 0, swim, c.swim, 0, 0);
    case State::jump:
        return single(jump);
    case State::fall:
        return single(fall);
    case State::slide:
        return single(slide);
    case State::mantle:
        return single(mantle);
    case State::vault:
        return single(vault);
    case State::dive:
        return single(dive);
    }
    std::unreachable();
}

const LocalPose &MotionGraph::update(State state, float speed, float seconds) {
    if (!(seconds > 0 && speed >= 0 && std::isfinite(speed + seconds)))
        throw std::invalid_argument("invalid animation sample");
    const auto ground = [](State s) { return s == State::ground || s == State::crouch; };
    if (state == State::ground && speed < .05f)
        state = State::standing;
    if (state_ != state) {
        previous_ = output_;
        elapsed_ = state_ ? 0 : config_.fadeSeconds;
        // Start with the stance foot underneath the pelvis regardless
        // of where the idle breathing loop happens to be.
        if (state == State::ground && (state_ == State::standing || (!state_ && speed < config_.walk)))
            phase_ = .22f;
        else if (!(state_ && ground(*state_) && ground(state)))
            phase_ = 0;
        state_ = state;
    }
    const auto p = point(state, speed);
    stance_ = p.stance;
    const bool oneShot =
        state == State::jump || state == State::fall || state == State::mantle || state == State::vault;
    phase_ += p.frequency * seconds;
    phase_ = oneShot ? std::min(1.f, phase_) : phase_ - std::floor(phase_);
    auto pose = bank_.pose(p.weight == 1 ? p.b : p.a, phase_, scratch_);
    if (p.weight > 0 && p.weight < 1)
        blend(pose, bank_.pose(p.b, phase_, scratch_), p.weight);
    elapsed_ += seconds;
    if (elapsed_ < config_.fadeSeconds) {
        // Freeze the last mixed pose so interrupts also crossfade continuously.
        output_ = previous_;
        blend(output_, pose, glm::smoothstep(0.f, config_.fadeSeconds, elapsed_));
    } else
        output_ = pose;
    return output_;
}
} // namespace omg::animation
