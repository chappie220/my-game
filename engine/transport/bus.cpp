#include "engine/transport/bus.hpp"
#include "engine/settlement/paving_surface.hpp"
#include "engine/settlement/roads.hpp"
#include "engine/transport/network.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
namespace omg::transport {
namespace {
Point right(Point u) { return {u.y, -u.x}; }
double lane(const city::Edge &e) {
  return city::RoadSection::surveyed(e.width * .5).lane;
}
bool segment(Route &out, unsigned k, const city::Snapshot &s,
             const city::Graph &g) {
  auto a = out.stops[k], b = out.stops[1 - k];
  auto route = city::navigate(g, a.end, b.start, city::Mode::Vehicle);
  if (route.nodes.empty())
    return false;
  std::vector<Point> path{a.center - right(a.forward) * a.distance};
  std::vector<double> offsets{a.distance};
  auto &edges = out.edges[k];
  edges.push_back(a.edge);
  path.push_back(g.nodes[a.end].p);
  for (size_t i = 0; i < route.edges.size(); ++i) {
    auto &e = g.edges[route.edges[i]];
    edges.push_back(e.id);
    for (size_t j = 1; j < e.line.size(); ++j) {
      path.push_back(e.line[route.nodes[i] == e.a ? j : e.line.size() - 1 - j]);
      offsets.push_back(lane(e) * .5);
    }
  }
  edges.push_back(b.edge);
  path.push_back(b.center - right(b.forward) * b.distance);
  offsets.push_back(b.distance);
  auto &samples = out.legs[k];
  auto append = [&](Point q) {
    V v(q, (*s.grid)(q).height + .12);
    samples.push_back({samples.empty() ? 0.
                                       : samples.back().station +
                                             glm::distance(samples.back().p, v),
                       v});
  };
  append(a.center);
  // The long overhang needs a wider approach than a car. Ease out of
  // the curb bay and set up each turn near the road centreline.
  auto straight = [&](Point dest, Point u) {
    Point from(samples.back().p), d = dest - from;
    double run = glm::dot(u, d);
    int n = int(std::ceil(glm::length(d) / .32));
    for (int i = 1; i <= n; i++) {
      double t = double(i) / n;
      append(from + u * (run * t) +
             (d - u * run) * glm::smoothstep(.12, .88, t));
    }
  };
  for (size_t i = 1; i + 1 < path.size(); ++i) {
    auto u = glm::normalize(path[i] - path[i - 1]),
         v = glm::normalize(path[i + 1] - path[i]);
    double cosine = glm::dot(u, v);
    if (cosine < -.1)
      return false;
    double trim = std::min({6., glm::distance(path[i], path[i - 1]) * .36,
                            glm::distance(path[i + 1], path[i]) * .36});
    double inside = glm::dot(v, right(u)) > 0 ? .57 : .25;
    auto entry =
        std::lerp(inside, offsets[i - 1], glm::smoothstep(.3, .99, cosine));
    auto exit = std::lerp(inside, offsets[i], glm::smoothstep(.3, .99, cosine));
    auto p = path[i] + right(u) * entry - trim * u,
         q = path[i] + right(v) * exit + trim * v;
    straight(p, u);
    for (int j = 1; j <= 32; ++j) {
      double t = j / 32., r = 1. - t;
      append(r * r * r * p + 3 * r * r * t * (p + u * trim * .58) +
             3 * r * t * t * (q - v * trim * .58) + t * t * t * q);
    }
  }
  straight(b.center, b.forward);
  return true;
}
} // namespace
std::optional<Stop> stop(const city::Snapshot &s, const city::Building &b,
                         Id parent) {
  const auto lot = std::ranges::find(s.parcels, b.parcel, &city::Parcel::id);
  if (lot == s.parcels.end())
    throw std::logic_error("bus frontage missing parcel");
  const auto &parcel = *lot;
  const auto &e = s.graph.edges.at(parcel.edge);
  if (e.width < 8 || e.line.size() != 2 || e.road == city::Road::Highway)
    return {};
  auto x = glm::normalize(b.footprint[1] - b.footprint[0]);
  auto y = right(-x);
  auto u = glm::normalize(e.line.back() - e.line.front());
  bool reverse = glm::dot(u, x) > 0;
  if (reverse)
    u = -u;
  if (glm::dot(-x, u) < .9999)
    return {};
  double fromRoad = glm::dot(b.entrance - e.line.front(), y);
  auto foot = b.entrance - y * fromRoad;
  double d = lane(e) - halfWidth - .16;
  auto center = foot + y * d - u * doorX;
  if (fromRoad < lane(e) + 1.7 || glm::distance(center, e.line.front()) < 12 ||
      glm::distance(center, e.line.back()) < 12)
    return {};
  return Stop{city::derive(parent, 1201, b.id),
              e.id,
              reverse ? e.b : e.a,
              reverse ? e.a : e.b,
              center,
              u,
              foot + y * (lane(e) + .75),
              d};
}
std::optional<Route> connect(const city::Snapshot &s, Stop a, Stop b) {
  if (a.edge == b.edge)
    return {};
  auto g = s.graph;
  std::erase_if(g.edges, [&](const auto &e) {
    return e.width < 8 || e.id == a.edge || e.id == b.edge;
  });
  std::ranges::sort(g.edges, {}, &city::Edge::id);
  Route r{};
  r.id = city::derive(a.id, 1202, b.id);
  r.vehicle = city::derive(r.id, 1203);
  r.stops = {a, b};
  if (!segment(r, 0, s, g) || !segment(r, 1, s, g) || !r.fits(s.graph))
    return {};
  return r;
}
Frame Route::pose(unsigned leg, double distance) const {
  auto &path = legs[leg];
  if (!(distance >= 0 && distance <= path.back().station))
    throw std::logic_error("invalid bus station");
  auto hi = std::ranges::lower_bound(path, distance, {}, &Sample::station);
  if (hi == path.begin())
    ++hi;
  auto lo = hi - 1;
  // Interpolate neighbouring tangents as well as positions. A passenger must
  // not see a yaw step at each sample of a bend.
  double t = (distance - lo->station) / (hi->station - lo->station);
  auto segmentAxis = glm::normalize(hi->p - lo->p);
  auto first =
      lo == path.begin() ? segmentAxis : glm::normalize(hi->p - (lo - 1)->p);
  auto last =
      hi + 1 == path.end() ? segmentAxis : glm::normalize((hi + 1)->p - lo->p);
  auto u = glm::normalize(glm::mix(first, last, t));
  auto left = glm::normalize(glm::cross(V(0, 0, 1), u));
  return {glm::mix(lo->p, hi->p, t), {u, left, glm::cross(u, left)}};
}
bool Route::fits(const city::Graph &g) const {
  auto onRoad = [&](Point p) {
    for (auto &e : g.edges) {
      if (e.width < 8)
        continue;
      for (size_t i = 1; i < e.line.size(); ++i) {
        auto d = e.line[i] - e.line[i - 1], v = p - e.line[i - 1];
        auto diff = v - d * std::clamp(glm::dot(v, d) / glm::dot(d, d), 0., 1.);
        if (glm::dot(diff, diff) <= lane(e) * lane(e))
          return true;
      }
    }
    return false;
  };
  for (auto &leg : legs) {
    for (size_t i = 1; i + 1 < leg.size(); ++i) {
      Point a(leg[i].p - leg[i - 1].p), b(leg[i + 1].p - leg[i].p);
      // Compare the circumradius without dividing by the area of a
      // straight segment. The wheelbase is 4.21 m.
      double twiceArea = std::abs(a.x * b.y - a.y * b.x);
      if (glm::length(a) * glm::length(b) * glm::length(a + b) <
          2 * minimumRadius * twiceArea)
        return false;
    }
  }
  for (unsigned k = 0; k < 2; k++)
    for (auto &point : legs[k]) {
      auto f = pose(k, point.station);
      if (std::abs(f.axes[0].z) > .15)
        return false;
      for (int i = -6; i <= 6; ++i)
        for (double y : {-halfWidth, halfWidth})
          if (!onRoad(Point(f.world({halfLength * i / 6., y, 0}))))
            return false;
    }
  return true;
}
namespace {
constexpr unsigned travel = 54, dwell = 900;
constexpr double acceleration = 1.65, top = 6.;
} // namespace
double Bus::door() const {
  switch (motion) {
  case Motion::Opening:
    return double(ticks) / travel;
  case Motion::Closing:
    return 1. - double(ticks) / travel;
  case Motion::Dwell:
    return 1.;
  default:
    return 0.;
  }
}
Access Bus::access(unsigned stopIndex, double gap, bool blocked) const {
  if (!(gap >= 0 && std::isfinite(gap)) || stopIndex >= 2)
    throw std::logic_error("invalid bus access");
  if (speed > 0)
    return Access::Moving;
  if (motion != Motion::Dwell)
    return Access::Closed;
  if (stopIndex != leg)
    return Access::WrongStop;
  if (gap > 1.38)
    return Access::TooFar;
  return blocked ? Access::Blocked : Access::Ready;
}
void Bus::step(const Route &r, bool blocked) {
  auto next = [&](Motion m) {
    motion = m;
    ticks = 0;
  };
  switch (motion) {
  case Motion::Opening:
    if (++ticks == travel)
      next(Motion::Dwell);
    break;
  case Motion::Dwell:
    if (!blocked && ++ticks == dwell)
      next(Motion::Closing);
    break;
  case Motion::Closing:
    if (blocked) {
      motion = Motion::Opening;
      ticks = travel - ticks;
      if (ticks == travel)
        next(Motion::Dwell);
    } else if (++ticks == travel)
      next(Motion::Departing);
    break;
  default: {
    if (blocked) {
      speed = 0;
      return;
    }
    double length = r.legs[leg].back().station;
    double braking = std::sqrt(2 * acceleration * (length - distance));
    speed = std::min({speed + acceleration / 60., top, braking});
    motion = braking <= speed ? Motion::Braking
             : speed < top    ? Motion::Departing
                              : Motion::Cruise;
    distance += speed / 60.;
    if (distance >= length) {
      leg = 1 - leg;
      speed = distance = 0;
      next(Motion::Opening);
    }
  }
  }
}
double Bus::eta(const Route &r, unsigned stopIndex) const {
  if (leg == stopIndex &&
      (motion == Motion::Dwell || motion == Motion::Opening))
    return (motion == Motion::Dwell ? 0. : double(travel - ticks) / 60.);
  double seconds = (r.legs[leg].back().station - distance) / top +
                   top / acceleration + travel / 60.;
  if (motion == Motion::Dwell)
    seconds += (dwell - ticks + travel) / 60.;
  if (motion == Motion::Opening)
    seconds += (travel - ticks + dwell + travel) / 60.;
  if (motion == Motion::Closing)
    seconds += (travel - ticks) / 60.;
  if (leg == stopIndex)
    seconds += r.legs[1 - leg].back().station / top +
               (dwell + 2 * travel) / 60. + top / acceleration;
  return seconds;
}
V Passenger::seat() const {
  auto row = std::ranges::min_element(
      seatRows, {}, [&](double x) { return std::abs(aisle.x - x); });
  return {*row, aisle.y > .01 ? .68 : -.68, floorZ};
}
void Passenger::adjustSeat() {
  if (seated && sitting < sitDuration)
    ++sitting;
  else if (!seated && sitting)
    --sitting;
  else
    return;
  local = glm::mix(aisle, seat(),
                   glm::smoothstep(0., double(sitDuration), double(sitting)));
}
bool cabinClear(Point q) {
  return q.x > -3.59 && q.x < doorX + doorClearance &&
         (std::abs(q.y) < .29 ||
          (std::abs(q.x - doorX) < doorClearance && q.y > -.92 && q.y < 0));
}

Frame Network::vehicle(Service s, const Trip &t, int car) const {
  auto &l = line(s);
  auto a = l.stops.at(t.leg).platform,
       b = l.stops[(t.leg + 1) % l.stops.size()].platform;
  if (s == Service::B3 && t.leg >= 2) {
    auto &path = ring[t.leg - 2];
    double u = path.back().station * t.fraction;
    auto next =
        std::lower_bound(path.begin() + 1, path.end(), u,
                         [](const auto &v, double d) { return v.station < d; });
    auto &prev = *(next - 1);
    auto dir = normalize(next->p - prev.p);
    return {glm::mix(prev.p, next->p,
                     (u - prev.station) / (next->station - prev.station)),
            {dir, V(-dir.y, dir.x, 0), V(0, 0, 1)}};
  }
  if (s == Service::Metro)
    return metro.pose(std::lerp(a.x, b.x, t.fraction) + car * coach);
  double dir = a.y < 0 ? 1. : -1.;
  double x = std::lerp(a.x, b.x, t.fraction), y = a.y,
         angle = dir > 0 ? 0. : std::numbers::pi;
  if (a.y != b.y) {
    double r = std::abs(y), d = l.edges[t.leg].length * t.fraction;
    double approach = std::abs(b.x - a.x) + 16;
    if (d < approach)
      x = a.x + dir * d;
    else if (d < approach + std::numbers::pi * r) {
      double u = (d - approach) / r;
      x = b.x + dir * (16 + r * sin(u));
      y = a.y * cos(u);
      angle += u;
    } else {
      x = b.x + dir * (l.edges[t.leg].length - d);
      y = b.y;
      angle += std::numbers::pi;
    }
  }
  return {
      {x, y, 0},
      {{cos(angle), sin(angle), 0}, {-sin(angle), cos(angle), 0}, {0, 0, 1}}};
}
} // namespace omg::transport
