#pragma once

#include "engine/core/frame_clock.hpp"
#include "engine/input/input.hpp"
#include "game/character/animation.hpp"
#include "game/character/camera.hpp"
#include "game/runtime/planet_physics.hpp"
#include "game/runtime/runtime.hpp"
#include <map>
#include <utility>

namespace omg::planet {
struct SurfaceSite {
    glm::dvec3 up;
    double heading;
};
SurfaceSite replaySite(std::string_view);

class PlanetSurface {
  public:
    PlanetSurface(const Definition &, const TileStream &, const Hit &, glm::dvec3 facing,
                  const RuntimeConfig &, character::Profile, bool third, double pitch, bool arriving, RoadCover = {}, LandingCargo = LandingCargo::supplies);
    void update(const TileStream &, const InputState &, const FrameTiming &, RoadCover = {});
    void draw(Frame &, unsigned width, unsigned height);
    void reserveCargo(std::vector<glm::dvec4> &) const;
    float eyeDepth() const { return eyeDepth_; }
    std::shared_ptr<const Mesh> terrainMesh(const Lease &);
    const character::CameraView &camera() const { return cameraView_; }
    const physics::CharacterPose &pose() const { return sim_.current(); }
    std::optional<double> takeoff() const;
    bool thirdPerson() const { return third_; }
    double pitch() const { return pitch_; }
    double speed() const { return animation_.speed; }
    float paceSpeed() const { return input_.paceSpeed; }
    struct Work {
        double jointMicros{}, animationMicros{};
        unsigned meshBuilds{}, hudBuilds{}, bedBuilds{};
    };
    Work takeWork() { return std::exchange(work_, Work{}); }
    double walked() const { return sim_.walked(); }

  private:
    const RuntimeConfig &config_;
    PlanetPhysics sim_;
    character::Profile profile_;
    character::Model model_;
    character::CharacterAnimationDriver driver_;
    character::CharacterCamera camera_;
    character::CameraView cameraView_{};
    character::AnimationFrame animation_;
    physics::CharacterPose sample_;
    physics::CharacterStepStatus status_{physics::CharacterStepStatus::advanced};
    SurfaceInput input_;
    bool third_, arriving_;
    std::optional<double> ascent_;
    double pitch_, flightBlend_{};
    const Definition &definition_;
    float eyeDepth_{};
    std::map<Patch, std::pair<std::uint64_t, std::shared_ptr<const Mesh>>> beds_;
    std::uint64_t terrainEpoch_{};
    struct ResidentPart {
        std::shared_ptr<const Mesh> mesh;
        Material material;
        bool strands;
    };
    std::vector<ResidentPart> body_;
    Work work_;
    struct Replay {
        glm::dvec3 start;
        std::optional<glm::dvec3> box;
        unsigned frame{};
    };
    std::optional<Replay> replay_;
    std::string_view label_;
    unsigned hudWidth_{}, hudHeight_{}, hudPaceCm_{};
    bool hudThird_{};
    std::shared_ptr<const Overlay> hud_;
    std::array<physics::Pose, 2> cargo_;
    std::array<unsigned, 2> indices_;
    std::size_t count_{};

    void adjustPace(float wheel);
    void tick();
    void present(double alpha, double elapsed);
    void replayInputs(std::string_view);
    std::string_view label() const;
};
} // namespace omg::planet
