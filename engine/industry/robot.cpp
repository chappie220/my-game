#include "engine/industry/robot.hpp"
#include <algorithm>
#include <cmath>
#include <glm/ext/matrix_transform.hpp>
#include <stdexcept>
namespace omg::industry {
namespace {
// The wrist stays vertical at each taught contact point.
constexpr Joints home{-.63, .18, 1.18, 0, .9, 0};
constexpr Joints contact(double turn) {
  return {turn, .83, 1.60, 0, 3.141592653589793 - 2.43, turn};
}
constexpr Joints high(double turn) { return {turn, .46, 1.45, .17, .8, turn}; }
constexpr std::array<Joints, 11> path{
    home,       high(-.82), contact(-.82), high(-.82), high(0), contact(0),
    contact(0), high(.82),  contact(.82),  high(.82),  home};
} // namespace
Pose forward(const Joints &angles) {
  Pose pose;
  glm::dmat4 m(1);
  for (unsigned i = 0; i < arm.size(); ++i) {
    auto &j = arm[i];
    if (!(std::abs(angles[i]) <= j.limit))
      throw std::domain_error("robot joint limit");
    m = glm::rotate(m, angles[i], j.axis);
    pose.links[i] = m;
    m = glm::translate(m, j.link);
  }
  pose.tcp = V(m[3]);
  return pose;
}
bool Pose::intersects(V p, double radius) const {
  for (unsigned i = 0; i < links.size(); ++i) {
    V a(links[i][3]), span = glm::dmat3(links[i]) * arm[i].link;
    auto t = std::clamp(glm::dot(p - a, span) / glm::dot(span, span), 0., 1.);
    if (glm::distance(p, a + t * span) < radius + (i < 3 ? .19 : .12))
      return true;
  }
  return false;
}
Robot Robot::at(unsigned t) {
  if (t > duration)
    throw std::out_of_range("robot tick");
  if (t == duration)
    return {t, home};
  auto k = t / segment;
  double u = double(t % segment) / segment;
  double blend = u * u * u * (10 + u * (-15 + 6 * u));
  Robot r{t};
  for (unsigned i = 0; i < 6; i++)
    r.angles[i] = std::lerp(path[k][i], path[k + 1][i], blend);
  return r;
}
Phase Robot::phase() const {
  return tick == duration ? Phase::Home
                          : Phase(1 + std::min(tick / segment, 8u));
}
double Robot::grip() const {
  return glm::smoothstep(double(pickup - 12), double(pickup), double(tick)) *
         (1. -
          glm::smoothstep(double(place), double(place + 12), double(tick)));
}
V nest(unsigned index) {
  // Fixed tooling coordinates measured from the installation datum, in metres.
  constexpr double offset = .82;
  double radius = 1.12 * std::sin(.83) + 1.18 * std::sin(2.43);
  double turn = (int(index) - 1) * offset;
  return {radius * std::sin(turn), -radius * std::cos(turn),
          1.22 + 1.12 * std::cos(.83) + 1.18 * std::cos(2.43) - .48};
}
void verifyProgram() {
  for (unsigned i = 0; i < 3; i++) {
    auto p = forward(path[2 + 3 * i]);
    if (glm::distance(p.tcp, nest(i)) > .00005 ||
        glm::distance(V(p.links.back()[2]), V(0, 0, -1)) > 1.e-8)
      throw std::logic_error("tool cannot seat workpiece");
  }
  constexpr double seconds = Robot::segment / 60.;
  for (unsigned k = 1; k < path.size(); ++k) {
    for (unsigned i = 0; i < 6; i++) {
      double d = std::abs(path[k][i] - path[k - 1][i]);
      if (1.875 * d / seconds > arm[i].velocity ||
          5.774 * d / (seconds * seconds) > arm[i].acceleration)
        throw std::logic_error("robot rate limit");
    }
  }
  for (unsigned i = 0; i <= Robot::duration; ++i) {
    auto pose = forward(Robot::at(i).angles);
    if (pose.tcp.z < .1 || glm::length(pose.tcp) > 4.0)
      throw std::logic_error("unreachable tool path");
  }
}
} // namespace omg::industry
