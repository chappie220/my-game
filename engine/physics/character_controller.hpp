#pragma once

#include "engine/physics/static_stream.hpp"

namespace omg::physics {
namespace character_detail {
struct Update;
}
enum class Stance { standing, crouching };
enum class Support { grounded, tooSteep, airborne };
enum class StanceChange { unchanged, changed, blockedByCeiling };
enum class CharacterStepStatus { advanced, waitingForCoverage, trapped, sweepExhausted, pushCapacity };

struct CharacterConfig {
    float radius = .26f, standingHeight = 1.80f, crouchingHeight = 1.15f;
    float maxSlopeDegrees = 45, stepHeight = .28f, stepDownHeight = .28f;
    float skin = .001f, maxRecovery = .12f, fixedDelta = 1.f / 60;
};
struct CharacterInput {
    glm::vec3 velocity{}; // desired world velocity in m/s, projected onto the horizon
    Stance stance = Stance::standing;
    float jumpSpeed{}; // positive takeoff request, consumed on grounded ticks
    float yaw{};       // radians around local up this tick
};
struct CharacterPose {
    glm::dvec3 foot{};
    glm::vec3 up{0, 0, 1}, forward{1, 0, 0};
    Stance stance = Stance::standing;
};
CharacterPose interpolate(const CharacterPose &, const CharacterPose &, double alpha);
struct CharacterResult {
    CharacterStepStatus status;
    StanceChange stanceChange;
};
class CharacterController {
  public:
    explicit CharacterController(CharacterPose initial, CharacterConfig config = {});
    [[nodiscard]] CharacterResult step(const rigid::StaticView &, const rigid::Gravity &, CharacterInput);
    CharacterPose sample(double alpha) const;
    const CharacterPose &current() const { return current_; }
    const CharacterPose &previous() const { return previous_; }
    glm::vec3 velocity() const { return velocity_; }
    Support support() const { return support_; }

  private:
    friend class CharacterLocomotion;
    friend class CharacterCoupling;
    void transfer(const rigid::LocalGrid &, bool entering);
    void carry(glm::dvec3 foot, glm::quat turn, glm::vec3 previousPointVelocity);
    void inherit(const CharacterPose &previous, glm::vec3 pointVelocity);
    void freeze() { previous_ = current_; }
    void publish(const character_detail::Update &);
    CharacterConfig config_;
    float slopeCos_;
    CharacterPose previous_, current_;
    glm::vec3 velocity_{};
    Support support_ = Support::airborne;
};
} // namespace omg::physics
