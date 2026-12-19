#pragma once

#include "engine/physics/character_coupling.hpp"
#include "engine/physics/snapshot_exchange.hpp"

namespace omg::physics {
struct YawSample {
    std::uint64_t sequence{};
    double radians{}; // cumulative, never wrapped
    bool operator==(const YawSample &) const = default;
};
struct GridFrames {
    rigid::LocalFrame previous, current;
};
struct DeckSnapshot {
    rigid::State body;
    rigid::Geometry geometry;
    Pose sample(double alpha) const;
    std::optional<rigid::Hit> probe(const rigid::WorldRay &, double alpha) const;
};

struct CharacterSnapshot {
    CharacterPose previous, current;
    glm::vec3 velocity{};
    Support support = Support::airborne;
    LocomotionState state = LocomotionState::Airborne;
    Action action = Action::none;
    bool landed{};
    std::uint64_t tick{};
    YawSample consumed{};
    std::optional<GridFrames> grid;
    std::optional<DeckSnapshot> deck;

    // Simulation coordinates for the matching StaticView. Apply frame()
    // once at the display boundary when rendering in exterior coordinates.
    CharacterPose sample(double alpha) const;
    rigid::LocalFrame frame(double alpha) const;
};

CharacterSnapshot capture(const CharacterCoupling &, const CoupledResult &, const rigid::World &,
                          YawSample consumed, std::optional<GridFrames> = {});
} // namespace omg::physics

namespace omg::physics {
class CharacterExchange;
}
