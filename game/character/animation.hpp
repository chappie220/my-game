#pragma once

#include "engine/physics/character_snapshot.hpp"
#include "game/character/model.hpp"
#include <utility>

namespace omg::character {
enum class FootProbe { hit, airborne, pending };
struct FootContact {
    FootProbe status = FootProbe::airborne;
    physics::BodyId supportId{};
    std::optional<physics::rigid::BodyHandle> body;
    glm::dvec3 localAnchor{}; // simulation coordinates for static terrain
    glm::vec3 normal{};       // simulation coordinates
    double distance{};
    float weight{};
    bool locked{};
    bool operator==(const FootContact&) const = default;
};
struct AnimationFrame {
    Pose pose;
    float speed{}, turn{};
    bool jumped{}, landed{}, completed{};
    std::array<FootContact,2> feet;
    bool operator==(const AnimationFrame&) const = default;
};

// One driver per avatar. Cache the bind legs when the appearance changes.
class CharacterAnimationDriver {
public:
    CharacterAnimationDriver();
    explicit CharacterAnimationDriver(BindLegs);
    CharacterAnimationDriver(BindLegs,animation::MotionBank,animation::GraphConfig={});
    void replace(animation::MotionBank bank) { graph_.replace(std::move(bank)); }
    [[nodiscard]] AnimationFrame update(const physics::CharacterSnapshot&,
                                       const physics::rigid::StaticView&, double alpha, double dt,
                                       std::optional<float> forwardSpace={});
private:
    struct Plant {
        FootContact contact;
        bool acquiring{};
        glm::vec3 target{}, normal{0,1,0};
    };
    animation::MotionGraph graph_;
    float offset_{};
    BindLegs bind_;
    std::array<float,2> thigh_, shin_;
    std::array<Plant,2> plants_{};
    std::optional<std::uint64_t> lastTick_;
    std::uint64_t scene_{};
    AnimationFrame output_{};
};
} // namespace omg::character
