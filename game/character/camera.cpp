#include "game/character/camera.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::character {
namespace {
using D = glm::dvec3;
namespace rigid = physics::rigid;

bool follows(physics::YawSample a, physics::YawSample b) {
    return a.sequence > b.sequence || a == b;
}

// The probe starts on the capsule axis. Unknown coverage certifies no
// positive distance, so even a previously clear arm cannot be retained.
double allowed(const rigid::StaticView &scene, D start, D direction, double distance,
               const CameraConfig &config, Visibility &visibility) {
    const auto ray = rigid::cast(scene, rigid::WorldSphereSweep{start, direction, distance, config.radius});
    if (auto hit = std::get_if<rigid::Hit>(&ray)) {
        visibility = Visibility::obstructed;
        return std::max(0., hit->distance - config.clearance);
    }
    if (std::holds_alternative<rigid::Pending>(ray)) {
        visibility = Visibility::pending;
        return 0;
    }
    return distance;
}
} // namespace

CharacterCamera::CharacterCamera(CameraConfig c) : config_(c) {
    if (!(c.standingEye > c.crouchingEye && c.crouchingEye > c.radius && c.radius > 0 &&
          c.length > 0 && c.clearance >= 0 && c.response > 0 && c.maxPitch > 0 &&
          c.maxPitch < std::numbers::pi / 2 &&
          std::isfinite(c.standingEye + c.length + c.clearance + c.response)))
        throw std::invalid_argument("invalid camera configuration");
}

CameraView CharacterCamera::update(const physics::CharacterSnapshot &s, const rigid::StaticView &scene,
                                   double alpha, double dt, CameraInput input) {
    const double yaw = input.latest.radians - s.consumed.radians;
    if (!(dt > 0 && std::isfinite(dt) && std::isfinite(input.pitch) && std::isfinite(yaw)) ||
        (input.mode != Perspective::first && input.mode != Perspective::third) ||
        !follows(input.latest, s.consumed) ||
        (latest_ && (!follows(input.latest, *latest_) || !follows(s.consumed, consumed_) ||
                     (s.consumed.sequence == latest_->sequence && s.consumed != *latest_))))
        throw std::invalid_argument("inconsistent camera input");

    const auto pose = s.sample(alpha);
    const auto frame = s.frame(alpha);
    const D up = glm::normalize(D(pose.up));
    // Interpolating the simulated heading would replay part of the last
    // mouse delta. Transport the committed heading onto the sampled horizon.
    const D axis = glm::normalize(D(s.current.up));
    const double dot = glm::dot(axis, up);
    const auto transport = dot < -1. + 1.e-12
        ? glm::dquat(0., glm::normalize(D(s.current.forward)))
        : glm::normalize(glm::dquat(1. + dot, glm::cross(axis, up)));
    const D look = glm::angleAxis(yaw, up) * (transport * D(s.current.forward));
    const D left = glm::normalize(glm::cross(up, look));
    const double pitch = std::clamp(input.pitch, -config_.maxPitch, config_.maxPitch);
    const D forward = std::cos(pitch) * glm::cross(left, up) + std::sin(pitch) * up;

    const double weight = -std::expm1(-config_.response * dt);
    const double target = s.current.stance == physics::Stance::standing
                              ? config_.standingEye : config_.crouchingEye;
    const double desired = latest_ ? std::lerp(height_, target, weight) : target;
    const D base = pose.foot + up * config_.crouchingEye;
    Visibility visibility = Visibility::clear;
    const double lift = allowed(scene, base, up, desired - config_.crouchingEye, config_, visibility);
    const D anchor = base + lift * up;
    const double goal = input.mode == Perspective::third ? config_.length : 0.;
    double arm = latest_ ? std::lerp(arm_, goal, weight) : goal;
    if (visibility == Visibility::pending || arm < 1.e-6)
        arm = 0;
    else
        arm = allowed(scene, anchor, -forward, arm, config_, visibility);

    latest_ = input.latest;
    consumed_ = s.consumed;
    height_ = config_.crouchingEye + lift;
    arm_ = arm;
    return {frame.origin + frame.axes * (anchor - forward * arm), frame.axes * forward,
            frame.axes * glm::cross(forward, left), arm, visibility};
}
} // namespace omg::character
