#include "game/runtime/metro_camera.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace omg::city::metro {
glm::dvec3 Shot::forward() const {
  return {-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch),
          -std::sin(pitch)};
}

Flight::Flight(Shot start, Shot destination) : from(start), to(destination) {
  double distance = glm::distance(start.eye, destination.eye);
  // The roof crossing only uses the middle 68% of the flight. Allow a
  // two-kilometre hop about 2.8 seconds, including the vertical approach.
  duration = std::clamp(.94 + .80 * std::log1p(distance / 210.), 1.05, 6.5);
}
Shot Flight::advance(double seconds) {
  if (!std::isfinite(seconds) || seconds < 0.)
    throw std::invalid_argument("invalid camera flight interval");
  elapsed = std::min(duration, elapsed + std::min(.05, seconds));
  if (arrived())
    return to;
  double t = elapsed / duration;
  auto ease = [](double a) { return a * a * a * (10. + a * (6. * a - 15.)); };
  double blend = ease(t);
  double yaw = std::remainder(to.yaw - from.yaw, 2. * std::numbers::pi);
  double span = glm::distance(Point(from.eye), Point(to.eye));
  // Rise above the avenue before traversing roofs. Finish the horizontal
  // motion early so the last metres descend vertically onto the sidewalk.
  double lift = std::min(6500., .19 * span + std::min(430., .91 * span));
  double lane = ease(std::clamp((t - .16) / .68, 0., 1.));
  auto eye = glm::mix(from.eye, to.eye, lane);
  eye.z = std::lerp(from.eye.z, to.eye.z, blend) +
          lift * std::pow(std::sin(std::numbers::pi * t), 2.);
  return {eye, from.yaw + blend * yaw, std::lerp(from.pitch, to.pitch, blend),
          std::exp(std::lerp(std::log(from.range), std::log(to.range), blend)),
          std::lerp(from.fov, to.fov, blend)};
}
Traverse::Traverse(const Plan &p) {
  // Derive the route from a genuine shared district side. Prefer several
  // consecutive built cells on either side of a busy, moderate-rise seam.
  double best = std::numeric_limits<double>::infinity();
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    const auto &a = p.cells[i];
    if (!a.urban())
      continue;
    for (unsigned d = 0; d < 4; ++d) {
      auto j = p.neighbor(i, d);
      if (j == none)
        continue;
      auto &b = p.cells[j];
      if (!b.urban() || a.district == b.district)
        continue;
      auto point = (a.corners[d] + a.corners[(d + 1) % 4]) * .5;
      double cost = glm::length(p.cells[p.core].center - point) / p.pitch +
                    25. * std::abs(a.density - .63) +
                    11. * std::abs(b.density - .72) -
                    3. * (b.access + b.transit);
      auto count = [&](unsigned at, unsigned dir) {
        unsigned n = 1;
        for (; n < 3; ++n) {
          at = p.neighbor(at, dir);
          if (at == none || !p.cells[at].urban())
            break;
        }
        return n;
      };
      auto left = count(i, (d + 2) % 4), right = count(j, d);
      cost += 30. * (6. - left - right);
      if (cost >= best)
        continue;
      best = cost;
      before = i;
      after = j;
      seam = point;
      direction = glm::normalize(b.center - a.center);
      from = -p.pitch * std::min(2.1, left - .5);
      to = p.pitch * std::min(1.37, right - .5);
    }
  }
  if (before == none)
    throw std::invalid_argument(
        "metro route requires adjacent urban districts");
}
Point Traverse::location(double t) const {
  // Ease in and out without stopping on the administrative border.
  return seam + direction * std::lerp(from, to, glm::smoothstep(0., 1., t));
}
} // namespace omg::city::metro
