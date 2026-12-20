#pragma once

#include "engine/physics/character_controller.hpp"
#include <functional>

namespace omg::physics {
enum class LocomotionState { Grounded, Sliding, Airborne, Mantle, Vault, Wading, Swimming, Underwater };
enum class Gait { Walk, Jog, Sprint, Crouch };
enum class Action { none, jumped, buffered, rejected, started, progressing, completed, aborted };
enum class ClimbRejection {
    wrongState, noLedge, oblique, tooHigh, tooThick, steepTop, blockedCeiling, noLanding,
    targetChanged, pathBlocked, noProgress
};

struct Dry {};
struct Submerged {
    std::uint64_t waterId;
    glm::dvec3 surface;
    glm::vec3 normal;
    float depth, immersion; // metres along up, fraction of body height
    glm::vec3 flow;
    float density;
};
struct Pending {};
using WaterResult = std::variant<Dry, Submerged, Pending>;
using WaterQuery = std::function<WaterResult(glm::dvec3, glm::vec3, std::uint64_t)>;
using FrictionQuery = std::function<float(glm::dvec3, glm::vec3, std::uint64_t)>;
struct LocomotionEnvironment {
    WaterQuery water = [](glm::dvec3, glm::vec3, std::uint64_t) -> WaterResult { return Dry{}; };
    FrictionQuery friction = [](glm::dvec3, glm::vec3, std::uint64_t) { return 1.f; };
};
struct LocomotionInput {
    glm::vec3 move{}; // world direction, analogue magnitude in [0,1]
    Gait gait = Gait::Jog;
    bool jump{}, climb{}; // press edges
    float swimVertical{}; // [-1,1], negative dives
    float yaw{};
    // Without an analogue set point, use the selected gait's configured speed.
    static constexpr float minPace = .65f, maxPace = 4.8f;
    std::optional<float> paceSpeed;
};
struct LocomotionConfig {
    CharacterConfig body{};
    float walk = 1.6f, jog = 3.5f, sprint = 6.f, crouch = 1.2f;
    float acceleration = 22.f, braking = 30.f, airControl = 4.f, jumpSpeed = 5.f;
    unsigned coyoteTicks = 6, bufferTicks = 6;
    float slopeHysteresisDegrees = .5f;
    float minClimb = .4f, maxVault = 1.25f, maxMantle = 2.1f;
    float reach = .85f, vaultThickness = .75f, climbSpeed = 4.f;
    float wetEnter = .08f, wetExit = .03f, swimEnter = 1.15f, swimExit = .95f;
    float bodyDensity = 750.f, drag = 3.f, swimThrust = 6.f;
};
struct LocomotionResult {
    CharacterStepStatus status;
    LocomotionState from, to;
    Action action;
    std::optional<ClimbRejection> rejection;
    StanceChange stanceChange;
};

namespace character_detail {
struct Interactions;
struct TriangleSource {
    rigid::ChunkKey chunk;
    rigid::FeatureId feature;
    std::uint64_t revision;
};
struct BodyLedge {
    rigid::BodyHandle handle;
    Pose pose;
    rigid::Geometry geometry;
};
using Ledge = std::variant<TriangleSource, BodyLedge>;
struct Traversal {
    std::array<glm::dvec3, 6> waypoints;
    unsigned segment;
    Stance stance;
    LocomotionState state;
    Ledge wall;
    std::uint64_t scene, epoch;
    glm::dvec3 contact;
};
} // namespace character_detail

class CharacterLocomotion {
  public:
    explicit CharacterLocomotion(CharacterPose initial, LocomotionConfig config = {});
    [[nodiscard]] LocomotionResult step(const rigid::StaticView &, const rigid::Gravity &,
                                        const LocomotionEnvironment &, LocomotionInput);
    const CharacterController &controller() const { return controller_; }
    LocomotionState state() const { return state_; }
    std::uint64_t tick() const { return tick_; }

  private:
    friend class CharacterCoupling;
    static void validate(const LocomotionEnvironment &, LocomotionInput);
    LocomotionResult advance(const rigid::StaticView &, const rigid::Gravity &,
                             const LocomotionEnvironment &, LocomotionInput,
                             character_detail::Interactions *);
    CharacterController controller_;
    LocomotionConfig config_;
    LocomotionState state_ = LocomotionState::Airborne;
    std::uint64_t tick_{};
    unsigned coyote_{}, buffer_{};
    std::optional<character_detail::Traversal> traversal_;
};
} // namespace omg::physics
