#include "game/hillside/motion.hpp"
#include "engine/persistence/world_save.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace omg::hillside {
namespace {
namespace walk = city::home;
using V = walk::Vec;
using P = city::Point;
using Sound = walk::DoorEvent::Kind;
constexpr double story = 3.05, eyeHeight = 1.60;
V cv(Point p) {
  return {p.x, p.y, p.z};
}
Point cv(V p) {
  return {p.x, p.y, p.z};
}
P front(double a) {
  return {std::cos(a), std::sin(a)};
}
P perp(P p) {
  return {-p.y, p.x};
}
P xy(Point p) {
  return {p.x, p.y};
}

walk::OrientedBody collider(const Box &b) {
  auto h = cv(b.half);
  if (b.pitch) {
    // Conservative vertical prism of a tilted rail segment.
    const auto c = std::abs(std::cos(b.pitch)), s = std::abs(std::sin(b.pitch));
    h = {h.x, c * h.y + s * h.z, c * h.z + s * h.y};
  }
  const V z{0, 0, b.center.z};
  return {{z - h, z + h}, xy(b.center), b.yaw};
}
walk::Box axisAligned(const Box &b) {
  const auto c = cv(b.center), h = cv(b.half);
  return {c - h, c + h};
}

bool intersects(const Box &a, const Box &b) {
  if (std::abs(a.center.z - b.center.z) >= a.half.z + b.half.z - 1e-6)
    return false;
  const auto d = xy(a.center) - xy(b.center);
  const auto ax = front(a.yaw), bx = front(b.yaw);
  const auto reach = [](P n, P u, Point h) {
    return std::abs(glm::dot(n, u)) * h.x + std::abs(glm::dot(n, perp(u))) * h.y;
  };
  for (P axis : {ax, perp(ax), bx, perp(bx)})
    if (std::abs(glm::dot(d, axis)) >=
        reach(axis, ax, a.half) + reach(axis, bx, b.half) - 1e-6)
      return false;
  return true;
}

// Ray in the leaf/prop frame. t in [0,1] is the entire line of sight.
bool occludes(const walk::OrientedBody &body, V a, V b) {
  const auto u = front(body.yaw), v = perp(u);
  const auto p = P(a) - body.origin, q = P(b) - body.origin;
  V start{glm::dot(p, u), glm::dot(p, v), a.z};
  V delta = V{glm::dot(q, u), glm::dot(q, v), b.z} - start;
  double lo = 0, hi = .999;
  for (int i = 0; i < 3; ++i) {
    if (std::abs(delta[i]) < 1e-9) {
      if (start[i] <= body.local.lo[i] || start[i] >= body.local.hi[i])
        return false;
    } else {
      auto x = (body.local.lo[i] - start[i]) / delta[i];
      auto y = (body.local.hi[i] - start[i]) / delta[i];
      lo = std::max(lo, std::min(x, y));
      hi = std::min(hi, std::max(x, y));
    }
    if (hi <= lo)
      return false;
  }
  return true;
}

struct Leaf {
  Portal portal;
  // Reuse the engine's hinge, latch and sweep in a canonical local Y-width
  // frame. Do not let exterior classification clamp width to the legacy 1.01 m
  // entry or force a slider to rotate around a pin.
  walk::Door hinge;
  walk::DoorTravel travel;
  double progress{}, goal{}, slide{};
  P u, n;
  explicit Leaf(const Portal &p)
      : portal(p), u{p.inward.y, -p.inward.x}, n(xy(p.inward)) {
    hinge.from = 1;
    hinge.closed = {{-.020, -p.width * .5, p.center.z},
                    {.020, p.width * .5, p.center.z + p.height}};
  }
  void pin(int side, int intoRoom) {
    // Room for the long edge of a 40 mm panel to clear its jamb at every
    // intermediate angle: hypot(44-6,20) < 44 mm.
    hinge.hinge = {0., side * (portal.width * .5 - .044)};
    hinge.sweep = -side * intoRoom * std::numbers::pi * .5;
  }
  V fromLocal(V p, double f) const {
    auto xyPos = hinge.rotate(P(p), f);
    return {xy(portal.center) + u * xyPos.y - n * xyPos.x, p.z};
  }
  Box box(double f, bool handle = false) const {
    if (slide) {
      auto c = xy(portal.center) - n * .148 + u * (slide * walk::Door::ease(f));
      return {cv(V(c, portal.center.z + portal.height * .5)),
              {portal.width * .5 - .005, .020, portal.height * .5 - .012},
              std::atan2(u.y, u.x),
              "glazing",
              true,
              false};
    }
    auto b = hinge.bodies()[handle ? 1 : 0];
    auto h = b.size() * .5;
    return {cv(fromLocal(b.center(), f)),
            {h.y, h.x, h.z},
            std::atan2(u.y, u.x) + hinge.angle(f),
            "door",
            true,
            false};
  }
  bool clear(V feet, double next) const {
    auto p = P(feet) - xy(portal.center);
    if (!slide)
      return walk::doorClear(hinge, progress, next,
                             {-glm::dot(p, n), glm::dot(p, u), feet.z});
    // In the track frame the exact swept volume is a single longer box.
    auto start = box(progress), end = box(next);
    if (feet.z + walk::bodyHeight <= start.center.z - start.half.z ||
        feet.z >= start.center.z + start.half.z)
      return true;
    auto shift = xy(end.center) - xy(start.center);
    auto rel = P(feet) - xy(start.center) - shift * .5;
    auto x = std::max(0., std::abs(glm::dot(rel, u)) - start.half.x -
                              .5 * glm::length(shift));
    auto y = std::max(0., std::abs(glm::dot(rel, n)) - start.half.y);
    return x * x + y * y >= walk::bodyRadius * walk::bodyRadius;
  }
  void choose(const SceneData &scene) {
    if (portal.kind == DoorKind::Terrace) {
      double along = glm::dot(xy(scene.terrace) - xy(portal.center), u);
      slide = std::copysign(portal.width + .025, along);
      return;
    }
    // Prefer pushing into the destination room. Select handing before play,
    // checking both sides of the opening against nearby furnished volumes.
    auto nearby = [&](const Box &b) {
      if (!b.solid || b.walkable || b.center.z + b.half.z <= portal.center.z + .012 ||
          b.center.z - b.half.z >= portal.center.z + portal.height)
        return false;
      auto r = portal.width + .10 + std::hypot(b.half.x, b.half.y);
      return glm::distance(xy(portal.center), xy(b.center)) < r;
    };
    std::vector<const Box *> candidates;
    for (auto &p : scene.props)
      if (nearby(p.box))
        candidates.push_back(&p.box);
    for (auto &b : scene.shell)
      if (nearby(b))
        candidates.push_back(&b);
    int best = std::numeric_limits<int>::max(), side = -1, dir = 1;
    int prefer = 1;
    if (portal.kind == DoorKind::Entry) {
      // A leaf that fits physically can nevertheless trap an entrant
      // between the door, a chair and the dining group. Swing onto the
      // stoop if the inner approach has no through clearance.
      const auto c = xy(portal.center) + n * .88;
      Box bay{{c.x, c.y, portal.center.z + .90},
              {portal.width * .5 + .53, .88, .90},
              std::atan2(u.y, u.x),
              {},
              false,
              false};
      for (const auto &p : scene.props)
        if (p.box.solid && intersects(bay, p.box))
          prefer = -1;
    }
    for (int direction : {prefer, -prefer})
      for (int sign : {-1, 1}) {
        pin(sign, direction);
        int score = 0;
        for (unsigned step = 0; step <= 30; ++step) {
          auto f = walk::Door::travel(step * 3);
          auto panel = box(f), handle = box(f, true);
          for (auto b : candidates) {
            if (intersects(panel, *b))
              score += 10;
            if (intersects(handle, *b))
              ++score;
          }
        }
        if (!score)
          return;
        if (score < best) {
          best = score;
          side = sign;
          dir = direction;
        }
      }
    pin(side, dir);
  }
};
} // namespace

