#pragma once

#include "engine/physics/character_locomotion.hpp"
#include "engine/physics/physics_space.hpp"

namespace omg::physics {
namespace vehicle::detail { struct SeatBinding; }
struct DoorBox {
    glm::vec3 center, half; // relative to the hinge in the closed frame
};
class DoorLeaf {
  public:
    DoorLeaf(rigid::LocalFrame hinge, DoorBox panel, DoorBox handle, float angle = 0);
    float angle() const { return angle_; }
    const rigid::LocalFrame &hinge() const { return hinge_; }
    const std::array<DoorBox, 2> &boxes() const { return boxes_; }

  private:
    friend class CharacterCoupling;
    rigid::LocalFrame hinge_;
    std::array<DoorBox, 2> boxes_;
    float angle_;
};
struct DoorMotion {
    DoorLeaf &leaf;
    float target; // absolute radians around hinge-local Z
};
enum class DoorStatus { unchanged, moved, doorBlocked };
enum class Obstruction { clear, blocked };
struct PushRequest {
    std::uint64_t tick;
    BodyId character;
    rigid::BodyHandle target;
    glm::dvec3 point;
    glm::vec3 normal, impulse; // normal points from character to body
};
struct CouplingConfig {
    LocomotionConfig locomotion{};
    float mass = 80.f, maxPushForce = 1200.f;
};
struct CoupledResult {
    LocomotionResult movement;
    Obstruction obstruction;
    DoorStatus door;
    std::optional<rigid::BodyHandle> support;
    std::span<const PushRequest> pushes; // borrowed until next step or space change
    float appliedYaw{}; // zero on rollback
};

class CharacterCoupling {
  public:
    CharacterCoupling(BodyId, CharacterPose, CouplingConfig = {});
    [[nodiscard]] CoupledResult step(const rigid::StaticView &, const rigid::World &,
                                     const rigid::Gravity &, const LocomotionEnvironment &,
                                     LocomotionInput, std::optional<DoorMotion> = std::nullopt,
                                     std::span<const DoorLeaf> leaves = {});
    void enter(const rigid::LocalGrid &);
    void leave(const rigid::LocalGrid &);
    bool seated() const { return seated_; }
    BodyId id() const { return id_; }
    const CouplingConfig &config() const { return config_; }
    void freeze() { locomotion_.controller_.freeze(); }
    float fixedDelta() const { return config_.locomotion.body.fixedDelta; }
    bool inGrid() const { return local_; }
    const CharacterLocomotion &locomotion() const { return locomotion_; }
    const CharacterController &controller() const { return locomotion_.controller(); }

  private:
    friend struct vehicle::detail::SeatBinding;
    void seatPose(CharacterPose, glm::vec3 velocity, bool seated);
    struct Anchor {
        rigid::BodyHandle handle;
        glm::dvec3 foot;
        glm::quat rotation;
        glm::vec3 velocity;
    };
    BodyId id_;
    CouplingConfig config_;
    CharacterLocomotion locomotion_;
    std::optional<Anchor> anchor_;
    std::uint64_t owner_{}, revision_{};
    // One incoming hit + six slide iterations + one support. A successful
    // stair replaces the slide. Reserve a second full pass for contacts.
    std::array<PushRequest, 16> requests_;
    bool local_{}, seated_{};
};
} // namespace omg::physics
