#pragma once

#include "engine/physics/vehicle_controller.hpp"
#include <optional>

namespace omg::vehicles {
enum class VehicleCameraMode { Cockpit, Chase };
enum class CameraVisibility { clear, obstructed, pending };

struct VehicleCameraInput {
    VehicleCameraMode mode = VehicleCameraMode::Chase;
    // Render-frame deltas, radians, positive left and up. Hold manual during
    // free look (including frames with zero motion) to suspend automatic yaw.
    double yaw{}, pitch{};
    bool manual{}, recenter{};
};
struct VehicleCameraView {
    glm::dvec3 eye, forward, up, anchor;
    double arm, fov; // metres and vertical radians
    CameraVisibility visibility;
};
struct VehicleCameraConfig {
    double radius = .12, clearance = .01;                       // swept near-plane sphere
    double follow = 9., cockpitResponse = 18., returnRate = 5.; // inverse seconds
    double restFov = glm::radians(57.), fastFov = glm::radians(71.);
    double extraArm = 2.8, fullSpeed = 35.;
};

// One instance per viewer. The socket is in metres from the chassis box
// centre. Consume the same interpolated snapshot as the rendered body.
class VehicleCamera {
  public:
    VehicleCamera(glm::dvec3 cockpit, const physics::vehicle::VehicleSpec &, VehicleCameraConfig = {});
    VehicleCameraView update(const physics::vehicle::VehicleSnapshot &, const physics::rigid::StaticView &,
                             double dt, VehicleCameraInput);
    // Drop all temporal state on focus loss, respawn or asset replacement.
    void reset() { mode_.reset(); }

  private:
    VehicleCameraConfig config_;
    glm::dvec3 eyeOffset_, pivotOffset_;
    double restArm_;
    std::optional<VehicleCameraMode> mode_;
    glm::dquat attitude_{1, 0, 0, 0};
    glm::dvec3 eye_{};
    double yaw_{}, pitch_{}, reverse_{}, arm_{}, speedWeight_{};
    bool reversing_{};
};
} // namespace omg::vehicles
