#include "engine/settlement/interior.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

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
             double landingDepth, double tread) {
  auto &a = p.levels[k], &b = p.levels[k + 1];
  double z = a.inside.lo.z, top = b.inside.lo.z;
  double rise = (top - z) / (2 * count);
  double turn = rear - landingDepth, start = turn - (count - 1) * tread;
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
    double y = start + tread * i;
    slab(mid, x1, y, y + tread, z + (i + 1) * rise);
    slab(x0, mid, y, y + tread, top - (i + 1) * rise);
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
    auto panel = [&](double l, double bottom, double r, double top) {
      add(p.surfaces, {l, bottom, a.z - .20}, {r, top, a.z});
    };
    const auto &voidBox = p.levels[k].court;
    if (!voidBox || voidBox->hi.y <= y0 || voidBox->lo.y >= y1)
      return panel(x0, y0, x1, y1);
    // The stair is entirely in the rear wing. Only the full-width
    // rectangle ahead of it meets the open sky well.
    const auto [l, r] = *voidBox;
    panel(x0, y0, x1, l.y);
    panel(x0, r.y, x1, y1);
    panel(x0, l.y, l.x, r.y);
    panel(r.x, l.y, x1, r.y);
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
  bool two = !(p.planetary && use == Use::Factory && !right) &&
             split - a.y >= 3.05 && b.y - split >= 3.;
  if (two)
    add(p.barriers, {a.x, split - partition * .5, a.z},
        {b.x, split + partition * .5, b.z});
  for (int i = 0; i < 1 + int(two); ++i) {
    double y0 = i ? split + partition * .5 : a.y;
    double y1 = !i && two ? split - partition * .5 : b.y;
    auto id = derive(level.id, 971, 1 + 2 * int(right) + i);
    auto function = program(use, k, right, i, p.levels.size() == 1);
    if (p.planetary && use == Use::Factory)
      function = !right ? Purpose::Workshop
                 : i    ? Purpose::Office
                        : Purpose::Warehouse;
    if (p.planetary && use == Use::Civic)
      function = i   ? Purpose::Reading
                 : k ? Purpose::Office
                     : Purpose::Reception;
    p.rooms.push_back({id, k, function, {{a.x, y0, a.z}, {b.x, y1, b.z}}});
    auto edge = std::min(limit, y1);
    // Park the open leaf along the short return wall, clear of the
    // circulation lane. Back rooms hinge on the opposite end of the cut.
    const double opening =
        p.planetary && use == Use::Factory ? 1.14 : doorWidth;
    double mid = i ? y0 + .18 + opening * .5 : edge - .18 - opening * .5;
    double bottom = mid - opening * .5, top = mid + opening * .5;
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

// Four non-overlapping air volumes for an open gallery. The stair and its
// upper landing belong to the rear span, never to the sky well.
void gallery(Plan &p, unsigned k) {
  auto &f = p.levels[k];
  const auto [a, b] = f.inside;
  const auto [l, h] = *f.court;
  constexpr double rail = .10, lane = 1.18;
  const double x0 = l.x - rail, x1 = h.x + rail;
  auto guard = [&](double x, double y, double u, double v) {
    add(p.barriers, {x, y, a.z}, {u, v, a.z + 1.10});
  };
  guard(x0, l.y, l.x, h.y);
  guard(h.x, l.y, x1, h.y);
  guard(x0, l.y - rail, x1, l.y);
  guard(x0, h.y, x1, h.y + rail);
  auto hall = [&](unsigned index, double left, double y, double right,
                  double end) {
    Room r{derive(f.id, 971, index),
           k,
           Purpose::Hall,
           {{left, y, a.z}, {right, end, b.z}}};
    p.rooms.push_back(r);
    return r;
  };
  hall(0, x0, h.y + rail, x1, b.y);
  auto entry = hall(5, x0, a.y, x1, l.y - rail);
  if (!k)
    p.doors.front().to = entry.id;
  f.firstPartition = p.barriers.size();
  for (bool right : {false, true}) {
    auto corridor = right ? hall(7, x1, a.y, x1 + lane, b.y)
                          : hall(6, x0 - lane, a.y, x0, b.y);
    wing(p, p.use, corridor, right, b.y);
  }
  f.endPartition = p.barriers.size();
}

// A compact closed lift shaft needs uninterrupted depth in front of
// the stair, and a bypass clear of the jambs on every storey.
void reserveLift(Plan &p, Point common) {
  if (!p.planetary || p.levels.size() < 5 ||
      (p.use != Use::Apartment && p.use != Use::Office))
    return;
  const auto &well = p.stairs.front().well;
  const auto y = std::max(common.y + .97, p.thickness + 2.1);
  Box shaft{{well.lo.x, y, 0.},
            {well.lo.x + 1.36, y + 1.57, p.levels.back().inside.hi.z}};
  if (shaft.hi.y + 1.12 > well.lo.y)
    return;
  for (auto &door : p.doors) {
    if (door.from && door.closed.lo.y < shaft.hi.y + .6 &&
        door.closed.hi.y > shaft.lo.y - .6)
      return;
  }
  for (auto &level : p.levels) {
    auto hall = std::ranges::find(p.rooms, hallId(level.id), &Room::id);
    if (hall->purpose != Purpose::Hall ||
        std::abs(hall->clear.lo.x - shaft.lo.x) > tolerance)
      return;
  }
  p.lift = shaft;
  p.barriers.push_back(shaft);
  // Remove the shaft from the front panel on upper storeys only.
  std::vector<Box> split;
  for (auto panel : p.surfaces) {
    auto [a, b] = panel;
    if (b.z <= 0. || a.y >= shaft.hi.y || b.y <= shaft.lo.y) {
      split.push_back(panel);
      continue;
    }
    add(split, a, {b.x, shaft.lo.y, b.z});
    add(split, {a.x, shaft.hi.y, a.z}, b);
    add(split, {a.x, shaft.lo.y, a.z}, {shaft.lo.x, shaft.hi.y, b.z});
    add(split, {shaft.hi.x, shaft.lo.y, a.z}, {b.x, shaft.hi.y, b.z});
  }
  p.surfaces = std::move(split);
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
  auto reject = [&](const char *reason) -> std::optional<Plan> {
    if (e.planetary)
      throw std::invalid_argument(
          std::format("invalid Planet {} for {}", reason, e.building));
    return {};
  };
  if (!e.building || e.footprint.size() != 4 || e.floors.empty() ||
      !e.entrance.id || e.entrance.wall != 0 || e.entrance.floor ||
      !(e.wallThickness >= .12 && e.wallThickness <= .50) ||
      (!e.planetary && e.use == Use::Factory))
    return reject("envelope");
  Plan p;
  p.building = e.building;
  p.planetary = e.planetary;
  p.use = e.use;
  p.origin = Vec(e.footprint[0], e.floors.front().base);
  p.x = glm::normalize(e.footprint[1] - e.footprint[0]);
  p.y = {-p.x.y, p.x.x};
  p.thickness = e.wallThickness;
  auto &power = e.services[unsigned(Utility::Power)];
  p.powered = power && power->served > 0.;
  auto t = p.thickness;
  Point low{}, high{1.e6, 1.e6};
  double height = e.floors.front().ceiling - e.floors.front().base + .20;
  if (!(height >= 2.95 &&
        height <= (e.use == Use::Factory ? 7.5 : 5.5) + tolerance))
    return reject("storey");
  for (auto &f : e.floors) {
    if (!f.id || f.inside.size() != 4 ||
        (!f.courtyard.empty() && (!e.planetary || f.courtyard.size() != 4)))
      return reject("floor loop");
    auto a = p.local(Vec(f.inside[0], f.base)),
         b = p.local(Vec(f.inside[2], f.ceiling));
    if (!(b.x - a.x >= (e.planetary ? 2.4 : 4.1) &&
          b.y - a.y >= (e.planetary ? 3. : 4.1) &&
          std::abs(a.z - height * p.levels.size()) < tolerance &&
          std::abs(b.z - a.z + .20 - height) < tolerance &&
          glm::distance(Point(p.local(Vec(f.inside[1], f.base))),
                        Point(b.x, a.y)) < tolerance &&
          glm::distance(Point(p.local(Vec(f.inside[3], f.base))),
                        Point(a.x, b.y)) < tolerance))
      return reject("floor bounds");
    low = glm::max(low, Point(a));
    high = glm::min(high, Point(b));
    auto &level = p.levels.emplace_back(Level{f.id, {a, b}});
    if (!f.courtyard.empty()) {
      auto lo = p.local(Vec(f.courtyard[3], f.base));
      auto hi = p.local(Vec(f.courtyard[1], f.ceiling));
      if (!(lo.x > a.x + 2.7 && lo.y > a.y + 2.7 && hi.x < b.x - 2.7 &&
            hi.y < b.y - 2.7 && lo.x < hi.x && lo.y < hi.y))
        throw std::invalid_argument("invalid clear courtyard ring");
      level.court = Box{lo, hi};
    }
  }
  auto l = p.local(e.entrance.corners[0]), r = p.local(e.entrance.corners[2]);
  if (!(r.x - l.x >= 1. && r.z > 2. && std::abs(l.z) < tolerance &&
        high.x - low.x >= coreWidth))
    return reject("door dimensions");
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
  if (!p.planetary &&
      (l.x < mid - coreWidth * .5 + .04 || r.x > mid + coreWidth * .5 - .04))
    return reject("offset");
  // Hang the main leaf on the inner reveal so it opens into the hall.
  auto entry = Box{{l.x, t - .058, 0.}, {r.x, t, r.z}};
  Door front{e.entrance.id, 0, hallId(p.levels.front().id), entry};
  front.hinge = {front.panel().hi.x, t + .008};
  front.sweep = -std::numbers::pi / 2.;
  p.doors.push_back(front);
  // A flush porch and as many risers as the measured grade requires.
  double start = 0.;
  for (int i = 0; i < porch.count; ++i) {
    double end = start - (i ? porchTread : porch.depth);
    if (porch.count > 7 && i == porch.count / 2)
      end -= .60;
    add(p.surfaces, {l.x - .34, end, -porch.foundation},
        {r.x + .34, start, -i * porch.rise});
    start = end;
  }
  auto steps = unsigned(std::ceil((height - tolerance) / (2 * maxRise)));
  // Leave a transverse passage between the back balustrade of the court
  // and the first tread. Compact stairs retain a full capsule-width turn.
  auto court = p.levels.front().court;
  const double approach = court ? court->hi.y + .10 : low.y;
  double landingDepth = 1.12, tread = going;
  if (high.y - low.y < landingDepth + (steps - 1) * going + 1.32) {
    // Compact walk-ups can still fit a full-width stair at 190 mm rise.
    steps = unsigned(std::ceil((height - tolerance) / .38));
    landingDepth = .97;
  }
  double limit = high.y - landingDepth - (steps - 1) * tread;
  const double passage = court ? .85 : 1.22;
  if (p.planetary && p.levels.size() > 1 && limit - approach < 1.28) {
    steps = unsigned(std::ceil((height - tolerance) / .41));
    tread = .262;
    landingDepth = .82;
    limit = high.y - landingDepth - (steps - 1) * tread;
  }
  if (p.levels.size() > 1 &&
      limit - approach < (p.planetary ? passage : 1.28) - tolerance)
    return reject("stair depth");
  // With a short vestibule, park the leaf on the closed (return)
  // side of the first flight. The right-hand climb remains walkable.
  if (p.planetary && p.levels.size() > 1 && limit - t < 1.81) {
    auto &entryLeaf = p.doors.front();
    entryLeaf.hinge.x = entryLeaf.panel().lo.x;
    entryLeaf.sweep = std::numbers::pi / 2.;
  }
  for (unsigned k = 1; k < p.levels.size(); ++k)
    flights(p, k - 1, mid, high.y, steps, landingDepth, tread);
  for (unsigned k = 0; k < p.levels.size(); ++k) {
    auto &f = p.levels[k];
    auto [a, b] = f.inside;
    if (!k && (std::abs(a.x - t) > tolerance || std::abs(a.y - t) > tolerance))
      return reject("origin");
    Box outer{{a.x - t, a.y - t, a.z}, {b.x + t, b.y + t, b.z}};
    if (!k)
      outer.lo = {0., 0., 0.};
    slab(p, k, outer);
    skin(p, k, outer);
    double left = mid - coreWidth * .5, right = mid + coreWidth * .5;
    if (f.court) {
      gallery(p, k);
      continue;
    }
    if (!k && p.planetary) {
      left = std::min(left, l.x - .05);
      right = std::max(right, r.x + .05);
    }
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
    if (p.rooms.back().purpose == Purpose::Hall) {
      if (!p.planetary)
        return reject("empty wings");
      // A studio on a narrow lot opens directly on the landing.
      auto &studio = p.rooms.back();
      studio.purpose = program(e.use, k, false, false, p.levels.size() == 1);
      if (!p.stairs.empty())
        studio.clear.hi.y = limit;
    }
  }
  reserveLift(p, low);
  glazing(p, e);
  return p;
}

} // namespace

std::optional<Plan> layout(const Envelope &e, double thresholdRise) {
  if (!(thresholdRise >= -.12 && thresholdRise <= (e.planetary ? 4.5 : 1.15))) {
    if (e.planetary)
      throw std::invalid_argument("invalid Planet approach rise");
    return {};
  }
  int count = std::max(1, int(std::ceil(thresholdRise / maxRise)));
  return assemble(e, {count, std::max(0., thresholdRise) / count, porchLanding,
                      std::max(.20, thresholdRise + .10)});
}

std::optional<Plan> layout(const Building &b, const Utilities &utilities,
                           const Survey &terrain) {
  if (b.footprint.size() != 4 || !terrain) {
    if (b.walls)
      throw std::invalid_argument("missing surveyed footprint or grade");
    return {};
  }
  auto out = glm::normalize(b.footprint[0] - b.footprint[3]);
  Point across{-out.y, out.x};
  // The diagonal path can miss either side of the stair. Test the exposed
  // soil both at the toe and where a walker's shins first meet the riser.
  // Re-sample after every extension, as the site can slope away from us.
  const int maxSteps =
      b.walls ? 1 + int(std::floor((b.apron - .68 + tolerance) / porchTread))
              : 7;
  for (int count = 1; count <= maxSteps; ++count) {
    double run = porchTread * (count - 1) + (count > 7 ? .60 : 0.);
    double depth = std::min(porchLanding, b.apron - run);
    if (depth < .68 - tolerance)
      break;
    Point toe = b.entrance + out * (depth + run);
    double drop = 0.;
    for (double x : {-.76, -.38, 0., .38, .76})
      for (double dy : {0., .16, .30}) {
        double z = terrain(toe + across * x + out * dy).height;
        if (!std::isfinite(z)) {
          if (b.walls)
            throw std::invalid_argument("invalid surveyed entrance elevation");
          return {};
        }
        drop = std::max(drop, b.base - z);
      }
    // Leave at most 20 cm at the exposed edge. Prefer even risers from
    // the paved centre, sharing any extra drop across the whole stair.
    if (drop > .20 + (count - 1) * maxRise)
      continue;
    double paved = b.base - terrain(toe + out * .26).height - approachLift;
    if (b.walls && !std::isfinite(paved))
      throw std::invalid_argument("nonfinite approach elevation");
    if (!(paved >= -.12 && (b.walls || paved <= 1.15))) {
      if (b.walls)
        continue;
      return {};
    }
    if (b.walls && paved > .20 + (count - 1) * maxRise)
      continue;
    double minimum = count > 1 ? (drop - .19) / (count - 1) : 0.;
    double rise = std::clamp(std::max(paved / count, minimum), 0., maxRise);
    return assemble(
        envelope(b, utilities),
        {count, rise, depth, std::max({.20, b.foundation, drop + .06})});
  }
  if (b.walls)
    throw std::logic_error(
        std::format("unbuildable surveyed approach {}", b.id));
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
  if (result || !p.planetary)
    return result;
  // The treads of a direct-entry studio sit outside its furnishing
  // rectangle. The stair owns the intervening air up to the next slab.
  for (const auto &stair : p.stairs) {
    const auto &[a, b] = stair.well;
    if (feet.x >= a.x && feet.x <= b.x && feet.y >= a.y && feet.y <= b.y &&
        feet.z >= a.z - tolerance && feet.z <= b.z + tolerance)
      return feet.z < (a.z + b.z) * .5 ? stair.lower : stair.upper;
  }
  return {};
}
} // namespace omg::city::home
