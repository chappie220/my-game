#pragma once

#include "engine/physics/interior_motion.hpp"
#include "engine/settlement/furnishing_items.hpp"

namespace omg::city::home::rooms {
using namespace craft;

// Rectangular installation envelopes, including protruding handles/trim.
// The front of each unit is local -Y. No render geometry is made in search.
enum class Unit {
  Couch,
  Coffee,
  Media,
  Lounge,
  Bed,
  Locker,
  Nightstand,
  Ottoman,
  Counter,
  Return,
  Island,
  Fridge,
  Table,
  Seat,
  Desk,
  Library,
  Filing,
  Meeting,
  Vanity,
  WC,
  Shower,
  Tub,
  Checkout,
  Bakery,
  Produce,
  Medicine,
  Books,
  Plant,
  Runner,
  Art,
  Mat,
  Bench,
  Console,
  Kiosk,
  Rack,
  Pallet,
  Press,
  Tools,
  Lane,
  Information,
  Bulletin,
  Waiting,
  ReadingTable
};
constexpr std::array display{Unit::Bakery, Unit::Produce, Unit::Books,
                             Unit::Medicine};
struct Item {
  Unit type;
  Vec right, size;
  Box bounds;
  Mount mount;
};
struct Arrangement {
  unsigned wall, variant;
  std::vector<Item> list;
  std::optional<Vec> goal;
};

inline bool overlap(Box a, Box b, double gap = .0) {
  return glm::all(
      glm::lessThan(glm::max(a.lo, b.lo), glm::min(a.hi, b.hi) + gap));
}

struct Constraints {
  const Room &room;
  std::vector<Box> keepFree, open, stairs;
  std::vector<Vec> windows, entries;
  std::optional<Door> wingDoor;
  Id seed;
  double end;

  Constraints(const Plan &p, const Room &r)
      : room(r), seed(derive(p.building, r.id, unsigned(r.purpose))),
        end(r.clear.hi.y) {
    const auto [lo, hi] = room.clear;
    for (auto &s : p.stairs)
      if (s.lower == r.id || s.upper == r.id) {
        end = std::min(end, s.well.lo.y);
        stairs.push_back({{lo.x, s.well.lo.y - .95, lo.z}, hi});
        double lane = s.lower == r.id ? .59 : -.59;
        entries.push_back({s.well.center().x + lane, end - .49, lo.z});
      }
    for (auto &w : p.windows)
      if (w.room == r.id) {
        unsigned u = w.wall % 2, v = 1 - u;
        Box b = w.opening;
        b.lo[u] -= .09;
        b.hi[u] += .09;
        b.lo[v] -= .70;
        b.hi[v] += .70;
        b.lo.z -= .045;
        b.hi.z = hi.z;
        keepFree.push_back(b);
        if (w.operable)
          windows.push_back(w.opening.center());
        seed ^= derive(w.id, 1240 + w.wall);
      }
    for (auto &d : p.doors)
      if (d.to == r.id || d.from == r.id) {
        unsigned u = d.from ? 1 : 0, v = 1 - u;
        Box b = d.passage();
        if (d.from && d.to == r.id)
          wingDoor = d;
        auto goal = b.center();
        goal.z = lo.z;
        goal[v] = goal[v] < room.clear.center()[v] ? lo[v] + .32 : hi[v] - .32;
        entries.push_back(goal);
        b.lo[u] -= .15;
        b.hi[u] += .15;
        b.lo[v] -= 1.04;
        b.hi[v] += 1.04;
        keepFree.push_back(b);
        seed ^= derive(d.id, 1244 + (d.sweep > 0));
        // Every intermediate corner is within r * halfAngle of its nearest
        // sample. Sample in degrees, not time (the latch has a non-linear
        // ease).
        for (auto body : d.bodies()) {
          std::array<Point, 4> corners{Point(body.lo), Point(body.hi),
                                       Point{body.lo.x, body.hi.y},
                                       Point{body.hi.x, body.lo.y}};
          double radius = 0.;
          for (auto a : corners)
            radius = std::max(radius, glm::distance(a, d.hinge));
          for (unsigned deg = 0; deg <= 90; deg += 3) {
            auto t = Door::travel(deg);
            Box sweep{Vec(d.rotate(corners[0], t), body.lo.z),
                      Vec(d.rotate(corners[0], t), body.hi.z)};
            for (auto a : corners) {
              Vec vtx{d.rotate(a, t), body.lo.z};
              sweep.lo = glm::min(sweep.lo, vtx);
              sweep.hi = glm::max(sweep.hi, vtx);
            }
            if (deg == 90)
              open.push_back(sweep);
            Vec pad = (X + Y) * (radius * std::numbers::pi / 120. + .018);
            keepFree.push_back({sweep.lo - pad, sweep.hi + pad});
          }
        }
      }
  }
  bool fits(const Item &item, const Arrangement &a) const {
    auto b = item.bounds;
    if (glm::any(glm::lessThan(b.lo, room.clear.lo - 1.e-7)) ||
        glm::any(glm::greaterThan(b.hi, room.clear.hi + 1.e-7)))
      return false;
    for (auto &block : keepFree)
      if (overlap(block, b))
        return false;
    for (auto &block : stairs)
      if (overlap(block, b))
        return false;
    for (auto &other : a.list)
      if (((other.mount != Mount::Mat && item.mount != Mount::Mat) ||
           item.type == Unit::Lane) &&
          overlap(other.bounds, b, .016))
        return false;
    return true;
  }

