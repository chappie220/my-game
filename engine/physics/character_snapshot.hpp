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
class DeckSnapshot {
  public:
    DeckSnapshot(const rigid::World &, rigid::BodyHandle, CharacterStepStatus);
    const rigid::State &state() const { return body_; }
    Pose sample(double alpha) const;
    std::optional<rigid::Hit> probe(const rigid::WorldRay &, double alpha) const;

  private:
    rigid::Geometry geometry_;
    rigid::State body_;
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
    float appliedYaw{}, fixedDelta = 1.f / 60;

    // Simulation coordinates for the matching StaticView. Apply frame()
    // once at the display boundary when rendering in exterior coordinates.
    CharacterPose sample(double alpha) const;
    rigid::LocalFrame frame(double alpha) const;
};

CharacterSnapshot capture(const CharacterCoupling &, const CoupledResult &, const rigid::World &,
                          YawSample consumed, std::optional<GridFrames> = {});

struct CharacterPage {
    CharacterSnapshot value;
    bool fits(const CharacterSnapshot &) const { return true; }
    void copy(const CharacterSnapshot &s) noexcept { value = s; }
    const CharacterSnapshot &read() const { return value; }
};
class CharacterExchange final : public rigid::SnapshotPages<CharacterPage> {
  public:
    [[nodiscard]] rigid::SnapshotPublish publish(const CharacterSnapshot &);
};
} // namespace omg::physics