struct Motion::State {
  const SceneData &scene;
  walk::Plan plan;
  std::vector<walk::OrientedBody> bodies;
  std::size_t fixed{}, entry{};
  std::vector<Leaf> panels;
  std::vector<walk::DoorEvent> events;
  V position{};
  double yaw{}, pitch{}, eyeZ{};
  bool bolt{}, peek{}, obstruction{};
  TravelStats stats;

  explicit State(const SceneData &s) : scene(s) {
    for (const auto &b : s.shell) {
      if (b.walkable) {
        auto a = axisAligned(b);
        // The structural stringer/stoop beneath a finish is part of its
        // support, never an additional unclimbable obstacle at this edge.
        if (b.material == "timber")
          a.lo.z = a.hi.z - .225;
        if (b.material == "terrace" && a.hi.z < .1)
          a.lo.z = -.82;
        plan.surfaces.push_back(a);
      } else if (b.solid && b.material != "stair" && b.material != "timber" &&
                 !(b.material == "foundation" && b.half.x < 1. && b.half.y < 1.)) {
        if (!b.yaw && !b.pitch) {
          auto a = axisAligned(b);
          // Where the lower flight's lintel touches the upper slab, the pair
          // forms a single support. Preserve its underside for head clearance;
          // do not let the concealed lintel stop the toe 10 mm before riser 17.
          const auto slab = std::ranges::find_if(s.walkSurfaces, [&](const Box &deck) {
            if (deck.material != "floor" || b.material != "innerwall")
              return false;
            auto plate = axisAligned(deck);
            return std::abs(a.hi.z - plate.lo.z) < 1e-7 &&
                   glm::all(glm::greaterThanEqual(P(a.lo), P(plate.lo) - 1e-7)) &&
                   glm::all(glm::lessThanEqual(P(a.hi), P(plate.hi) + 1e-7));
          });
          if (slab != s.walkSurfaces.end()) {
            a.hi.z = slab->center.z + slab->half.z;
            plan.surfaces.push_back(a);
          } else
            plan.barriers.push_back(a);
        } else
          bodies.push_back(collider(b));
      }
    }
    for (const auto &p : s.props)
      if (p.box.solid)
        bodies.push_back(collider(p.box));
    fixed = bodies.size();
    entry = s.portals.size();
    for (const auto &p : s.portals) {
      if (p.kind == DoorKind::Entry)
        entry = panels.size();
      panels.emplace_back(p);
      panels.back().choose(s);
    }
    if (entry == panels.size() || !s.terrainHeight)
      throw std::invalid_argument("HillsideHouse needs an entry and surveyed terrain");
    sync();
    auto q = xy(s.entry) - 3.25 * xy(s.entryDirection);
    position = {q, s.terrainHeight(q.x, q.y)};
    eyeZ = position.z + eyeHeight;
    yaw = std::atan2(s.entryDirection.y, s.entryDirection.x);
    if (!walk::canStand(collision(), position))
      throw std::invalid_argument("HillsideHouse spawn obstructed");
  }
  walk::Collision collision() const {
    return {plan,   {},
            {},     [this](P q) {return scene.terrainHeight(q.x,q.y); },
            bodies, 2. * story / 18. + 1e-7};
  }
  void sync() {
    bodies.resize(fixed);
    for (const auto &l : panels) {
      bodies.push_back(collider(l.box(l.progress)));
      if (!l.slide)
        bodies.push_back(collider(l.box(l.progress, true)));
    }
  }
  V facing() const { return {front(yaw) * std::cos(pitch), std::sin(pitch)}; }
  V eye() const { return {P(position), eyeZ}; }
  bool visible(V to, std::size_t skip) const {
    for (const auto &b : plan.barriers)
      if (occludes({b, {}, 0}, eye(), to))
        return false;
    for (const auto &b : plan.surfaces)
      if (occludes({b, {}, 0}, eye(), to))
        return false;
    for (std::size_t i = 0; i < fixed; ++i)
      if (occludes(bodies[i], eye(), to))
        return false;
    for (std::size_t i = 0; i < panels.size(); ++i)
      if (i != skip && occludes(collider(panels[i].box(panels[i].progress)), eye(), to))
        return false;
    return true;
  }
  int target() const {
    int best = -1;
    double rank = 1e9;
    for (std::size_t i = 0; i < panels.size(); ++i) {
      const auto &l = panels[i];
      // Either the moving leaf or the clear portal stays usable from both
      // sides. This also lets the player close a fully parked glass slider.
      for (auto b : {l.box(l.progress), l.box(0)}) {
        auto ray = facing();
        auto along = glm::dot(cv(b.center) - eye(), ray);
        if (along <= .015 || along > 3.)
          continue;
        auto u = front(b.yaw);
        V hit;
        for (int k = 0; k < 2; ++k) {
          auto sample = eye() + ray * along;
          auto d = P(sample) - xy(b.center);
          auto at = xy(b.center) + u * std::clamp(glm::dot(d, u), -b.half.x, b.half.x) +
                    perp(u) * std::clamp(glm::dot(d, perp(u)), -b.half.y, b.half.y);
          hit = {at, std::clamp(sample.z, b.center.z - b.half.z, b.center.z + b.half.z)};
          along = glm::dot(hit - eye(), ray);
        }
        double reach = glm::distance(eye(), hit);
        double miss = glm::distance(eye() + ray * along, hit);
        auto score = miss + .20 * reach;
        if (reach <= 2. && miss < .30 && score < rank && visible(hit, i)) {
          best = static_cast<int>(i);
          rank = score;
        }
      }
    }
    return best;
  }
  bool insideEntry() const {
    auto &d = panels[entry];
    return d.progress == 0 && d.goal == 0 &&
           glm::dot(P(position) - xy(d.portal.center), d.n) > .085 &&
           target() == int(entry);
  }
  bool viewer() const {
    auto &d = panels[entry];
    auto lens = cv(d.portal.center) + V(0, 0, walk::Door::viewerHeight);
    auto delta = lens - eye();
    return glm::length(delta) < 1.05 && std::abs(glm::dot(P(delta), d.u)) < .4 &&
           glm::dot(delta, facing()) > .91 * glm::length(delta) && insideEntry();
  }
  void emit(const Leaf &leaf, Sound kind) {
    events.push_back({kind, std::uint64_t(&leaf - panels.data()) + 1,
                      leaf.portal.kind == DoorKind::Entry,
                      cv(leaf.portal.center) + V{0, 0, leaf.portal.height * .5}});
  }
  void animate(double dt) {
    bool changed = false;
    for (auto &l : panels) {
      if (l.progress == l.goal)
        continue;
      auto step = dt / (l.portal.kind == DoorKind::Interior ? .72 : .86);
      auto next = l.progress + std::clamp(l.goal - l.progress, -step, step);
      const auto sound = [&](Sound kind) { emit(l, kind); };
      if (!l.clear(position, next)) {
        l.travel.blocked(sound);
        obstruction = true;
        if (next < l.progress) {
          ++stats.blockedClosures;
          l.goal = 1.;
        }
      } else {
        changed = true;
        if (next == 1.)
          ++stats.opened;
        l.travel.moved(l.progress, next, l.goal, l.slide ? 0. : walk::Door::released, sound);
        l.progress = next;
      }
    }
    if (changed)
      sync();
  }
  void step(walk::Intent in, double dt) {
    if (!(dt > 0. && dt <= .1) || !std::isfinite(glm::length(in.move)) ||
        !std::isfinite(in.turn) || !std::isfinite(in.tilt))
      throw std::invalid_argument("invalid HillsideHouse walk input");
    events.clear();
    ++stats.ticks;
    obstruction = false;
    peek = in.lookThrough && viewer();
    if (peek)
      return;
    yaw = std::remainder(yaw + in.turn, 2. * std::numbers::pi);
    pitch = std::clamp(pitch + in.tilt, -1.4, 1.4);
    if (in.bolt) {
      if (insideEntry() && glm::distance(P(position), xy(scene.entry)) <= 1.55) {
        bolt = !bolt;
        emit(panels[entry], bolt ? Sound::Lock : Sound::Unlock);
      }
    } else if (in.use || in.doorNotches) {
      const int index = target();
      if (index >= 0) {
        auto &l = panels[index];
        if (std::size_t(index) == entry && bolt) {
          obstruction = true;
          emit(l, Sound::Rattle);
        } else if (in.use)
          l.goal = l.goal > 0 ? 0. : 1.;
        else {
          auto degrees = 90. * (l.slide ? l.goal
                                        : std::abs(l.hinge.angle(l.goal)) /
                                              (std::numbers::pi * .5));
          auto goal = std::clamp(
              int(std::lround(degrees)) + std::clamp(in.doorNotches, -9, 9) * 10, 0, 90);
          l.goal = l.slide ? goal / 90. : walk::Door::travel(unsigned(goal));
        }
      }
    }
    animate(dt);
    auto f = front(yaw);
    auto velocity =
        (f * in.move.y - perp(f) * in.move.x) / std::max(1., glm::length(in.move));
    if (glm::length(velocity) > 1e-9) {
      auto next =
          walk::walk(collision(), position, velocity * (dt * (in.run ? 3.85 : 1.82)));
      auto dz = next.z - position.z;
      stats.pathLength += glm::distance(next, position);
      stats.maxRise = std::max(stats.maxRise, std::abs(dz));
      if (std::abs(std::abs(dz) - story / 18.) < 1e-6 &&
          std::min(position.z, next.z) > -1e-6) {
        if (dz > 0)
          ++stats.climbed;
        else
          ++stats.descended;
      }
      position = next;
    }
    eyeZ += (position.z + eyeHeight - eyeZ) * (-std::expm1(-14. * dt));
  }
};

