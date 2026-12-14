#include "game/hillside/motion.hpp"
#include "engine/hillside/housing_plan.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <stdexcept>

namespace omg::hillside {
namespace {
using P = city::Point;
using Intent = city::home::Intent;
P xy(Point p) {
  return {p.x, p.y};
}
Point at(P p, double z) {
  return {p.x, p.y, z};
}
constexpr double dt = 1. / 60;
constexpr double increment = 1.82 * dt;

// Plan only on the actual standing layer. This helper supplies movement
// directions, never a way to set the player transform or change a door.
template <typename Valid> std::vector<P> path(P start, P goal, Valid free) {
  constexpr int side = 181, mid = side / 2;
  constexpr double unit = .075;
  auto index = [](int i, int j) { return i + side * j; };
  auto point = [](int i) { return P{(i % side - mid) * unit, (i / side - mid) * unit}; };
  auto nearest = [&](P p) {
    return index(std::clamp(mid + int(std::round(p.x / unit)), 0, side - 1),
                 std::clamp(mid + int(std::round(p.y / unit)), 0, side - 1));
  };
  auto startId = nearest(start);
  std::vector<int> previous(side * side, -1);
  std::queue<int> open;
  previous[startId] = startId;
  open.push(startId);
  double best = glm::distance(goal, start);
  int last = startId;
  while (!open.empty()) {
    int id = open.front();
    open.pop();
    auto dist = glm::distance(goal, point(id));
    if (dist < best) {
      best = dist;
      last = id;
    }
    if (dist < .065)
      break;
    for (int i : {id + 1, id - 1, id + side, id - side}) {
      if (i < 0 || i >= side * side || std::abs(i % side - id % side) > 1 ||
          previous[i] != -1)
        continue;
      if (!free(point(i))) {
        previous[i] = -2;
        continue;
      }
      previous[i] = id;
      open.push(i);
    }
  }
  std::vector<P> route;
  for (int i = last; i != startId; i = previous[i]) {
    auto p = point(i);
    if (route.size() >= 2 && glm::length((route[route.size() - 2] - route.back()) -
                                         (route.back() - p)) < 1e-6)
      route.pop_back();
    route.push_back(p);
  }
  std::ranges::reverse(route);
  return route;
}
} // namespace

bool Motion::travel(std::string_view destination, Observer afterTick) {
  auto &s = scene();
  auto tick = [&](Intent in = {}) {
    step(in, dt);
    if (afterTick)
      afterTick(*this);
  };
  auto settle = [&](int ticks = 60) {
    while (ticks-- > 0)
      tick();
  };
  auto pose = [&](Point p) {
    settle();
    lookAt(p);
    tick();
    return standing();
  };
  auto move = [&](P to) {
    for (int i = 0; i < 600; ++i) {
      auto here = xy(feet()), offset = to - here;
      double distance = glm::length(offset);
      if (distance < .001)
        return true;
      Intent in;
      auto forward = facing();
      in.turn = std::atan2(offset.y, offset.x) - std::atan2(forward.y, forward.x);
      in.tilt = -std::asin(std::clamp(forward.z, -1., 1.));
      in.move.y = std::min(distance / increment, 1.);
      tick(in);
      if (glm::distance(here, xy(feet())) < 1e-7)
        return false;
    }
    return false;
  };
  auto seek = [&](P goal, double tolerance = .12) {
    auto z = feet().z;
    for (auto point : path(xy(feet()), goal, [&](P p) { return freeAt(at(p, z)); }))
      if (!move(point))
        return false;
    if (freeAt(at(goal, z)) && glm::distance(xy(feet()), goal) < .12)
      move(goal);
    return glm::distance(xy(feet()), goal) <= tolerance;
  };
  auto trigger = [&](const Portal &p) {
    lookAt(at(xy(p.center), p.center.z + 1.25));
    auto index = std::size_t(&p - s.portals.data());
    if (open(index) == 1.)
      return true;
    if (target() != int(index))
      return false;
    Intent in;
    in.use = true;
    tick(in);
    settle(55);
    return open(index) == 1.;
  };
  auto portal = [&](DoorKind kind) -> const Portal & {
    auto it = std::ranges::find(s.portals, kind, &Portal::kind);
    if (it == s.portals.end())
      throw std::logic_error("missing HillsideHouse portal");
    return *it;
  };
  auto &front = portal(DoorKind::Entry);
  auto e = xy(front.center), forward = xy(front.inward);
  if (!move(e - forward * 1.6))
    return false;
  if (destination == "entry")
    return pose(at(e, 1.25));
  if (!trigger(front) || !move(e + forward * .62))
    return false;
  const P n = xy(s.stairDirection), u{-n.y, n.x};
  auto stair = [&](double a, double b) { return xy(s.stair) + u * a + n * b; };
  auto base = stair(-.65, 2.25), top = stair(.65, 2.25);
  auto midA = stair(-.65, -1.), midB = stair(.65, -1.);
  if (destination == "living") {
    auto sofa = std::ranges::find(s.props, "sofa", &Prop::asset);
    auto focus = sofa == s.props.end() ? xy(s.stair) : xy(sofa->box.center);
    auto tv = std::ranges::find(s.props, "tv_console", &Prop::asset);
    if (!seek(base))
      return false;
    if (tv != s.props.end())
      focus = .58 * focus + .42 * xy(tv->box.center);
    return pose(at(focus, .81));
  }
  if (destination == "flex") {
    // The LDK connects directly to its first multi-use room.
    for (const auto &p : s.portals) {
      if (p.level || p.kind != DoorKind::Interior)
        continue;
      auto c = xy(p.center), dir = xy(p.inward);
      auto contains = [&](const Room &r, P q) {
        auto d = glm::abs(q - xy(r.center));
        return !r.level && d.x < r.half.x && d.y < r.half.y;
      };
      auto flex = std::ranges::find_if(s.rooms, [&](const Room &r) {
        return r.role == home::FLEX && contains(r, c + dir * .18);
      });
      if (flex == s.rooms.end() || !std::ranges::any_of(s.rooms, [&](const Room &r) {
            return r.role == home::LIVING_DINING && contains(r, c - dir * .18);
          }))
        continue;
      if (!seek(c - dir * 1.27, .65) || !trigger(p) || !move(c + dir * .52))
        return false;
      auto item = std::ranges::find_if(
          s.props, [&](const Prop &a) { return a.room == flex->id && a.box.solid; });
      auto center = xy(flex->center);
      auto focus = item != s.props.end() ? xy(item->box.center) : center;
      // Keep the player inside the threshold side of the room; look past
      // the nearest furniture to include the rest of the ensemble.
      if (glm::distance(center, c) > 1.35) {
        auto mark = center - dir * (glm::dot(center - c, dir) - .60);
        seek(mark, .42);
      }
      return pose(at(.78 * focus + .22 * center, .92));
    }
    return false;
  }
  if (!seek(base) || !move(midA) || !move(midB))
    return false;
  if (destination == "stairs")
    return pose(at(top, 2.64));
  if (!move(top) || stats().climbed != 18)
    return false;
  if (destination == "upstairs")
    return pose(at(xy(s.terrace), 4.3));
  auto &slider = portal(DoorKind::Terrace);
  auto entrance = xy(slider.center), inward = xy(slider.inward);
  auto gate = std::ranges::find_if(s.portals, [&](const Portal &p) {
    return p.kind == DoorKind::Interior && p.level == 1 &&
           glm::dot(xy(p.inward), inward) < -.9 &&
           std::abs(glm::dot(xy(p.center) - entrance, P{-inward.y, inward.x})) < .50;
  });
  if (gate == s.portals.end())
    return false;
  auto gateCenter = xy(gate->center);
  if (!seek(gateCenter + inward * 1.03, .25) || !trigger(*gate) ||
      !move(gateCenter - inward * .55) || !move(entrance + inward * .65) ||
      !trigger(slider) || !move(entrance - inward * .99))
    return false;
  if (destination == "terrace") {
    auto table = std::ranges::find(s.props, "patio_table", &Prop::asset);
    auto focus = table == s.props.end() ? xy(s.terrace) : xy(table->box.center);
    auto delta = focus - xy(feet());
    if (glm::length(delta) > 3.1)
      seek(focus - glm::normalize(delta) * 2.95, .25);
    return pose(at(focus, 3.97));
  }
  if (destination != "return")
    return false;
  if (!move(entrance + inward * .65) || !move(gateCenter - inward * .55) ||
      !move(gateCenter + inward * .70) || !seek(top) || !move(midB) || !move(midA) ||
      !move(base))
    return false;
  return pose(at(e, 1.28)) && stats().descended == 18;
}
} // namespace omg::hillside
