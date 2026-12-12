#include "engine/settlement/interior.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city::home {
namespace {
constexpr double partition = partitionThickness, doorWidth = .81,
                 coreWidth = 2.40;
constexpr double tolerance = .00001;
constexpr double going = .27;
constexpr double maxRise = .18;
constexpr double porchLanding = .78, porchTread = .32;
struct Porch {
  int count;
  double rise, depth, foundation;
};
void add(std::vector<Box> &out, Vec lo, Vec hi) {
  if (glm::all(glm::greaterThan(hi - lo, Vec(tolerance))))
    out.push_back({lo, hi});
}
Id hallId(Id floor) { return derive(floor, 971); }

// A shared stairwell must clear the tightest setback on every storey.
// The flights meet on a rear landing. Neither a plane under the upper
// storey nor an invisible ramp spans the void.
void flights(Plan &p, unsigned k, double mid, double rear, unsigned count,
             double landingDepth) {
  auto &a = p.levels[k], &b = p.levels[k + 1];
  double z = a.inside.lo.z, top = b.inside.lo.z;
  double rise = (top - z) / (2 * count);
  double turn = rear - landingDepth, start = turn - (count - 1) * going;
  double x0 = mid - coreWidth * .5, x1 = mid + coreWidth * .5;
  p.stairs.push_back({hallId(a.id),
                      hallId(b.id),
                      {{x0, start, z}, {x1, rear, top}},
                      turn,
                      count});
  auto slab = [&](double l, double r, double y0, double y1, double h) {
    add(p.surfaces, {l, y0, h - .145}, {r, y1, h});
  };
  for (unsigned i = 0; i + 1 < count; ++i) {
    double y = start + going * i;
    slab(mid, x1, y, y + going, z + (i + 1) * rise);
    slab(x0, mid, y, y + going, top - (i + 1) * rise);
  }
  slab(x0, x1, turn, rear, (top + z) * .5);
  // Center balustrade. Side parapets are needed where the stair core
  // does not reach a partition (compact or stepped floor plate).
  add(p.barriers, {mid - .047, start, z}, {mid + .047, turn, top + .02});
  for (double x : {x0, x1})
    add(p.barriers, {x - .034, start, z}, {x + .034, rear, top + 1.0});
  if (k == 0)
    add(p.barriers, {x0, start, z}, {mid, start + .09, z + 1.05});
  if (k + 2 == p.levels.size())
    add(p.barriers, {mid, start, top}, {x1, start + .09, top + 1.05});
  add(p.barriers, {x0, rear - .065, z}, {x1, rear, top + 1.05});
}

void slab(Plan &p, unsigned k, Box outside) {
  auto &a = outside.lo, &b = outside.hi;
  auto put = [&](double x0, double y0, double x1, double y1) {
    add(p.surfaces, {x0, y0, a.z - .20}, {x1, y1, a.z});
  };
  if (!k)
    return put(a.x, a.y, b.x, b.y);
  auto &w = p.stairs[k - 1].well;
  put(a.x, a.y, b.x, w.lo.y);
  put(a.x, w.hi.y, b.x, b.y);
  put(a.x, w.lo.y, w.lo.x, w.hi.y);
  put(w.hi.x, w.lo.y, b.x, w.hi.y);
}

// Leave the same cut in both the contact skin and the rendered wall.
// Windows retain a full-height fall barrier. Door leaves are dynamic.
void skin(Plan &p, unsigned k, Box outer) {
  auto &b = p.barriers;
  auto [lo, hi] = outer;
  auto t = p.thickness;
  add(b, {lo.x, lo.y + t, lo.z}, {lo.x + t, hi.y, hi.z});
  add(b, {hi.x - t, lo.y + t, lo.z}, hi);
  add(b, {lo.x + t, hi.y - t, lo.z}, {hi.x - t, hi.y, hi.z});
  if (k) {
    add(b, lo, {hi.x, lo.y + t, hi.z});
    return;
  }
  auto door = p.doors.front().passage();
  add(b, lo, {door.lo.x, lo.y + t, hi.z});
  add(b, {door.hi.x, lo.y, lo.z}, {hi.x, lo.y + t, hi.z});
  add(b, {door.lo.x, lo.y, door.hi.z}, {door.hi.x, lo.y + t, hi.z});
}

Purpose program(Use use, unsigned k, bool right, bool back, bool single) {
  if (use == Use::Shop && !k)
    return back ? Purpose::Kitchen : Purpose::Shop;
  if (use == Use::Office || use == Use::Civic)
    return back ? Purpose::Study : Purpose::Office;
  if (single) {
    if (!right)
      return back ? Purpose::Kitchen : Purpose::Living;
    return back ? Purpose::Bath : Purpose::Bedroom;
  }
  if (!k)
    return back ? (right ? Purpose::Bath : Purpose::Kitchen)
                : (right ? Purpose::Study : Purpose::Living);
  if (back)
    return right ? Purpose::Bath : Purpose::Study;
  return Purpose::Bedroom;
}

void wing(Plan &p, Use use, Room hall, bool right, double limit) {
  auto k = hall.floor;
  auto &level = p.levels[k];
  auto [a, b] = level.inside;
  double x = right ? hall.clear.hi.x + partition * .5
                   : hall.clear.lo.x - partition * .5;
  if (right)
    a.x = x + partition * .5;
  else
    b.x = x - partition * .5;
  if (b.x - a.x < 1.15)
    return;
  // The second doorway always precedes the first riser, even on deep lots.
  double split = std::min(glm::mix(a.y, b.y, .52), limit - 1.58);
  bool two = split - a.y >= 3.05 && b.y - split >= 3.;
  if (two)
    add(p.barriers, {a.x, split - partition * .5, a.z},
        {b.x, split + partition * .5, b.z});
  for (int i = 0; i < 1 + int(two); ++i) {
    double y0 = i ? split + partition * .5 : a.y;
    double y1 = !i && two ? split - partition * .5 : b.y;
    auto id = derive(level.id, 971, 1 + 2 * int(right) + i);
    auto function = program(use, k, right, i, p.levels.size() == 1);
    p.rooms.push_back({id, k, function, {{a.x, y0, a.z}, {b.x, y1, b.z}}});
    auto edge = std::min(limit, y1);
    // Park the open leaf along the short return wall, clear of the
    // circulation lane. Back rooms hinge on the opposite end of the cut.
    double mid = i ? y0 + .18 + doorWidth * .5 : edge - .18 - doorWidth * .5;
    double bottom = mid - doorWidth * .5, top = mid + doorWidth * .5;
    double l = x - partition * .5, r = x + partition * .5;
    // Partition extends across the end of the cross wall.
    add(p.barriers, {l, y0 - (i ? partition : 0.), a.z}, {r, bottom, b.z});
    add(p.barriers, {l, top, a.z}, {r, y1, b.z});
    add(p.barriers, {l, bottom, a.z + 2.14}, {r, top, b.z});
    auto side = right ? 1. : -1.;
    auto face = x + side * (.5 * partition - .022);
    p.doors.push_back(
        {derive(id, 972),
         hall.id,
         id,
         {{face - .022, bottom, a.z}, {face + .022, top, a.z + 2.14}},
         {x + side * (.5 * partition + .007), i ? bottom + .006 : top - .006},
         side * (i ? -1. : 1.) * std::numbers::pi / 2.});
  }
}

void glazing(Plan &p, const Envelope &e) {
  for (auto &o : e.windows) {
    auto a = p.local(o.corners[0]), b = p.local(o.corners[2]);
    unsigned u = o.wall % 2, v = 1 - u;
    for (auto &r : p.rooms) {
      if (r.floor != o.floor)
        continue;
      auto &level = p.levels[r.floor].inside;
      bool high = o.wall == 1 || o.wall == 2;
      double edge = high ? level.hi[v] : level.lo[v];
      if (std::abs((high ? r.clear.hi[v] : r.clear.lo[v]) - edge) > tolerance)
        continue;
      Box w{glm::min(a, b), glm::max(a, b)};
      w.lo[u] = std::max(w.lo[u], r.clear.lo[u] + .10);
      w.hi[u] = std::min(w.hi[u], r.clear.hi[u] - .10);
      w.lo[v] = edge - (high ? 0. : p.thickness);
      w.hi[v] = w.lo[v] + p.thickness;
      w.hi.z = std::min(w.hi.z, level.hi.z - .10);
      if (w.size()[u] < .38 || w.size().z < .45)
        continue;
      p.windows.push_back(
          {derive(o.id, 973, r.id), r.id, o.wall, w, o.operable});
    }
  }
}

std::optional<Plan> assemble(const Envelope &e, Porch porch) {
  if (!e.building || e.footprint.size() != 4 || e.floors.empty() ||
      !e.entrance.id || e.entrance.wall != 0 || e.entrance.floor ||
      !(e.wallThickness >= .12 && e.wallThickness <= .50) ||
      e.use == Use::Factory)
    return {};
  Plan p;
  p.building = e.building;
  p.origin = Vec(e.footprint[0], e.floors.front().base);
  p.x = glm::normalize(e.footprint[1] - e.footprint[0]);
  p.y = {-p.x.y, p.x.x};
  p.thickness = e.wallThickness;
  auto &power = e.services[unsigned(Utility::Power)];
  p.powered = power && power->served > 0.;
  auto t = p.thickness;
  Point low{}, high{1.e6, 1.e6};
  double height = e.floors.front().ceiling - e.floors.front().base + .20;
  if (!(height >= 2.95 && height <= 5.5))
    return {};
  for (auto &f : e.floors) {
    if (!f.id || f.inside.size() != 4 || !f.courtyard.empty())
      return {};
    auto a = p.local(Vec(f.inside[0], f.base)),
         b = p.local(Vec(f.inside[2], f.ceiling));
    if (!(b.x - a.x >= 4.1 && b.y - a.y >= 4.1 &&
          std::abs(a.z - height * p.levels.size()) < tolerance &&
          std::abs(b.z - a.z + .20 - height) < tolerance &&
          glm::distance(Point(p.local(Vec(f.inside[1], f.base))),
                        Point(b.x, a.y)) < tolerance &&
          glm::distance(Point(p.local(Vec(f.inside[3], f.base))),
                        Point(a.x, b.y)) < tolerance))
      return {};
    low = glm::max(low, Point(a));
    high = glm::min(high, Point(b));
    p.levels.push_back({f.id, {a, b}});
  }
  auto l = p.local(e.entrance.corners[0]), r = p.local(e.entrance.corners[2]);
  if (!(r.x - l.x >= 1. && r.z > 2. && std::abs(l.z) < tolerance &&
        high.x - low.x >= coreWidth))
    return {};
  double doorX = (l.x + r.x) * .5;
  double mid =
      std::clamp(doorX, low.x + coreWidth * .5, high.x - coreWidth * .5);
  // On a narrow plot move the core sideways, retaining one usable wing
  // instead of two slivers. Keep the entire entrance within the hall.
  if (high.x - low.x < coreWidth + 2. * (1.30 + partition)) {
    const double offset =
        std::min(l.x + coreWidth * .5 - .06, high.x - coreWidth * .5);
    if (offset - low.x >= coreWidth * .5 + partition + 1.30)
      mid = offset;
  }
  if (l.x < mid - coreWidth * .5 + .04 || r.x > mid + coreWidth * .5 - .04)
    return {};
  // Hang the main leaf on the inner reveal so it opens into the hall.
  auto entry = Box{{l.x, t - .058, 0.}, {r.x, t, r.z}};
  Door front{e.entrance.id, 0, hallId(p.levels.front().id), entry};
  front.hinge = {front.panel().hi.x, t + .008};
  front.sweep = -std::numbers::pi / 2.;
  p.doors.push_back(front);
  // A flush porch and as many risers as the measured grade requires.
  for (int i = 0; i < porch.count; ++i) {
    double start = i ? -porch.depth - porchTread * (i - 1) : 0.;
    add(p.surfaces,
        {l.x - .34, -porch.depth - porchTread * i, -porch.foundation},
        {r.x + .34, start, -i * porch.rise});
  }
  auto steps = unsigned(std::ceil((height - tolerance) / (2 * maxRise)));
  double landingDepth = 1.12;
  if (high.y - low.y < landingDepth + (steps - 1) * going + 1.32) {
    // Compact walk-ups can still fit a full-width stair at 190 mm rise.
    steps = unsigned(std::ceil((height - tolerance) / .38));
    landingDepth = .97;
  }
  double limit = high.y - landingDepth - (steps - 1) * going;
  if (p.levels.size() > 1 && limit - low.y < 1.28 - tolerance)
    return {};
  for (unsigned k = 1; k < p.levels.size(); ++k)
    flights(p, k - 1, mid, high.y, steps, landingDepth);
  for (unsigned k = 0; k < p.levels.size(); ++k) {
    auto &f = p.levels[k];
    auto [a, b] = f.inside;
    if (!k && (std::abs(a.x - t) > tolerance || std::abs(a.y - t) > tolerance))
      return {};
    Box outer{{a.x - t, a.y - t, a.z}, {b.x + t, b.y + t, b.z}};
    if (!k)
      outer.lo = {0., 0., 0.};
    slab(p, k, outer);
    skin(p, k, outer);
    double left = mid - coreWidth * .5, right = mid + coreWidth * .5;
    if (left - a.x < 1.29)
      left = a.x;
    if (b.x - right < 1.29)
      right = b.x;
    Room hall{
        hallId(f.id), k, Purpose::Hall, {{left, a.y, a.z}, {right, b.y, b.z}}};
    p.rooms.push_back(hall);
    f.firstPartition = p.barriers.size();
    for (bool side : {false, true})
      wing(p, e.use, hall, side, p.stairs.empty() ? b.y : limit);
    f.endPartition = p.barriers.size();
    if (p.rooms.back().purpose == Purpose::Hall)
      return {};
  }
  glazing(p, e);
  return p;
}

} // namespace

