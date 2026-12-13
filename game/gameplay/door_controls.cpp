#include "game/gameplay/neighborhood.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city::home {
namespace {
using Kind = DoorEvent::Kind;
constexpr double chime = 1.15;
constexpr double shake = .32;

// Test the segment all the way to the selected point. Exclude the last
// millimetre so that a control fitted flush with a wall remains reachable.
bool occluded(const Plan &plan, Vec start, Vec end) {
  auto segment = end - start;
  for (auto &b : plan.barriers) {
    double lo = 0., hi = .9995;
    for (int axis = 0; axis < 3; ++axis) {
      if (std::abs(segment[axis]) < 1.e-9) {
        if (start[axis] <= b.lo[axis] || start[axis] >= b.hi[axis]) {
          hi = -1.;
          break;
        }
      } else {
        auto l = (b.lo[axis] - start[axis]) / segment[axis];
        auto h = (b.hi[axis] - start[axis]) / segment[axis];
        lo = std::max(lo, std::min(l, h));
        hi = std::min(hi, std::max(l, h));
      }
    }
    if (hi > lo)
      return true;
  }
  return false;
}
} // namespace

Action Neighborhood::action() const {
  auto &p = residents_.at(nearby_).plan;
  if (p.levels.empty())
    return {};
  auto origin = p.local(eye());
  auto forward = p.local(eye() + facing()) - origin;
  Action best{};
  double score = 2.6;
  auto check = [&](Box box, Target which, size_t index, double travel,
                   double bias, double tolerance) {
    auto eyePos = origin, ray = forward;
    // Only the moving slab uses the hinge frame. The empty doorway stays
    // selectable from either side while the panel is parked against a wall.
    auto &front = p.doors.front();
    auto &d = which == Target::Door ? p.doors[index] : front;
    if (travel != 0.) {
      auto angle = -d.angle(travel);
      auto inverse = [angle](Point q) {
        return std::cos(angle) * q + std::sin(angle) * Point(-q.y, q.x);
      };
      eyePos = {d.hinge + inverse(Point(origin) - d.hinge), origin.z};
      ray = {inverse(Point(forward)), forward.z};
    }
    auto delta = box.center() - eyePos;
    auto along = glm::dot(delta, ray);
    if (along <= .03)
      return;
    auto hit = glm::clamp(eyePos + ray * along, box.lo, box.hi);
    // A second projection stabilizes selection near the latch at grazing
    // angles.
    hit =
        glm::clamp(eyePos + ray * glm::dot(hit - eyePos, ray), box.lo, box.hi);
    auto reach = glm::distance(hit, eyePos);
    auto miss = glm::distance(eyePos + ray * reach, hit);
    double rank = miss + .22 * reach + bias;
    if (reach > 2. || miss >= tolerance || rank >= score)
      return;
    if (which == Target::Door) {
      auto local = Vec(d.rotate(Point(hit), travel), hit.z);
      if (occluded(p, origin, local))
        return;
    }
    score = rank;
    best = {which, index, reach};
  };
  auto &state = session_.homes.at(nearby_);
  for (size_t i = 0; i < p.doors.size(); ++i) {
    auto &d = p.doors[i];
    if (room_ != d.from && room_ != d.to)
      continue;
    auto q = state.doors[i];
    check(d.panel(), Target::Door, i, q, 0., .39);
    if (d.angle(q) != 0.)
      check(d.passage(), Target::Door, i, 0., .12, .36);
  }
  if (!room_ && p.powered && origin.y < 0.) {
    auto bell = p.doors.front().bellPosition();
    Vec half{.065, .024, .115};
    check({bell - half, bell + half}, Target::Bell, 0, 0., -.09, .088);
  }
  for (size_t i = 0; i < p.windows.size(); ++i) {
    auto &w = p.windows[i];
    if (w.operable && room_ == w.room)
      check(w.opening, Target::Window, i, 0., 0., .40);
  }
  return best;
}

std::optional<DoorViewer> Neighborhood::viewer() const {
  if (!room_)
    return {};
  auto &p = residents_.at(nearby_).plan;
  auto &front = p.doors.front();
  auto &state = session_.homes.at(nearby_);
  if (front.to != room_ || !front.hasViewer(lots_.at(nearby_).building->use) ||
      state.doors.front() != 0. || state.targetDegrees.front())
    return {};
  auto inside = front.eyepiece();
  auto origin = p.local(eye());
  auto delta = inside - origin;
  auto range = glm::length(delta);
  if (delta.y >= 0. || std::abs(delta.x) > .40 || range > 1.05 ||
      glm::dot(p.world(inside) - eye(), facing()) < .91 * range ||
      occluded(p, origin, inside))
    return {};
  auto outside = inside;
  outside.y = front.closed.lo.y - .011;
  return DoorViewer{p.world(inside), p.world(outside), Vec(-p.y, 0.)};
}

