#pragma once
#include "engine/physics/character_snapshot.hpp"
#include "game/runtime/planet_collision.hpp"
#include "game/runtime/planet_cargo.hpp"

namespace omg::planet {
struct SurfaceInput {
    float forward{}, right{};
    bool sprint{}, crouch{}, jump{}, climb{}, ascend{};
    physics::YawSample yaw;
    float paceSpeed = physics::LocomotionConfig{}.jog;
};

enum class LandingCargo { supplies, none };

class PlanetPhysics {
  public:
    PlanetPhysics(const Definition &, const TileStream &, const Hit &ground, glm::dvec3 facing,
                  RoadCover = {}, LandingCargo = LandingCargo::supplies);
    void sync(const TileStream &, RoadCover = {});
    physics::CharacterStepStatus step(const SurfaceInput &);
    const physics::CharacterPose &current() const { return actor_.controller().current(); }
    const physics::rigid::World &world() const { return world_; }
    physics::rigid::StaticView view() const { return terrain_.view(); }
    auto acquire() { return pages_.acquire(); }
    const physics::CharacterSnapshot &committed() const { return committed_; }
    std::optional<physics::ClimbRejection> rejection() const { return rejection_; }
    unsigned pushes() const { return pushes_; }
    double walked() const { return walked_; }

  private:
    const Definition &definition_;
    PlanetCollision terrain_;
    physics::rigid::Gravity gravity_{glm::dvec3(0), 9.81f};
    physics::rigid::World world_;
    physics::CharacterCoupling actor_;
    physics::CharacterSnapshot committed_;
    physics::CharacterExchange pages_;
    std::span<const physics::PushRequest> requests_;
    std::array<std::optional<physics::rigid::Body>, 2> dormant_;
    std::optional<physics::ClimbRejection> rejection_;
    unsigned pushes_{};
    double walked_{};
    void publish();
    void maintainBubble(const physics::rigid::StaticView &);
};
} // namespace omg::planet
