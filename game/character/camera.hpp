#pragma once

#include "engine/physics/character_snapshot.hpp"

namespace omg::character {
enum class Perspective { first, third };
enum class Visibility { clear, obstructed, pending };
struct CameraInput {
    physics::YawSample latest;
    double pitch; // absolute radians, positive up
    Perspective mode;
};
struct CameraView {
    glm::dvec3 eye, forward, up; // exterior coordinates, orthonormal
    double arm;
    Visibility visibility;
};
struct CameraConfig {
    double standingEye = 1.62, crouchingEye = .98;
    double radius = .09, length = 3.2, clearance = .005;
    double response = 12, maxPitch = glm::radians(85.);
};

class CharacterCamera {
  public:
    explicit CharacterCamera(CameraConfig = {});
    CameraView update(const physics::CharacterSnapshot &, const physics::rigid::StaticView &,
                      double alpha, double dt, CameraInput);

  private:
    CameraConfig config_;
    std::optional<physics::YawSample> latest_;
    physics::YawSample consumed_{};
    double height_{}, arm_{};
};
} // namespace omg::character