bool Neighborhood::canTurnBolt(Action a) const {
  if (!room_ || peering_ > 0. || a.target != Target::Door || a.index ||
      a.distance > 1.55)
    return false;
  auto &p = residents_.at(nearby_).plan;
  auto &s = session_.homes.at(nearby_);
  return room_ == p.doors.front().to && s.doors.front() == 0. &&
         !s.targetDegrees.front() &&
         p.local(eye()).y > p.doors.front().closed.hi.y;
}

bool Neighborhood::turnBolt() {
  if (!canTurnBolt(action()))
    return false;
  auto &s = session_.homes.at(nearby_);
  s.boltTarget = !s.boltTarget;
  rattled_ = 0;
  return true;
}

double Neighborhood::rattle(Id building) const {
  if (building != rattled_ || session_.seconds >= rattleUntil_)
    return 0.;
  double t = session_.seconds - (rattleUntil_ - shake);
  return Door::ease(t / .055) * Door::ease((.14 - t) / .085) +
         .64 * Door::ease((t - .14) / .055) * Door::ease((.29 - t) / .095);
}

bool Neighborhood::use(int notches) {
  if (peering_ > 0.)
    return false;
  auto a = action();
  if (a.target == Target::None || (notches && a.target != Target::Door))
    return false;
  auto &s = session_.homes.at(nearby_);
  if (a.target == Target::Door) {
    if (!a.index && s.locked()) {
      if (rattled_ != nearby_ || session_.seconds >= rattleUntil_) {
        auto &p = residents_.at(nearby_).plan;
        auto &front = p.doors.front();
        events_.push_back(
            {Kind::Rattle, front.id, true, p.world(front.spindle())});
        rattleUntil_ = session_.seconds + shake;
        rattled_ = nearby_;
      }
      return false;
    }
    auto &target = s.targetDegrees[a.index];
    if (notches) {
      auto value = int(target) + std::clamp(notches, -9, 9) * int(Door::notch);
      target = unsigned(std::clamp(value, 0, int(Door::full)));
    } else
      target = target ? 0 : Door::full;
  } else if (a.target == Target::Bell) {
    if (session_.seconds < bellReady_)
      return false;
    auto &p = residents_.at(nearby_).plan;
    auto &door = p.doors.front();
    events_.push_back(
        {Kind::Bell, door.id, true, p.world(door.bellPosition())});
    lastBell_ = nearby_;
    bellReady_ = session_.seconds + chime;
  } else
    s.windows[a.index] = !s.windows[a.index];
  return true;
}

double Neighborhood::bellPress(Id building) const {
  if (!building || lastBell_ != building)
    return 0.;
  double t = session_.seconds - (bellReady_ - chime);
  return Door::ease(t / .085) * Door::ease((.34 - t) / .135);
}

void Neighborhood::doors(double dt) {
  for (auto &[id, state] : session_.homes) {
    auto &p = residents_.at(id).plan;
    auto feet = p.local(session_.feet);
    auto goal = double(state.boltTarget);
    if (state.deadbolt != goal) {
      auto travel = dt / .243;
      auto remaining = goal - state.deadbolt;
      if (std::abs(remaining) <= travel) {
        state.deadbolt = goal;
        auto &d = p.doors.front();
        events_.push_back({state.boltTarget ? Kind::Lock : Kind::Unlock, d.id,
                           true, p.world(d.cylinder())});
      } else
        state.deadbolt += std::copysign(travel, remaining);
    }
    for (size_t i = 0; i < state.doors.size(); ++i) {
      auto &open = state.doors[i];
      auto &d = p.doors[i];
      auto target = Door::travel(state.targetDegrees[i]);
      if (open == target) {
        if (!blocked_.empty())
          blocked_.erase(d.id);
        if (!swinging_.empty())
          swinging_.erase(d.id);
        continue;
      }
      double step = dt / (d.from ? .72 : .86);
      if (target > 0. && target < 1.)
        step *= std::clamp(std::sqrt(std::abs(target - open) / .084), .22, 1.);
      auto next = std::abs(target - open) <= step
                      ? target
                      : open + std::copysign(step, target - open);
      auto emit = [&](Kind k) {
        auto pin = d.spindle();
        auto pos = k == Kind::Swing ? d.hinge : d.rotate(Point(pin), open);
        events_.push_back({k, d.id, !d.from, p.world(Vec(pos, pin.z))});
      };
      if (nearby_ == id && !doorClear(d, open, next, feet)) {
        if (blocked_.insert(d.id).second)
          emit(Kind::Obstructed);
        swinging_.erase(d.id);
        // Stop when opening against an occupant. A closing leaf backs
        // away instead of pinning them between the panel and the jamb.
        if (next < open)
          state.targetDegrees[i] = Door::full;
        continue;
      }
      blocked_.erase(d.id);
      if (open == 0.)
        emit(Kind::Release);
      if (std::max(next, open) > Door::released &&
          swinging_.insert(d.id).second)
        emit(Kind::Swing);
      open = next;
      if (open == target) {
        swinging_.erase(d.id);
        if (open == 1. || open == 0.)
          emit(open == 1. ? Kind::Stop : Kind::Latch);
      }
    }
  }
}
} // namespace omg::city::home
