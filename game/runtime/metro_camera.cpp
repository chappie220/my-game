#include "game/runtime/metro_camera.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace omg::city::metro {
glm::dvec3 Shot::forward() const {
  return {-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch),
          -std::sin(pitch)};
}

Shot Shot::perspective() const {
  Shot output = *this;
  output.fov = .08;
  output.range = .5 * range / std::tan(.5 * output.fov);
  output.eye -= forward() * (output.range - range);
  return output;
}
namespace {
double altitude(const Shot &s) { return std::max(1.7, s.eye.z - s.datum); }
bool deepZoom(const Shot &a, const Shot &b) {
  double x = altitude(a), y = altitude(b);
  return std::max(x, y) > 2700. && std::max(x, y) > 3.5 * std::min(x, y);
}
double ease(double t) { return t * t * t * (10. + t * (6. * t - 15.)); }
double window(double a, double b, double t) {
  return ease(std::clamp((t - a) / (b - a), 0., 1.));
}
double geometric(double a, double b, double t) {
  return std::exp(std::lerp(std::log(a), std::log(b), t));
}
// Short acceleration and deceleration flanking a constant log-scale rate.
double scaleTime(double t) {
  constexpr double edge = .16;
  if (t > .5)
    return 1. - scaleTime(1. - t);
  if (t >= edge)
    return (t - edge * .5) / (1. - edge);
  double u = t / edge;
  return edge * u * u * u * (1. - .5 * u) / (1. - edge);
}
Shot descend(const Shot &upper, const Shot &lower, double t) {
  // Ease the projected height of the visible footprint, not just the
  // physical elevation. A new lens must never first shrink the city.
  double q = scaleTime(t);
  double high = altitude(upper), low = altitude(lower);
  double lens = window(0., .55, q);
  double fov = std::lerp(upper.fov, lower.fov, lens);
  double vertical = geometric(high * std::tan(.5 * upper.fov),
                              low * std::tan(.5 * lower.fov), q) /
                    std::tan(.5 * fov);
  // Pan while high above the roofs and descend directly over the sidewalk.
  double lane = window(0., .42, q);
  auto eye = glm::mix(upper.eye, lower.eye, lane);
  double datum = std::lerp(upper.datum, lower.datum, lane);
  eye.z = datum + vertical;
  double turn = std::remainder(lower.yaw - upper.yaw, 2. * std::numbers::pi);
  double pitch = std::lerp(upper.pitch, 1.56, lane);
  pitch = std::lerp(pitch, lower.pitch, window(.51, .98, q));
  return {eye,   upper.yaw + turn * window(.08, .82, q),
          pitch, vertical * geometric(upper.range / high, lower.range / low, q),
          fov,   datum};
}
} // namespace

Flight::Flight(Shot start, Shot destination) : from(start), to(destination) {
  double distance = glm::distance(start.eye, destination.eye);
  // The roof crossing only uses the middle 68% of the flight. Allow a
  // two-kilometre hop about 2.8 seconds, including the vertical approach.
  duration = std::clamp(.94 + .80 * std::log1p(distance / 210.), 1.05, 6.5);
  if (deepZoom(from, to)) {
    auto span = [](auto &s) { return altitude(s) * std::tan(.5 * s.fov); };
    duration =
        std::max(duration, .81 * std::abs(std::log(span(from) / span(to))));
  }
}
Shot Flight::advance(double seconds) {
  if (!std::isfinite(seconds) || seconds < 0.)
    throw std::invalid_argument("invalid camera flight interval");
  elapsed = std::min(duration, elapsed + std::min(.05, seconds));
  return sample(elapsed / duration);
}
Shot Flight::sample(double t) const {
  if (!std::isfinite(t))
    throw std::invalid_argument("invalid camera flight progress");
  if (t <= 0.)
    return from;
  if (t >= 1.)
    return to;
  if (deepZoom(from, to))
    return altitude(from) > altitude(to) ? descend(from, to, t)
                                         : descend(to, from, 1. - t);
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
  return {eye,
          from.yaw + blend * yaw,
          std::lerp(from.pitch, to.pitch, blend),
          std::exp(std::lerp(std::log(from.range), std::log(to.range), blend)),
          std::lerp(from.fov, to.fov, blend),
          std::lerp(from.datum, to.datum, lane)};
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