  // A rectilinear decomposition of free configuration space. Neighbour
  // segments never cross an inflated rectangle: every face is a grid line.
  // Use square Minkowski expansion (conservative for the circular capsule).
  enum class Leaf { Open, Shut };
  bool connected(const Arrangement &a, double radius,
                 Leaf leaf = Leaf::Open) const {
    const auto z = room.clear.lo.z;
    Point lo = Point(room.clear.lo) + radius,
          hi = Point(room.clear.hi) - radius;
    hi.y = end - radius;
    if (glm::any(glm::lessThan(hi, lo)))
      return false;
    std::array<std::vector<double>, 2> ticks;
    auto mark = [&](Point p) {
      for (int i : {0, 1})
        ticks[i].push_back(p[i]);
    };
    mark(lo);
    mark(hi);
    auto in = [&](Point p) { return glm::clamp(p, lo, hi); };
    std::vector<Box> expanded;
    auto exclude = [&](Box b, double margin) {
      b.lo -= margin;
      b.hi += margin;
      expanded.push_back(b);
      mark(in(b.lo));
      mark(in(b.hi));
    };
    // A lever projects into the .81 m doorway. Use the actual body radius
    // there, even when the main circulation aisle is .75 m wide.
    if (leaf == Leaf::Open)
      for (auto &b : open)
        exclude(b, bodyRadius + .006);
    for (auto &item : a.list)
      if (item.mount != Mount::Mat && item.bounds.lo.z < z + bodyHeight)
        exclude(item.bounds, radius);
    for (auto e : entries)
      mark(in(e));
    for (auto w : windows)
      mark(in(w));
    if (in(*a.goal) != Point(*a.goal))
      return false;
    mark(*a.goal);
    for (auto &v : ticks) {
      std::ranges::sort(v);
      v.erase(std::unique(v.begin(), v.end()), v.end());
      // Opposite edges of an expanded obstacle may be consecutive ticks.
      // Include each interval interior to prevent a jump between boundaries.
      auto count = v.size();
      v.resize(2 * count - 1);
      for (auto j = count - 1; j > 0; --j) {
        v[j * 2] = v[j];
        v[j * 2 - 1] = (v[j] + v[j - 1]) * .5;
      }
    }
    auto nx = ticks[0].size(), ny = ticks[1].size();
    auto index = [&](Point p) {
      return size_t(std::ranges::lower_bound(ticks[1], p.y) -
                    ticks[1].begin()) *
                 nx +
             size_t(std::ranges::lower_bound(ticks[0], p.x) - ticks[0].begin());
    };
    std::vector<unsigned char> seen(nx * ny);
    std::vector<size_t> queue{index(*a.goal)};
    std::vector<double> reach(windows.size(), 1.80);
    for (size_t i = 0; i < queue.size(); ++i) {
      auto k = queue[i], ix = k % nx, iy = k / nx;
      if (seen[k])
        continue;
      seen[k] = 1;
      Point q{ticks[0][ix], ticks[1][iy]};
      if (std::ranges::any_of(expanded, [&](auto &b) {
            return q.x > b.lo.x && q.x < b.hi.x && q.y > b.lo.y && q.y < b.hi.y;
          }))
        continue;
      seen[k] = 2;
      for (size_t j = 0; j < windows.size(); ++j)
        reach[j] =
            std::min(reach[j], glm::distance(Vec(q, z + 1.62), windows[j]));
      if (ix)
        queue.push_back(k - 1);
      if (ix + 1 < nx)
        queue.push_back(k + 1);
      if (iy)
        queue.push_back(k - nx);
      if (iy + 1 < ny)
        queue.push_back(k + nx);
    }
    if (seen[index(*a.goal)] != 2 || !std::ranges::all_of(entries, [&](Vec e) {
          return seen[index(in(e))] == 2;
        }))
      return false;
    if (std::ranges::all_of(reach, [](double d) { return d < 1.8; }))
      return true;

    // In a narrow wing the open leaf can divide the room in two. Verify
    // a reachable latch position clear of the entire swing, then require
    // access to all windows after shutting the door from inside.
    if (leaf == Leaf::Shut || !wingDoor)
      return false;
    const auto &door = *wingDoor;
    auto handle = door.rotate(Point(door.spindle()), 1.);
    for (size_t k = 0; k < seen.size(); ++k) {
      if (seen[k] != 2)
        continue;
      Point q{ticks[0][k % nx], ticks[1][k / nx]};
      if (glm::distance(q, handle) < 1.65 && doorClear(door, 1., 0., Vec(q, z)))
        return connected(a, radius, Leaf::Shut);
    }
    return false;
  }
};

struct Layout {
  const Constraints &rules;
  Arrangement a;
  Vec x, y, origin;
  double w, d;
  Layout(const Constraints &s, unsigned wall, unsigned variant)
      : rules(s), a{wall, variant, {}, {}}, x(std::array{-X, -Y, X, Y}[wall]),
        y(glm::cross(Z, x)) {
    auto &b = s.room.clear;
    w = b.size()[wall % 2];
    d = b.size()[1 - wall % 2];
    origin = Vec(Point(b.center()), b.lo.z) - .5 * (w * x + d * y);
  }
  Vec point(double u, double v) const { return origin + x * u + y * v; }
  bool put(Unit kind, double u, double v, Vec size, Vec direction = X,
           Mount mount = Mount::Floor, double z = 0.) {
    auto r = x * direction.x + y * direction.y;
    Vec h = (glm::abs(r) * size.x + glm::abs(glm::cross(Z, r)) * size.y +
             Z * size.z) *
            .5;
    Vec c = point(u, v) + Z * (z + h.z);
    Item item{kind, r, size, {c - h, c + h}, mount};
    if (!rules.fits(item, a))
      return false;
    a.list.push_back(item);
    return true;
  }
  bool addTable(double c, double depth, bool meeting = false) {
    auto n = a.list.size();
    if (!put(meeting ? Unit::Meeting : Unit::Table, c, depth, {1.16, .77, .96}))
      return false;
    for (double sign : {-1., 1.})
      if (!put(Unit::Seat, c + sign * .916, depth, {.50, .556, .902},
               sign * Y)) {
        a.list.resize(n);
        return false;
      }
    if (meeting)
      for (double sign : {-1., 1.})
        put(Unit::Seat, c, depth + sign * .73, {.50, .556, .902}, -sign * X);
    return true;
  }