Motion::Motion(const SceneData &s) : state_(std::make_unique<State>(s)) {}
Motion::Motion(Motion &&) noexcept = default;
Motion &Motion::operator=(Motion &&) noexcept = default;
Motion::~Motion() = default;
void Motion::step(city::home::Intent in, double dt) {
  state_->step(in, dt);
}
std::span<const walk::DoorEvent> Motion::events() const { return state_->events; }
int Motion::floor() const { return state_->position.z + 1e-7 >= story ? 1 : 0; }
double Motion::opening() const {
  double widest{};
  for (const auto &l : state_->panels)
    if (l.portal.kind != DoorKind::Interior)
      widest = std::max(widest, l.slide ? walk::Door::ease(l.progress)
                                        : std::abs(std::sin(l.hinge.angle(l.progress))));
  return widest;
}
std::vector<planet::SavedDoor> Motion::saveDoors() const {
  std::vector<planet::SavedDoor> result;
  result.reserve(state_->panels.size());
  for (const auto &l : state_->panels)
    result.push_back({l.progress, l.goal, l.portal.kind == DoorKind::Entry && state_->bolt});
  return result;
}
void Motion::restoreDoors(std::span<const planet::SavedDoor> doors) {
  if (doors.size() != state_->panels.size())
    throw std::invalid_argument("saved door count differs from house");
  for (std::size_t i = 0; i < doors.size(); ++i) {
    auto &l = state_->panels[i];
    if (doors[i].locked && i != state_->entry)
      throw std::invalid_argument("saved lock on house door without bolt");
    l.progress = doors[i].progress;
    l.goal = doors[i].target;
    l.travel = {};
  }
  state_->bolt = doors[state_->entry].locked;
  state_->sync();
}
Point Motion::streetAnchor() const {
  const auto q=xy(scene().entry)-3.25*xy(scene().entryDirection);
  return {q.x,q.y,scene().terrainHeight(q.x,q.y)};
}
double Motion::streetSurface(Point p) const { return scene().terrainHeight(p.x,p.y); }
bool Motion::adopt(Point feet, Point facing) {
  if (!freeAt(feet)) return false;
  state_->position=cv(feet);
  state_->eyeZ=feet.z+eyeHeight;
  stopPeering();
  lookAt(cv(state_->eye()+cv(facing)));
  return true;
}
void Motion::lookAt(Point p) {
  auto delta = cv(p) - state_->eye();
  state_->yaw = std::atan2(delta.y, delta.x);
  state_->pitch = std::clamp(std::atan2(delta.z, glm::length(P(delta))), -1.4, 1.4);
}
Point Motion::feet() const {
  return cv(state_->position);
}
Point Motion::eye() const {
  if (peeking())
    return cv(cv(scene().entry) - cv(scene().entryDirection) * .13 +
              V(0, 0, walk::Door::viewerHeight));
  return cv(state_->eye());
}
Point Motion::facing() const {
  return peeking() ? cv(-cv(scene().entryDirection)) : cv(state_->facing());
}
int Motion::target() const {
  return state_->target();
}
bool Motion::locked() const {
  return state_->bolt;
}
bool Motion::peeking() const {
  return state_->peek;
}
bool Motion::blocked() const {
  return state_->obstruction;
}
bool Motion::standing() const {
  return walk::canStand(state_->collision(), state_->position);
}
void Motion::stopPeering() {
  state_->peek = false;
}
Box Motion::leaf(std::size_t i) const {
  auto &l = state_->panels.at(i);
  return l.box(l.progress);
}
double Motion::open(std::size_t i) const {
  return state_->panels.at(i).progress;
}
int Motion::hingeSign(std::size_t i) const {
  auto &l = state_->panels.at(i);
  return l.slide ? 0 : l.hinge.hinge.y < 0 ? -1 : 1;
}
const TravelStats &Motion::stats() const {
  return state_->stats;
}
const SceneData &Motion::scene() const {
  return state_->scene;
}
bool Motion::freeAt(Point p) const {
  return walk::canStand(state_->collision(), cv(p));
}
} // namespace omg::hillside
