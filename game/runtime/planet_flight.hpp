#pragma once

#include "engine/planet/coordinates.hpp"
#include <algorithm>

namespace omg::planet {
// Camera-only state, separate from the expedition's persisted visits.
// East can differ from geographic east after crossing a pole.
struct FlightPose {
  glm::dvec3 up, east;
  double altitude, heading, pitch;
};

// Match the logarithmic zoom so a high-speed descent still spends time
// blending adjacent levels of detail near the ground.
inline double altitudeCoverage(double altitude, double full, double empty) {
  return 1. -
         glm::smoothstep(std::log(full), std::log(empty), std::log(altitude));
}

// Rise over the departure point while the destination is being surveyed.
// The marker estimates a safe cruising altitude only. Horizontal travel uses
// the surveyed point, never an interpolation through the planet's interior.
class Flight {
  using D = glm::dvec3;
  FlightPose from_;
  D axis_{}, target_{};
  double peak_{}, rise_{}, turn_{}, fall_{}, time_{};
  double angle_{}, twist_{}, yaw_{}, height_{};
  bool overview_{};

  static D rotate(D v, D axis, double a) {
    return v * std::cos(a) + glm::cross(axis, v) * std::sin(a) +
           axis * glm::dot(v, axis) * (1. - std::cos(a));
  }
  static double duration(double ratio) {
    return ratio > 1.000001 ? .45 + .33 * std::log(ratio) : 0.;
  }
  static double ease(double t) { return glm::smoothstep(0., 1., t); }

public:
  Flight(FlightPose from, D marker, double radius, bool overview = false)
      : from_(from), overview_(overview) {
    double distance = arcDistance(from.up, marker, radius);
    peak_ =
        std::max(from.altitude,
                 overview ? 1.e7 : std::clamp(.65 * distance, 12000., 1.2e7));
    rise_ = duration(peak_ / from.altitude);
    if (overview)
      land(from.up, 1.e7);
  }

  void land(D site, double altitude) {
    if (height_ || !(altitude > 0. && altitude <= peak_))
      throw std::logic_error("invalid planetary flight destination");
    target_ = unitDirection(site);
    auto n = glm::cross(from_.up, target_);
    double sine = glm::length(n);
    // Exact antipodes have no unique shortest arc. Use the current east
    // as a deterministic rotation axis even when either endpoint is a pole.
    axis_ = sine > 1.e-12 ? n / sine : from_.east;
    angle_ = std::atan2(sine, glm::dot(from_.up, target_));
    height_ = altitude;
    if (!time_ && !overview_ && angle_ < 1.e-10) {
      peak_ = std::max(from_.altitude, height_);
      rise_ = duration(peak_ / from_.altitude);
    }
    auto east = rotate(from_.east, axis_, angle_);
    auto desired = Tangent::at(target_).axes[0];
    twist_ = std::atan2(glm::dot(glm::cross(target_, east), desired),
                        glm::dot(east, desired));
    yaw_ = std::remainder(-from_.heading - twist_, 2. * std::numbers::pi);
    turn_ = .85 + .69 * angle_ + .28 * std::abs(yaw_);
    fall_ = duration(peak_ / height_);
  }

  bool overview() const { return overview_; }
  bool arrived() const { return height_ && time_ >= rise_ + turn_ + fall_; }

  FlightPose advance(double seconds) {
    if (!(seconds >= 0. && std::isfinite(seconds)))
      throw std::invalid_argument("invalid flight time");
    time_ = std::min(time_ + std::min(.05, seconds), rise_ + turn_ + fall_);
    if (!time_)
      return from_;
    double pitch = overview_ ? 0. : 1.04;
    if (arrived())
      return {target_, Tangent::at(target_).axes[0], height_, 0., pitch};
    auto result = from_;
    result.pitch = std::lerp(from_.pitch, pitch, ease(time_ / .85));
    if (!height_ || time_ <= rise_) {
      result.altitude = std::exp(std::lerp(
          std::log(from_.altitude), std::log(peak_), ease(time_ / rise_)));
      return result;
    }

    double t = ease((time_ - rise_) / turn_);
    result.up = unitDirection(rotate(from_.up, axis_, angle_ * t));
    // Parallel transport first, then unwind the local basis. Compensate
    // heading so the visible turn always follows the short arc.
    auto east =
        rotate(rotate(from_.east, axis_, angle_ * t), result.up, twist_ * t);
    result.east = unitDirection(east - glm::dot(east, result.up) * result.up);
    result.heading += (yaw_ + twist_) * t;
    double descent = fall_ ? ease((time_ - rise_ - turn_) / fall_) : 0.;
    result.altitude =
        std::exp(std::lerp(std::log(peak_), std::log(height_), descent));
    return result;
  }
};
} // namespace omg::planet