  // Maintain the actual programme where possible on one-sided, narrow
  // wings. The low bench is the final option for a pier under a low sash.
  bool compact(double c, unsigned shop) {
    auto kind = rules.room.purpose;
    auto target = [&](double offset) { a.goal = point(c, d - offset); };
    switch (kind) {
    case Purpose::Bedroom:
      target(2.575);
      return put(Unit::Bed, c, d - 1.155, {.945, 2.13, .87});
    case Purpose::Living:
      target(1.35);
      return put(Unit::Lounge, c, d - .53, {.91, .87, .89});
    case Purpose::Shop:
      target(1.65);
      return put(display[shop], c, d - .288, {.94, .42, 1.71}) &&
             put(Unit::Checkout, c, d - .866, {1.51, .65, 1.22});
    case Purpose::Kitchen:
      target(1.21);
      return put(Unit::Counter, c, d - .431, {2.01, .74, 1.34});
    case Purpose::Bath:
      target(1.12);
      return put(Unit::Vanity, c, d - .4, {.86, .63, 1.13});
    case Purpose::Office:
    case Purpose::Study:
      target(1.24);
      return put(Unit::Desk, c, d - .451, {1.42, .73, 1.39});
    case Purpose::Workshop:
      target(1.26);
      return put(Unit::Tools, c, d - .433, {.94, .68, .92});
    case Purpose::Warehouse:
      target(1.39);
      return put(Unit::Pallet, c, d - .493, {1.22, .82, 1.06});
    case Purpose::Reception:
      target(1.1);
      return put(Unit::Waiting, c, d - .37, {1.2, .57, .86});
    case Purpose::Reading:
      target(.91);
      return put(Unit::Library, c, d - .30, {.94, .42, 1.71});
    case Purpose::Hall:
      break;
    }
    return false;
  }