std::optional<Plan> layout(const Envelope &e, double thresholdRise) {
  if (!(thresholdRise >= -.12 && thresholdRise <= 1.15))
    return {};
  int count = std::max(1, int(std::ceil(thresholdRise / maxRise)));
  return assemble(e, {count, std::max(0., thresholdRise) / count, porchLanding,
                      std::max(.20, thresholdRise + .10)});
}

std::optional<Plan> layout(const Building &b, const Utilities &utilities,
                           const Survey &terrain) {
  if (b.footprint.size() != 4 || !terrain)
    return {};
  auto out = glm::normalize(b.footprint[0] - b.footprint[3]);
  Point across{-out.y, out.x};
  // The diagonal path can miss either side of the stair. Test the exposed
  // soil both at the toe and where a walker's shins first meet the riser.
  // Re-sample after every extension, as the site can slope away from us.
  for (int count = 1; count <= 7; ++count) {
    double run = porchTread * (count - 1);
    double depth = std::min(porchLanding, b.apron - run);
    if (depth < .68 - tolerance)
      break;
    Point toe = b.entrance + out * (depth + run);
    double drop = 0.;
    for (double x : {-.76, -.38, 0., .38, .76})
      for (double dy : {0., .16, .30}) {
        double z = terrain(toe + across * x + out * dy).height;
        if (!std::isfinite(z))
          return {};
        drop = std::max(drop, b.base - z);
      }
    // Leave at most 20 cm at the exposed edge. Prefer even risers from
    // the paved centre, sharing any extra drop across the whole stair.
    if (drop > .20 + (count - 1) * maxRise)
      continue;
    double paved = b.base - terrain(toe + out * .26).height - approachLift;
    if (!(paved >= -.12 && paved <= 1.15))
      return {};
    double minimum = count > 1 ? (drop - .19) / (count - 1) : 0.;
    double rise = std::clamp(std::max(paved / count, minimum), 0., maxRise);
    return assemble(
        envelope(b, utilities),
        {count, rise, depth, std::max({.20, b.foundation, drop + .06})});
  }
  return {};
}

Id roomAt(const Plan &p, Vec feet) {
  // Slab seams belong to the floor on which we are standing. In door
  // reveals and on landings choose the nearest adjoining air volume.
  if (p.levels.empty())
    return {};
  auto &ground = p.levels.front().inside;
  if (feet.y < 0. || feet.x < 0. || feet.x > ground.hi.x + p.thickness ||
      feet.y > ground.hi.y + p.thickness)
    return {};
  double best = std::max(p.thickness, .225);
  Id result{};
  for (auto &r : p.rooms) {
    auto &b = r.clear;
    auto d = glm::distance(glm::clamp(feet, b.lo, b.hi), feet);
    if (d < best) {
      best = d;
      result = r.id;
    }
  }
  return result;
}
} // namespace omg::city::home
