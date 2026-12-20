#include "engine/settlement/balcony.hpp"
#include "game/runtime/home_door.hpp"
#include "game/runtime/home_primitives.hpp"
#include <algorithm>

namespace omg::city::home {
namespace {
using namespace detail;
constexpr Paint black{iron, Finish::Steel, .35f},
    brass{copper, Finish::Brass, .24f}, wood{walnut, Finish::Oak, .41f},
    ash{V{.52, .362, .209}, Finish::Oak, .47f}, plaster{chalk},
    glass{V{.31, .54, .62}, Finish::Glass, .075f};
constexpr Vec up{0, 0, 1};

constexpr Paint safety{{.93, .46, .055}, Finish::Lacquer, .48f},
    tread{{.24, .27, .29}, Finish::Brushed, .64f};

void stairRails(Builder &m, const Stair &s, bool first, bool last, bool mill) {
  const auto rail = mill ? safety : wood;
  auto [a, b] = s.well;
  auto x = s.well.center().x;
  double turn = s.landing;
  double rise = (b.z - a.z) / (2 * s.count);
  double pitch = (turn - a.y) / (s.count - 1);
  auto handrail = [&](Vec l, Vec r, double h) {
    m.rod(l + Z * h, r + Z * h, .038, rail);
    m.rod(l + Z * (h - .072), r + Z * (h - .072), .012, brass, 8);
    int bars = int(std::ceil(glm::distance(Point(l), Point(r)) / .14));
    for (int i = 0; i <= bars; ++i) {
      auto q = glm::mix(l, r, double(i) / bars);
      auto t = (i == 0 || i == bars) ? .043 : .019;
      m.trim(q + Z * ((h - .12) * .5), {t, t, h + .115}, black);
    }
  };
  double mid = (a.z + b.z) * .5;
  for (bool right : {false, true}) {
    double direction = right ? 1. : -1.;
    double z = right ? a.z + rise : b.z - rise;
    double start = right ? z : b.z;
    for (bool outside : {true, false}) {
      double u =
          outside ? (right ? b.x - .056 : a.x + .056) : x + direction * .047;
      Vec bottom{u, a.y + .035, start},
          top{u, turn - .05, mid + rise * (right ? 0. : 1.)};
      if (outside) {
        m.rod(bottom + .91 * Z, top + .91 * Z, .036, rail);
        for (int i = 0; i < int(s.count) - 1; i += 2) {
          auto q =
              glm::mix(bottom, top, (i + .35) / double(s.count - 1)) + .91 * Z;
          m.rod(q, q + X * (direction * .064), .015, brass, 8);
        }
      } else
        handrail(bottom, top, .92);
      auto v = outside ? (right ? b.x - .09 : a.x + .09) : x + direction * .12;
      m.rod({v, a.y, z - .15}, {v, turn, mid - rise * (right ? 0. : 1.)}, .079,
            black, 8);
    }
    for (unsigned i = 0; i + 1 < s.count; ++i) {
      auto q = z + direction * rise * i;
      double u = right ? x : a.x;
      // The visible nosing is registered to the top of the contact tread.
      m.box({{u, a.y + pitch * i - .014, q - .039},
             {u + (b.x - a.x) * .5, a.y + pitch * i + pitch, q}},
            mill ? tread : ash);
      m.box({{u, a.y + pitch * i - .015, q - .036},
             {u + (b.x - a.x) * .5, a.y + pitch * i + .007, q - .028}},
            mill ? safety : brass);
    }
  }
  if (first)
    handrail({a.x + .06, a.y + .03, a.z}, {x - .04, a.y + .03, a.z}, 1.02);
  if (last)
    handrail({x + .045, a.y + .03, b.z}, {b.x - .06, a.y + .03, b.z}, 1.02);
  m.rod({a.x + .05, b.y - .065, mid + .91}, {b.x - .05, b.y - .065, mid + .91},
        .036, rail);
}

void doormat(Builder &m, Vec c) {
  // A recessed fibre insert leaves a drainage lip on all four sides.
  constexpr Paint rubber{{.023, .021, .018}, Finish::Leather, .93f};
  m.trim(c + Z * .004, {1.146, .486, .008}, rubber);
  for (double sign : {-1., 1.}) {
    m.trim(c + Y * (.233 * sign) + Z * .010, {1.146, .020, .006}, rubber);
    m.trim(c + X * (.563 * sign) + Z * .010, {.020, .446, .006}, rubber);
  }
  constexpr Paint hemp{{.232, .122, .057}, Finish::Coir, .95f};
  auto x = X * .544, y = Y * .215, top = c + Z * .020;
  Box pad{c - x - y + Z * .008, top + x + y};
  for (int axis : {0, 1})
    for (bool side : {false, true})
      m.face(pad, axis, side, {hemp.color, Finish::Rug, .90f});
  m.quad(top - x - y, top + x - y, top + x + y, top - x + y, hemp, c);
}

// Split the slab's top face at wet-room boundaries. Preserve the single
// physical floor and the stair opening, including on stepped upper levels.
void floorFinish(Builder &m, Box slab, const Plan &p, unsigned k,
                 Paint woodFloor) {
  std::vector<Box> dry{slab};
  for (const auto &r : p.rooms) {
    if (r.floor != k ||
        (r.purpose != Purpose::Kitchen && r.purpose != Purpose::Bath))
      continue;
    std::vector<Box> remaining;
    for (auto piece : dry) {
      auto wet = piece;
      for (int i : {0, 1}) {
        wet.lo[i] = std::max(piece.lo[i], r.clear.lo[i]);
        wet.hi[i] = std::min(piece.hi[i], r.clear.hi[i]);
      }
      if (wet.lo.x >= wet.hi.x || wet.lo.y >= wet.hi.y) {
        remaining.push_back(piece);
        continue;
      }
      m.face(wet, 2, true, {{.49, .453, .389}, Finish::Tile, .54f});
      for (int i : {0, 1}) {
        if (piece.lo[i] < wet.lo[i]) {
          auto strip = piece;
          strip.hi[i] = piece.lo[i] = wet.lo[i];
          remaining.push_back(strip);
        }
        if (piece.hi[i] > wet.hi[i]) {
          auto strip = piece;
          strip.lo[i] = piece.hi[i] = wet.hi[i];
          remaining.push_back(strip);
        }
      }
    }
    dry = std::move(remaining);
  }
  for (auto piece : dry)
    m.face(piece, 2, true, woodFloor);
}

// The opening and the 100 mm wide guard on the corridor side have the
// same footprint on every storey. No infill quads behind the balusters.
void gallery(Builder &m, const Box &well, bool ground) {
  auto [lo, hi] = well;
  if (ground)
    m.box({{lo.x, lo.y, -.22}, {hi.x, hi.y, -.02}},
          {{.40, .416, .366}, Finish::Tile, .77f});
  for (unsigned side = 0; side < 4; ++side) {
    const auto along = side % 2, normal = 1 - along;
    const bool high = side == 1 || side == 2;
    auto start = lo;
    start[normal] = high ? hi[normal] + .05 : lo[normal] - .05;
    start[along] -= .05;
    auto run = along ? Y : X, cross = along ? X : Y;
    double length = well.size()[along] + .10;
    auto beam = [&](double bottom, double height, double depth, Paint stock) {
      m.trim(start + (.5 * length) * run + Z * (bottom + .5 * height),
             run * (length - .10) + cross * depth + Z * height, stock);
    };
    beam(0, .15, .10, {limestone, Finish::Stone, .76f});
    beam(.15, .036, .055, black);
    beam(.975, .043, .058, black);
    beam(1.018, .082, .096, wood);
    const int bays = int(std::ceil(length / 1.42));
    for (int j = 0; j < bays; ++j) {
      double pitch = length / bays;
      auto node = start + run * (j * pitch);
      if (j == 0) {
        // One structural post at each corner, bearing on the slab.
        auto corner = node + (side >= 2 ? length : 0.) * run;
        m.trim(corner + Z * (.5 * well.size().z), {.10, .10, well.size().z},
               wood);
      } else
        m.trim(node + Z * .5805, {.055, .055, .789}, black);
      const int gaps = int(std::ceil(pitch / .118));
      for (int i = 1; i < gaps; ++i)
        m.trim(node + run * (pitch * i / gaps) + Z * .5805, {.019, .019, .789},
               black);
    }
  }
}

// Closed landing doors on a continuous reserved shaft. They have no
// interaction target until there is a lift controller.
void liftLanding(Builder &m, const Box &shaft, Box storey) {
  auto [a, b] = shaft;
  double z = storey.lo.z, h = storey.size().z;
  auto center = shaft.center();
  auto brushed = Paint{{.40, .432, .444}, Finish::Brushed, .39f};
  auto place = [&](double x, double y, double elevation, double width,
                   double depth, double height, Paint stock) {
    m.trim({center.x + x, a.y + y, z + elevation}, {width, depth, height},
           stock);
  };
  const double depth = shaft.size().y;
  place(0., depth - .055, h * .5, 1.36, .11, h, plaster);
  place(.628, depth * .5, h * .5, .104, depth, h, plaster);
  place(0., .08, 2.185 + (h - 2.185) * .5, 1.16, .16, h - 2.185, plaster);
  place(0., .062, 1.09, 1.1, .02, 2.18, black);
  for (double s : {-1., 1.}) {
    place(s * .25, .032, 1.076, .491, .031, 2.134, brushed);
    place(s * .54, .035, 1.078, .072, .068, 2.156, black);
    place(s * .62, .08, h * .5, .12, .16, h, plaster);
  }
  place(0., .035, 2.167, 1.15, .068, .055, black);
  place(0., .03, 2.36, .32, .025, .122, black);
  place(0., .014, 2.36, .124, .012, .023, brass);
  place(.616, -.012, 1.14, .09, .024, .26, black);
  for (double y : {1.09, 1.19})
    m.rod({center.x + .616, a.y - .034, z + y},
          {center.x + .616, a.y - .024, z + y}, .028, brass, 10);
}

void floors(Shell &part, const Plan &p, unsigned k) {
  auto &storey = p.levels[k].inside;
  const bool mill = p.planetary && p.use == Use::Factory;
  const bool civic = p.planetary && p.use == Use::Civic;
  Builder m{part.structure};
  for (auto b : p.surfaces) {
    if (std::abs(b.hi.z - storey.lo.z) < .00001 || (!k && b.hi.y <= 0.)) {
      bool porch = b.hi.y < .001;
      auto tile = porch ? Paint{limestone, Finish::Stone, .72f}
                        : Paint{V{.399, .217, .105}, Finish::Parquet, .41f};
      if (!porch && mill)
        tile = {{.36, .383, .38}, Finish::Stone, .76f};
      if (!porch && civic)
        tile = {{.61, .59, .50}, Finish::Tile, .51f};
      if (p.planetary && !porch)
        floorFinish(m, b, p, k, tile);
      else
        m.face(b, 2, true, tile);
      m.face(b, 2, false, plaster);
      // buildingCover already supplies the ground floor foundation faces.
      if (k || porch)
        for (int i : {0, 1})
          for (bool side : {false, true})
            m.face(b, i, side, {limestone, Finish::Stone, .7f});
      if (porch) {
        m.trim({b.center().x, b.lo.y - .005, b.hi.z - .035},
               {b.size().x + .03, .027, .047}, black);
        if (b.hi.y == 0.)
          doormat(m, {b.center().x, -.417, b.hi.z});
      }
    } else if (std::abs(b.size().z - .145) < .00001 && b.hi.z > storey.lo.z &&
               b.hi.z < storey.hi.z + .20) {
      if (b.size().y < .5)
        b.hi.z -= .04;
      m.box(b, mill ? black : (b.size().y < .5 ? wood : ash));
    }
  }
  if (k < p.stairs.size()) {
    Builder rail{part.fittings};
    stairRails(rail, p.stairs[k], !k, k + 1 == p.stairs.size(), mill);
  }
  auto [a, b] = storey;
  Builder top{part.ceiling};
  auto &court = p.levels[k].court;
  if (p.lift)
    liftLanding(m, *p.lift, storey);
  if (court)
    gallery(m, *court, !k);
  if (k + 1 == p.levels.size()) {
    if (court) {
      auto [l, r] = *court;
      top.box({{a.x, a.y, b.z}, {b.x, l.y, b.z + .15}}, plaster);
      top.box({{a.x, r.y, b.z}, {b.x, b.y, b.z + .15}}, plaster);
      top.box({{a.x, l.y, b.z}, {l.x, r.y, b.z + .15}}, plaster);
      top.box({{r.x, l.y, b.z}, {b.x, r.y, b.z + .15}}, plaster);
    } else
      top.box({{a.x, a.y, b.z}, {b.x, b.y, b.z + .15}}, plaster);
  } else {
    // A receding upper storey leaves exposed strips of roof deck.
    auto [l, r] = p.levels[k + 1].inside;
    l -= p.thickness;
    r += p.thickness;
    auto strip = [&](double x0, double y0, double x1, double y1) {
      top.box({{x0, y0, b.z}, {x1, y1, b.z + .18}}, plaster);
    };
    strip(a.x, a.y, b.x, l.y);
    strip(a.x, r.y, b.x, b.y);
    strip(a.x, l.y, l.x, r.y);
    strip(r.x, l.y, b.x, r.y);
  }
}

void aperture(Shell &part, const Window &w, bool patio) {
  unsigned u = w.wall % 2, v = 1 - u;
  auto box = w.opening;
  auto c = box.center();
  auto d = box.size();
  bool high = w.wall == 1 || w.wall == 2;
  Vec along{}, outside{};
  along[u] = 1.;
  outside[v] = high ? 1. : -1.;
  auto size = [&](double x, double y, double z) {
    Vec q{};
    q[u] = x;
    q[v] = y;
    q.z = z;
    return q;
  };
  Builder frame{part.fittings};
  const auto stock = patio ? black : wood;
  for (double side : {-1., 1.}) {
    frame.trim(c + along * (side * (d[u] - .075) * .5),
               size(.075, d[v] + .034, d.z), stock);
    const double rail = patio && side < 0 ? .026 : .07;
    frame.trim(c + Z * (side * (d.z - rail) * .5), size(d[u], d[v] + .04, rail),
               stock);
  }
  if (!patio)
    frame.trim(c - Z * (d.z * .5 + .032), size(d[u] + .11, d[v] + .144, .071),
               {limestone, Finish::Stone, .47f});
  auto width = std::max(.01, d[u] - .14);
  auto height = d.z - (patio ? .096 : .14);
  if (patio)
    c -= Z * .022;
  auto sash = [&](Builder &bar, Builder &pane, double side) {
    auto center = c + along * (width * .25 * side) + outside * (side * .025);
    for (double edge : {-1., 1.}) {
      bar.trim(center + along * (edge * (width * .25 - .018)),
               size(.036, .039, height), black);
      bar.trim(center + Z * (edge * (height * .5 - .017)),
               size(width * .5, .039, .034), black);
    }
    if (patio && side < 0.) {
      const auto pull = center + along * (width * .25 - .024);
      bar.trim(pull + outside * .085, size(.032, .034, .56), black);
      for (double z : {-.24, .24})
        bar.trim(pull + outside * .044 + z * Z, size(.032, .05, .032), black);
    }
    Vec du = along * (width * .25 - .012), dv = up * (height * .5 - .015);
    pane.quad(center - du - dv, center + du - dv, center + du + dv,
              center - du + dv, glass);
  };
  Builder clear{part.panes};
  sash(frame, clear, 1.);
  if (w.operable && width > .2) {
    auto &moving = part.sliders.emplace_back();
    moving.window = w.id;
    moving.travel = along * (width * .5 - .026);
    Builder detail{moving.rim}, pane{moving.glass};
    sash(detail, pane, -1.);
    auto lock = c - outside * .067 - along * .029;
    detail.trim(lock, size(.031, .048, .135), brass);
    detail.trim(lock + Z * .041 + outside * -.03, size(.029, .026, .125),
                black);
    seal(moving.rim);
    seal(moving.glass);
  } else
    sash(frame, clear, -1.);
}
} // namespace

void detail::exteriorWalls(Shell &part, const Plan &plan,
                           const Building &building, unsigned k,
                           const StreetState *reduced) {
  auto &level = plan.levels[k];
  auto [a, b] = level.inside;
  double t = plan.thickness;
  Builder skin{part.structure},
      joinery{reduced ? part.structure : part.fittings};
  for (unsigned side = 0; side < 4; ++side) {
    unsigned u = side % 2, v = 1 - u;
    bool high = side == 1 || side == 2;
    double near = high ? b[v] : a[v], sign = high ? 1. : -1.;
    auto bounds = [&](double x0, double x1, double y0, double y1, double z0,
                      double z1) {
      Box box;
      box.lo[u] = x0;
      box.hi[u] = x1;
      box.lo[v] = near + sign * (high ? y0 : y1);
      box.hi[v] = near + sign * (high ? y1 : y0);
      box.lo.z = z0;
      box.hi.z = z1;
      return box;
    };
    // All four outer faces must reach their common outside corner. Room
    // linings below still stop at the inside limits of the two returns.
    const double left = a[u] - t, right = b[u] + t;
    auto wall = [&](double x0, double x1, double z0, double z1) {
      auto l = bounds(x0, x1, 0., t, z0, z1);
      Paint paint{building.facade, Finish::Plaster, .75f};
      const auto first = part.structure.vertices.size();
      skin.face(l, v, high, paint);
      if (reduced) {
        // Keep the porch receiver on the entrance wall at street level.
        if (side || k)
          for (auto i = first; i < part.structure.vertices.size(); ++i)
            part.structure.vertices[i].metalRough = {0, 17};
        return;
      }
      // Room-side limewash and skirting share all the jamb cutouts.
      l.lo[u] = std::max(l.lo[u], a[u]);
      l.hi[u] = std::min(l.hi[u], b[u]);
      skin.face(l, v, !high, side == 1 ? Paint{{.454, .517, .478}} : plaster);
      if (z0 < a.z + .001)
        joinery.box(bounds(l.lo[u], l.hi[u], -.024, 0., a.z, a.z + .115), wood);
      if (z1 >= b.z - .001)
        joinery.box(bounds(l.lo[u], l.hi[u], -.029, 0., b.z - .066, b.z),
                    {chalk * .86f});
    };
    std::vector<Box> cuts;
    for (size_t i = 0; i < plan.windows.size(); ++i) {
      auto &w = plan.windows[i];
      if (w.wall == side && w.opening.lo.z >= a.z - .001 &&
          w.opening.hi.z <= b.z + .001) {
        cuts.push_back(w.opening);
        const bool patio = w.opening.lo.z < a.z + .001;
        if (patio) {
          // The fitted shell clips openings to room jambs. Keep each deck
          // aligned to that cut through the street/interior transition.
          const double l = w.opening.lo[u] - .10, r = w.opening.hi[u] + .10;
          auto slab = [&](double back, double front, double low, double top) {
            joinery.box(bounds(l, r, t + back, t + front, a.z + low, a.z + top),
                        {limestone, Finish::Stone, .73f});
          };
          const double depth = balconyDepth(building);
          slab(0., depth, -.18, 0.);
          slab(depth - .07, depth - .02, -.20, -.18);
          balconyGuard(l, r, depth, [&](const GuardMember &m) {
            joinery.box(bounds(m.left, m.right, t + m.back, t + m.front,
                               a.z + m.base, a.z + m.top),
                        black);
          });
        }
        if (reduced)
          streetWindow(part.structure, plan, building.use, i, *reduced);
        else
          aperture(part, w, patio);
      }
    }
    if (!side && !k)
      cuts.push_back(plan.doors.front().closed);
    std::ranges::sort(cuts, {}, [u](auto &w) { return w.lo[u]; });
    auto end = left;
    for (auto &w : cuts) {
      wall(end, w.lo[u], a.z, b.z);
      if (w.lo.z > a.z + .001)
        wall(w.lo[u], w.hi[u], a.z, w.lo.z);
      wall(w.lo[u], w.hi[u], w.hi.z, b.z);
      auto reveal = bounds(w.lo[u], w.hi[u], 0., t, w.lo.z, w.hi.z);
      // Faces point into the opening. The entrance already has a floor.
      for (bool outer : {false, true})
        skin.face(reveal, u, outer, wood, true);
      skin.face(reveal, 2, true, wood, true);
      if (w.lo.z > a.z + .001)
        skin.face(reveal, 2, false, wood, true);
      end = w.hi[u];
    }
    wall(end, right, a.z, b.z);
    joinery.box(bounds(left, right, t, t + .085, b.z - .046, b.z + .20),
                {limestone, Finish::Stone, .73f});
  }
}

namespace {
void partitions(Shell &part, const Plan &plan, const Building &building,
                unsigned k) {
  auto &level = plan.levels[k];
  auto a = level.inside.lo;
  double t = plan.thickness;
  Builder skin{part.structure}, joinery{part.fittings};
  for (auto i = level.firstPartition; i < level.endPartition; ++i) {
    auto &wall = plan.barriers[i];
    skin.box(wall, plaster);
    auto [l, h] = wall;
    if (std::abs(l.z - a.z) < .001) {
      h.z = l.z + .113;
      unsigned dir = h.x - l.x < h.y - l.y ? 0 : 1;
      h[dir] += .02;
      l[dir] -= .02;
      joinery.box({l, h}, wood);
    }
  }
  for (auto &d : plan.doors) {
    auto [l, h] = d.closed;
    if (std::abs(l.z - a.z) > .001)
      continue;
    doorFrame(part.fittings, part.panes, d, d.from ? partitionThickness : t,
              building);
    if (!d.from) {
      joinery.trim({(l.x + h.x) * .5, -.42, h.z + .206},
                   {h.x - l.x + 1.38, .92, .122}, black);
      joinery.trim({(l.x + h.x) * .5, -.426, h.z + .14},
                   {h.x - l.x + 1.21, .83, .018}, ash);
      // Recessed porch downlight, mounted under the canopy soffit.
      auto bulb = porchBulb(plan);
      joinery.rod(bulb, bulb + .020 * Z, .085, black, 32);
      joinery.tube(bulb, bulb + .001 * Z, .068, .085, brass, 32);
      Paint lens{{.96, .795, .56},
                 plan.powered ? Finish::Luminous : Finish::Ceramic,
                 .31f};
      joinery.tube(bulb, bulb - .003 * Z, .068, .0001, lens, 32);
      craft::intercom(part, d.bellPosition(), plan.powered);
    }
  }
}
void lighting(Shell &part, const Plan &plan, unsigned k) {
  Builder m{part.ceiling};
  for (auto &r : plan.rooms) {
    if (r.floor != k)
      continue;
    auto [a, b] = r.clear;
    const bool hall = r.purpose == Purpose::Hall;
    if (hall && !plan.stairs.empty()) {
      const auto &stair = plan.stairs[k ? k - 1 : 0];
      if (r.id == (k ? stair.upper : stair.lower))
        b.y = stair.well.lo.y;
    }
    const bool mill = plan.planetary && plan.use == Use::Factory;
    const bool publicSpace =
        r.purpose == Purpose::Reception || r.purpose == Purpose::Reading;
    const bool grid = mill || publicSpace;
    if (mill && !hall && b.z - a.z > 4.6) {
      // Steel I-section bearers sit on the two long walls. The lighting
      // rows hang in the middle of each clear bay.
      const int bays = int(std::ceil((b.y - a.y) / 6.));
      for (int i = 1; i < bays; ++i) {
        auto c = Vec{(a.x + b.x) * .5, std::lerp(a.y, b.y, double(i) / bays),
                     b.z - .19};
        for (double dz : {-.17, .17})
          m.trim(c + Z * dz, {b.x - a.x, .21, .04}, black);
        m.trim(c, {b.x - a.x, .025, .30}, tread);
        for (double x : {a.x + .12, b.x - .12})
          m.trim({x, c.y, c.z - .225}, {.24, .255, .07}, black);
      }
    }
    const int rows = grid ? int(std::ceil((b.y - a.y) / 6.))
                          : (hall && b.y - a.y > 5. ? 2 : 1);
    const int cols = grid ? int(std::ceil((b.x - a.x) / 6.)) : 1;
    const double span = std::hypot((b.y - a.y) / rows, (b.x - a.x) / cols);
    for (int j = 0; j < cols; ++j)
      for (int i = 0; i < rows; ++i) {
        Vec center{glm::mix(a.x, b.x, (j + .5) / cols),
                   glm::mix(a.y, b.y, (i + .5) / rows), b.z};
        if (hall && plan.lift && center.y > plan.lift->lo.y - .26 &&
            center.y < plan.lift->hi.y + .26)
          center.x = (plan.lift->hi.x + b.x) * .5;
        const auto pendant = !hall && b.z - a.z >= 2.8;
        // Suspend high-bay lights below the structural trusses so the pools
        // of light still overlap on the factory floor.
        const auto drop = mill      ? std::max(.32, b.z - a.z - 3.5)
                          : pendant ? .495
                                    : .188;
        auto bulb = center - Z * drop;
        m.rod(center - .05 * Z, center, .10, black, 16);
        m.rod(bulb + Z * .06, center, .011, black);
        auto shade = bulb + Z * .085;
        if (mill) {
          m.tube(shade, shade + .13 * Z, .30, .125, tread, 20);
          m.rod(shade, shade + .014 * Z, .304, safety, 20);
          m.tube(shade + .13 * Z, shade + .16 * Z, .125, .01, black, 20);
        } else {
          m.tube(shade, shade + .075 * Z, .206, .162,
                 publicSpace ? black : Paint{walnut, Finish::Oak, .51f}, 24);
          m.rod(shade, shade + .014 * Z, .21, brass, 24);
          m.tube(shade + .075 * Z, shade + .083 * Z, .162, .003, black, 24);
        }
        part.lamps.push_back({r.id, bulb,
                              mill ? 6. : std::clamp(span * .64, 3.8, 6.),
                              mill   ? 12.
                              : hall ? 5.8
                                     : 8.4});
      }
  }
}
} // namespace

Shell buildShell(const Plan &p, const Building &b, unsigned k) {
  if (b.id != p.building || k >= p.levels.size())
    throw std::invalid_argument("invalid building shell");
  Shell shell;
  floors(shell, p, k);
  detail::exteriorWalls(shell, p, b, k, nullptr);
  partitions(shell, p, b, k);
  if (!k)
    shell.sconce = detail::appendEntrance(shell.fittings, p, b);
  lighting(shell, p, k);
  if (p.planetary) {
    constexpr V wall[]{
        {.87, .94, .85}, {.97, .90, .84}, {.86, .93, 1.}, {.87, .98, .96}};
    constexpr V oil[]{
        {1.07, 1.17, 1.25}, {.67, .56, .56}, {1., 1.26, 1.56}, {.86, .86, .91}};
    const auto theme = interiorTheme(p.building);
    for (auto &v : shell.structure.vertices) {
      if (v.metalRough.x == finish(Finish::Parquet, 0).x)
        v.albedo *= oil[theme];
      if (v.metalRough.x == finish(Finish::Plaster, 0).x && v.albedo == chalk)
        v.albedo *= wall[theme];
    }
  }
  seal(shell.structure);
  seal(shell.fittings);
  seal(shell.panes);
  seal(shell.bell);
  seal(shell.ceiling);
  return shell;
}

Mesh diffuser() {
  Mesh mesh;
  Builder m{mesh};
  Paint ceramic{V{.95, .79, .52}, Finish::Ceramic, .41f};
  m.tube(Z * .062, Z * .088, .185, .191, ceramic, 28);
  m.tube(Z * .038, Z * .062, .002, .185, ceramic, 28);
  mesh.finalize();
  return mesh;
}
} // namespace omg::city::home
