#include "game/runtime/metro_camera.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <stdexcept>

namespace omg::city::metro {
const District &districtAt(const Plan &p, Id id, std::int64_t offset) {
  auto found = std::ranges::find(p.districts, id, &District::id);
  if (found == p.districts.end())
    throw std::invalid_argument(
        std::format("unknown district {} in metropolis {}", id, p.id));
  auto count = std::int64_t(p.districts.size());
  auto current = found - p.districts.begin();
  return p.districts[(current + offset % count + count) % count];
}

OverviewFrame overviewFrame(const Plan &p, const District *district,
                            double aspect, bool orthographic) {
  Point lo{1.e12}, hi{-1.e12};
  auto include = [&](Point q) {
    lo = glm::min(lo, q);
    hi = glm::max(hi, q);
  };
  if (district) {
    for (auto &edge : district->boundary)
      for (auto q : edge)
        include(q);
  } else {
    for (auto &cell : p.cells)
      if (cell.built())
        for (auto q : cell.corners)
          include(q);
  }
  if (!(aspect > 0. && std::isfinite(aspect) && hi.x > lo.x && hi.y > lo.y))
    throw std::invalid_argument("invalid metropolitan camera extent");
  auto extent = std::max((hi.x - lo.x) / aspect, hi.y - lo.y);
  return {(lo + hi) * .5, extent * (orthographic ? 1.11 : 1.24)};
}

// Select an actual surface street near the requested center. Keep the camera
// off elevated corridors and away from bridge approaches.
Stand streetStand(const Plan &p, const SpatialIndex &index, unsigned center,
                  bool inDistrict) {
  auto &site = p.centers.at(center);
  auto &c = p.cells[site.cell];
  std::vector<Point> elevated;
  for (auto &node : p.nodes)
    if (node.elevated && glm::distance(node.point, c.center) < 1300.)
      elevated.push_back(node.point);
  double best = -std::numeric_limits<double>::infinity();
  Stand result{c.center, {0., 1.}};
  auto consider = [&](const Street &s) {
    if (s.crossing != Crossing::Surface || s.kind > StreetClass::Residential ||
        s.kind < StreetClass::Primary || !p.cells[s.cell].built())
      return;
    auto a = p.nodes[s.a].point, b = p.nodes[s.b].point;
    if (glm::distance(a, c.center) < glm::distance(b, c.center))
      std::swap(a, b);
    double distance = glm::distance(a, c.center);
    if (distance > 1000.)
      return;
    auto direction = glm::normalize(b - a);
    auto at = glm::mix(a, b, .42);
    auto &owner = p.cells[s.cell];
    double score = 2.7 * s.width - .047 * distance + 16. * owner.density -
                   200. * owner.slope;
    score -= .04 * std::abs(glm::distance(a, b) - 126.);
    if (std::ranges::any_of(
            elevated, [&](Point q) { return glm::distance(q, at) < 150.; }))
      score -= 150.;
    if (score <= best)
      return;
    at += Point(direction.y, -direction.x) * (s.width * .215);
    if (inDistrict) {
      // A shared street has a single owner, but the chosen shoulder can
      // fall across its district boundary. Check the actual eye location.
      auto cell = index.locate(p, at);
      if (cell == none || p.cells[cell].district != site.district)
        return;
    }
    result = {at, direction, s.id};
    best = score;
  };
  if (inDistrict) {
    for (auto i : p.districts.at(site.district).cells)
      for (auto j : index.streets.at(i))
        consider(p.streets.at(j));
    if (!std::isfinite(best))
      throw std::runtime_error("district has no accessible surface street");
  } else {
    for (auto &s : p.streets)
      consider(s);
  }
  return result;
}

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
  // A redirect high above a distant district still needs the roof crossing.
  return std::max(x, y) > 2700. && std::max(x, y) > 3.5 * std::min(x, y) &&
         glm::distance(Point(a.eye), Point(b.eye)) < std::max(x, y);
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
  double lift = std::min(18000., .19 * span + std::min(430., .91 * span));
  double lane = ease(std::clamp((t - .16) / .68, 0., 1.));
  auto eye = glm::mix(from.eye, to.eye, lane);
  // Keep ground elevation tied to horizontal travel. Even a 50 ms tick
  // should move a street camera only centimetres on departure and arrival.
  double datum = std::lerp(from.datum, to.datum, lane);
  double rise = lift * std::pow(std::sin(std::numbers::pi * t), 4.);
  eye.z = datum +
          std::lerp(from.eye.z - from.datum, to.eye.z - to.datum, blend) + rise;
  // Tilt down over the crossing to keep the city in view.
  double pitch = std::lerp(from.pitch, to.pitch, blend);
  double sweep = glm::smoothstep(300., 1800., span) * window(0., .38, t) *
                 window(0., .38, 1. - t);
  return {eye,
          from.yaw + blend * yaw,
          std::lerp(pitch, std::max(pitch, 1.04), sweep),
          geometric(from.range, to.range, blend) + rise,
          std::lerp(from.fov, to.fov, blend),
          datum};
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