  bool layout(double c, unsigned shop) {
    auto kind = rules.room.purpose;
    unsigned variant = a.variant;
    auto target = [&](double x0, double y0) { a.goal = point(x0, y0); };
    auto art = [&]() {
      put(Unit::Art, c, d - .018, {.84, .036, .66}, X, Mount::Wall, 1.25);
    };
    auto plant = [&]() {
      for (double u : {.435, w - .435})
        if (put(Unit::Plant, u, d - .435, {.755, .755, 1.12}))
          break;
    };
    auto rug = [&](double depth, double width, double span) {
      put(Unit::Runner, c, depth, {width, span, .014}, X, Mount::Mat);
    };
    switch (kind) {
    case Purpose::Living: {
      double width = std::min(w - .21, variant == 2 ? 1.77 : 2.29);
      if (width < 1.12 || !put(Unit::Couch, c, d - .526, {width, .87, .89}))
        return false;
      target(c, d - 1.38);
      if (variant == 0 && !put(Unit::Media, c, .28, {1.46, .406, 1.31}, -X))
        return false;
      if (variant == 1) {
        for (double s : {-1., 1.})
          if (put(Unit::Lounge, c + s * 1.21, d - 1.82, {.91, .87, .89},
                  -s * Y))
            break;
        if (a.list.size() == 1)
          return false;
      }
      if (variant == 2 && !addTable(c, 1.13))
        return false;
      art();
      rug(d - 1.76, width + .18, 1.97);
      put(Unit::Coffee, c, d - 2.09, {1.06, .54, .51});
      plant();
      break;
    }
    case Purpose::Bedroom: {
      double width = std::min(w - 1., variant == 0   ? 1.62
                                      : variant == 1 ? 1.39
                                                     : 1.07);
      if (width < .92 || !put(Unit::Bed, c, d - 1.155, {width, 2.13, .87}))
        return false;
      target(c + (c <= w * .5 ? 1. : -1.) * (width * .5 + .43), d - 1.27);
      for (double s : {-1., 1.})
        put(Unit::Nightstand, c + s * (width * .5 + .32), d - .35,
            {.49, .45, .88});
      if (variant == 0 && !put(Unit::Locker, c, .353, {1.33, .54, 2.01}, -X))
        return false;
      if (variant == 1 && !put(Unit::Ottoman, c, d - 2.54, {1.01, .42, .45}))
        return false;
      // Keep a walkable aisle between the footboard and the pulled-out chair.
      const double freeDepth = d - (1.155 + 2.13 / 2) - (1.166 + .556 / 2);
      if (variant == 2 && (freeDepth < .75 ||
                           !put(Unit::Desk, c, .452, {1.42, .73, 1.39}, -X) ||
                           !put(Unit::Seat, c, 1.166, {.5, .556, .902}, -X)))
        return false;
      art();
      rug(d - 1.97, width + .65, 1.14);
      break;
    }
    case Purpose::Kitchen: {
      double width = std::min(w - .19, variant == 1 ? 2.16 : 2.93);
      if (width < 1.98 || !put(Unit::Counter, c, d - .431, {width, .74, 1.34}))
        return false;
      target(c, d - 1.245);
      if (variant == 1) {
        double side = c < w * .5 ? 1. : -1.;
        if (!put(Unit::Return, c + side * (width * .5 + .355), d - 1.,
                 {1.86, .65, .91}, -side * Y))
          return false;
      }
      if (variant == 2 && !put(Unit::Island, c, d - 2.32, {1.66, .74, .94}))
        return false;
      if (variant != 2 && !addTable(c, d - 2.75) &&
          !addTable(w * .5, d * .37) && variant == 0)
        return false;
      for (double s : {-1., 1.})
        if (put(Unit::Fridge, c + s * (width * .5 + .381), d - .444,
                {.665, .71, 1.91}))
          break;
      break;
    }
    case Purpose::Office:
      if (variant == 1) {
        if (!addTable(c, d * .5, true))
          return false;
        target(c - 1., d * .5 + .734);
        put(Unit::Filing, c, d - .304, {1., .442, .86});
        plant();
        break;
      }
      if (!put(Unit::Desk, c - .78, d - .451, {1.44, .73, 1.39}) ||
          !put(Unit::Desk, c + .78, d - .451, {1.44, .73, 1.39}))
        return false;
      for (double s : {-1., 1.})
        if (!put(Unit::Seat, c + .117 + s * .78, d - 1.16, {.5, .556, .902}))
          return false;
      target(c, d - 1.245);
      put(Unit::Filing, c, .312, {1., .442, .86}, -X);
      plant();
      break;
    case Purpose::Study: {
      double width = variant ? 1.42 : 1.82;
      if (!put(Unit::Desk, c, d - .451, {width, .73, 1.39}) ||
          !put(Unit::Seat, c + .117, d - 1.16, {.5, .556, .902}))
        return false;
      target(c + .117, d - 1.87);
      if (variant)
        put(Unit::Lounge, c, .536, {.99, .87, .89}, -X);
      for (double s : {-1., 1.})
        if (put(Unit::Library, c + s * (width * .5 + .582), d - .297,
                {.94, .42, 1.71}))
          break;
      put(Unit::Library, c, .297, {.94, .42, 1.71}, -X);
      if (w > 4.2 && d > 3.8) {
        for (double u : {w - 1.24, 1.24})
          if (put(Unit::Lounge, u, 1.21, {.99, .87, .89}, -X)) {
            rug(1.55, 1.72, 1.35);
            break;
          }
      }
      plant();
      break;
    }
    case Purpose::Bath: {
      if (!put(Unit::Vanity, c, d - .4, {.86, .63, 1.13}))
        return false;
      target(c, d - 1.142);
      bool loo = false;
      for (double s : {-1., 1.})
        if (put(Unit::WC, c + s * .932, d - .462, {.424, .74, .83})) {
          loo = true;
          break;
        }
      if (!loo)
        return false;
      if (variant) {
        if (!put(Unit::Shower, c, .607, {1., 1., 2.05}, -X) &&
            !put(Unit::Shower, c, 1.017, {1., 1., 2.05}, -X))
          return false;
      } else if (!put(Unit::Tub, c, .543, {1.71, .905, .88}, -X) &&
                 !put(Unit::Tub, c, .972, {1.71, .905, .88}, -X))
        return false;
      put(Unit::Art, c, d - .018, {.84, .036, .66}, X, Mount::Wall, 1.22);
      break;
    }
    case Purpose::Shop: {
      if (!put(Unit::Checkout, c, d - 1.433, {1.51, .65, 1.22}))
        return false;
      target(c, d - 2.18);
      auto stock = display[shop];
      for (double offset : {0., -1., 1.})
        put(stock, c + offset, d - .30, {.94, .42, 1.71});
      if (a.list.size() == 1)
        for (double s : {-1., 1.})
          if (put(stock, c + s * 1.19, d - 1.43, {.94, .42, .94}, -s * Y))
            break;
      if (a.list.size() == 1 && !put(stock, c, d - .78, {.94, .42, 1.71}))
        return false;
      if (!shop)
        addTable(c, 1.033);
      if (shop == 3)
        put(Unit::Couch, c, .53, {1.75, .87, .89}, -X);
      if (shop == 1 || shop == 2)
        put(stock, c, 1.15, {.94, .42, .94}, -X);
      break;
    }
    case Purpose::Workshop:
    case Purpose::Warehouse: {
      // Arrange each bay around an unobstructed loading lane. Keep tall
      // shelves off the perimeter when they would cover a clerestory.
      bool store = kind == Purpose::Warehouse;
      auto rack = [&](double u, double v, Vec dir = X) {
        return put(Unit::Rack, u, v, {2.25, .88, 2.52}, dir);
      };
      auto pallet = [&](double u, double v, Vec dir = X) {
        return put(Unit::Pallet, u, v, {1.22, .82, 1.06}, dir);
      };
      double row = d - (variant == 1 ? 1.32 : .56);
      if (store ? !rack(c, row) : !put(Unit::Press, c, row, {1.92, .89, 1.83}))
        return false;
      target(c, row - 1.);
      for (double sign : {-1., 1.}) {
        auto u = c + sign * 2.39;
        if (!store && sign < 0 &&
            put(Unit::Tools, c + sign * 1.5, row, {.94, .68, .92}))
          continue;
        if (!rack(u, row))
          pallet(c + sign * 1.86, row);
      }
      if (variant == 0) {
        if (!rack(c, .57, -X))
          return false;
        for (double sign : {-1., 1.})
          pallet(c + sign * 1.88, .55, -X);
      } else if (variant == 1) {
        if (!pallet(c, .55, -X))
          return false;
        for (double sign : {-1., 1.})
          rack(c + sign * 2., .57, -X);
      } else {
        if (!rack(.56, row - 2.43, Y) && !rack(w - .56, row - 2.43, -Y))
          return false;
        pallet(c, .55, -X);
      }
      // Deep halls receive a second assembly station or pick aisle.
      if (d > 9.) {
        if (store)
          rack(c, d * .5);
        else
          put(Unit::Press, c, d * .5, {1.92, .89, 1.83}, -X);
        for (double sign : {-1., 1.})
          pallet(c + sign * 2., d * .5);
      }
      for (double v : {row - 1.34, 1.63})
        if (put(Unit::Lane, c, v, {std::min(4.2, w * .78), 1.16, .006}, X,
                Mount::Mat))
          break;
      break;
    }
    case Purpose::Reception: {
      if (!put(Unit::Information, c, d - 1.52, {2.44, .79, 1.42}))
        return false;
      target(c, d - 2.42);
      put(Unit::Bulletin, c, d - .025, {1.52, .05, .82}, X, Mount::Wall, 1.37);
      if (variant == 0) {
        if (!put(Unit::Waiting, c, .38, {1.8, .57, .86}, -X))
          return false;
        for (double s : {-1., 1.})
          put(Unit::Waiting, c + s * 1.92, .38, {1.8, .57, .86}, -X);
      } else {
        bool bench = false;
        for (double s : {-1., 1.})
          if (put(Unit::Waiting, s < 0 ? .38 : w - .38, d * .43,
                  {1.8, .57, .86}, -s * Y))
            bench = true;
        if (!bench)
          return false;
      }
      // Rows face the service desk. Keep a central aisle and a clear
      // cross aisle between the last row and the reception counter.
      for (double v = d - 3.78; v >= 1.65; v -= 1.48)
        for (double s : {-1., 1.})
          if (c + s * 1.75 > 1.46 && c + s * 1.75 < w - 1.46)
            put(Unit::Waiting, c + s * 1.75, v, {1.8, .57, .86}, -X);
      put(Unit::Seat, c, d - .774, {.5, .556, .902}, -X);
      plant();
      break;
    }
    case Purpose::Reading: {
      auto y0 = d * .49;
      if (!put(Unit::ReadingTable, c, y0, {2.32, 1.05, 1.35}))
        return false;
      for (double u : {c - .68, c + .68}) {
        if (!put(Unit::Seat, u, y0 - .87, {.5, .556, .902}))
          return false;
        put(Unit::Seat, u, y0 + .87, {.5, .556, .902}, -X);
      }
      target(c, y0 - .97);
      for (int i = -2; i <= 2; ++i)
        put(Unit::Library, c + i, d - .30, {.94, .42, 1.71});
      if (variant == 1) {
        if (!put(Unit::Waiting, c, .38, {1.8, .57, .86}, -X))
          return false;
      } else {
        for (double s : {-1., 1.})
          put(Unit::Filing, c + s * .57, .32, {1., .442, .86}, -X);
      }
      plant();
      break;
    }
    case Purpose::Hall: {
      auto start = rules.room.clear.lo.y;
      double length = rules.end - start;
      if (length < 1.35)
        return false;
      target(c, std::min(length - .43, 1.34));
      for (double v : {length * .5, 1.56, length - 1.66})
        if (put(Unit::Bench, variant ? w - .235 : .235, v, {1.04, .32, .54},
                variant ? -Y : Y))
          break;
      put(Unit::Mat, c, 1.52, {.93, .53, .012}, X, Mount::Mat);
      break;
    }
    }
    return !a.list.empty();
  }
};

inline std::optional<Arrangement> solve(const Constraints &s, unsigned shop) {
  auto purpose = s.room.purpose;
  unsigned count =
      (purpose == Purpose::Living || purpose == Purpose::Bedroom ||
       purpose == Purpose::Kitchen || purpose == Purpose::Workshop ||
       purpose == Purpose::Warehouse)
          ? 3
      : purpose == Purpose::Shop ? 1
                                 : 2;
  bool hall = purpose == Purpose::Hall;
  unsigned first = unsigned(derive(s.seed, 1246) % count);
  unsigned start = unsigned(derive(s.seed, 1247) % 4);
  auto usable = [&](const Arrangement &a) {
    // Keep shoulder clearance around independent furniture, including
    // compact arrangements. Only the moving door uses capsule clearance.
    return s.connected(a, .375) || s.connected(a, .33);
  };
  for (unsigned k = 0; k < count; ++k) {
    unsigned variant = purpose == Purpose::Shop ? shop : (first + k) % count;
    std::optional<Arrangement> best;
    for (unsigned j = 0; j < (hall ? 1 : 4); ++j) {
      auto wall = hall ? 2 : (start + j) % 4;
      for (double offset : {.5, .315, .685, .4, .6}) {
        if (hall && offset != .5)
          break;
        Layout trial{s, wall, variant};
        if (!trial.layout(trial.w * offset, shop))
          continue;
        auto &a = trial.a;
        if ((!best || a.list.size() > best->list.size()) && usable(a))
          best = std::move(a);
      }
    }
    if (best)
      return best;
  }
  if (hall)
    return {};
  for (unsigned j = 0; j < 4; ++j)
    for (double offset : {.5, .25, .75, .125, .875}) {
      Layout small{s, (start + j) % 4, 4};
      if (small.compact(small.w * offset, shop) && usable(small.a))
        return small.a;
    }
  // Preserve a seat if the main installation would obstruct the doorway.
  for (unsigned j = 0; j < 4; ++j)
    for (double offset : {.5, .25, .75, .125, .875}) {
      Layout compact{s, (start + j) % 4, 5};
      double c = compact.w * offset, d = compact.d;
      compact.a.goal = compact.point(c, d - .784);
      if (purpose == Purpose::Shop) {
        if (compact.put(Unit::Kiosk, c, d - .226, {.84, .286, .82}) &&
            usable(compact.a))
          return compact.a;
      } else if (compact.put(Unit::Console, c, d - .226, {.766, .286, .455}) &&
                 usable(compact.a))
        return compact.a;
    }
  return {};
}
} // namespace omg::city::home::rooms
