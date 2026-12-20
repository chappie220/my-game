#include "game/vehicles/vehicle_camera.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/quaternion.hpp>
#include <numbers>
#include <stdexcept>

namespace omg::vehicles {
namespace {
using D = glm::dvec3;
namespace r = physics::rigid;
constexpr double pi = std::numbers::pi;
constexpr double pitchLimit = glm::radians(85.);
constexpr double chasePitch = glm::radians(-12.);

double blend(double rate, double dt) {
    return -std::expm1(-rate * dt);
}
} // namespace

VehicleCamera::VehicleCamera(D cockpit, const physics::vehicle::VehicleSpec &spec, VehicleCameraConfig c)
    : config_(c), eyeOffset_(cockpit - D(spec.com)),
      pivotOffset_(D(0, 0, spec.half.z - c.radius) - D(spec.com)), restArm_(spec.half.x + 4.) {
    const D half(spec.half);
    if (!(c.radius > 0 && glm::all(glm::lessThan(D(c.radius), half)) && c.clearance >= 0 &&
          c.clearance < c.radius && c.follow > 0 && c.cockpitResponse > 0 && c.returnRate > 0 &&
          c.restFov > 0 && c.fastFov >= c.restFov && c.fastFov < pi && c.extraArm >= 0 && c.fullSpeed > 0 &&
          std::isfinite(c.follow + c.cockpitResponse + c.returnRate + c.extraArm + c.fullSpeed) &&
          std::isfinite(glm::length(cockpit))))
        throw std::invalid_argument("invalid vehicle camera configuration");
}

VehicleCameraView VehicleCamera::update(const physics::vehicle::VehicleSnapshot &s,
                                        const r::StaticView &scene, double dt, VehicleCameraInput input) {
    const glm::dquat q(s.pose.rotation);
    if (!(dt > 0 && std::isfinite(dt) && std::isfinite(input.yaw) && std::isfinite(input.pitch) &&
          std::isfinite(glm::length(s.pose.center)) && std::isfinite(glm::length(D(s.velocity))) &&
          std::abs(glm::dot(q, q) - 1.) < 1.e-4) ||
        (input.mode != VehicleCameraMode::Cockpit && input.mode != VehicleCameraMode::Chase))
        throw std::invalid_argument("invalid vehicle camera frame");

    const bool chase = input.mode == VehicleCameraMode::Chase;
    const auto body = glm::normalize(q);
    const auto axes = glm::mat3_cast(body);
    const double speed = glm::length(D(s.velocity));
    const double target = std::min(1., speed / config_.fullSpeed);
    const bool first = mode_ != input.mode;
    const double response = blend(chase ? config_.follow : config_.cockpitResponse, dt);
    if (first) {
        mode_ = input.mode;
        attitude_ = body;
        speedWeight_ = target;
        reversing_ = false;
        yaw_ = reverse_ = 0;
        pitch_ = chase ? chasePitch : 0.;
    } else {
        attitude_ = glm::normalize(glm::slerp(attitude_, body, response));
        speedWeight_ = std::lerp(speedWeight_, target, response);
    }

    // Gear alone is insufficient while still rolling forwards. Use a small
    // Schmitt band about reverse creep speed to avoid hunting at a stop.
    const double along = glm::dot(axes[0], D(s.velocity));
    reversing_ = chase && !s.controls.neutral && s.gear < 0 && along < (reversing_ ? -.05 : -.25);
    if (!input.manual && input.yaw == 0 && input.pitch == 0) {
        const double weight = blend(config_.returnRate, dt);
        reverse_ = std::lerp(reverse_, reversing_ ? pi : 0., weight);
        if (input.recenter) {
            yaw_ = std::lerp(yaw_, 0., weight);
            pitch_ = std::lerp(pitch_, chase ? chasePitch : 0., weight);
        }
    }
    // Apply look deltas after filtering the carrier. No simulation tick
    // consumes this independent orbit, and no frame queues a second copy.
    yaw_ = std::remainder(yaw_ + input.yaw, 2 * pi);
    pitch_ = std::clamp(pitch_ + input.pitch, -pitchLimit, pitchLimit);
    const double heading = yaw_ + reverse_;
    const D horizontal(std::cos(heading), std::sin(heading), 0);
    const D forward = attitude_ * (std::cos(pitch_) * horizontal + D(0, 0, std::sin(pitch_)));
    const D up = attitude_ * (-std::sin(pitch_) * horizontal + D(0, 0, std::cos(pitch_)));
    if (!chase) {
        const D socket = s.pose.center + axes * eyeOffset_;
        // Filter only heave, in the instantaneous local frame. Limiting
        // head travel keeps the eye near its socket on steep approaches.
        const double heave = first ? 0. : glm::dot(eye_ - socket, axes[2]) * (1. - response);
        eye_ = socket + axes[2] * std::clamp(heave, -.06, .06);
        return {eye_, forward, up, eye_, 0., config_.restFov, CameraVisibility::clear};
    }

    // Keep the anchor sphere inside the collision box. Recast every frame
    // even at zero vehicle speed: rotation and coverage may have changed.
    const D pivot = s.pose.center + axes * pivotOffset_;
    const double desired = restArm_ + speedWeight_ * config_.extraArm;
    arm_ = first ? desired : std::lerp(arm_, desired, response);
    const auto path = r::cast(scene, r::WorldSphereSweep{pivot, -forward, arm_, config_.radius});
    auto visibility = CameraVisibility::clear;
    if (const auto *hit = std::get_if<r::Hit>(&path)) {
        arm_ = std::max(0., hit->distance - config_.clearance);
        visibility = CameraVisibility::obstructed;
    } else if (std::holds_alternative<r::Pending>(path)) {
        arm_ = 0.;
        visibility = CameraVisibility::pending;
    }
    const double fov = std::lerp(config_.restFov, config_.fastFov, speedWeight_);
    return {pivot - arm_ * forward, forward, up, pivot, arm_, fov, visibility};
}
} // namespace omg::vehicles
