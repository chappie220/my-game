#include "engine/settlement/furnishing_items.hpp"
#include "game/runtime/home_joinery.hpp"
#include "game/runtime/home_mesh.hpp"
#include "game/runtime/home_hud_font.hpp"

namespace omg::city::home {
namespace {
using namespace craft;

bool valid(const Box &box) {
  return std::isfinite(glm::length(box.lo)) &&
         std::isfinite(glm::length(box.hi)) &&
         glm::all(glm::greaterThan(box.size(), Vec(0.)));
}

// A sleeve at the top and a woven tie part each drop at shoulder height.
// In this frame the room is -Y. Both faces have their own normals so the
// reverse of the pleats can also be read from the street.
void drop(const Maker &m, double span, double length, double side, Paint cloth,
          Paint braid) {
  constexpr unsigned slices = 15;
  constexpr double fall[] = {0., .316, .343, 1.};
  const double width = std::min(.385, .198 * span);
  for (bool lining : {false, true}) {
    for (unsigned j = 0; j < std::size(fall); ++j) {
      auto row = m.start();
      const bool tied = j == 1 || j == 2;
      const double spread = width * (tied ? .58 : j ? .97 : 1.);
      for (unsigned k = 0; k <= slices; ++k) {
        const double u = double(lining ? slices - k : k) / slices;
        const double q = .5 - side * (u - .5);
        const double phase = (q * 2.5 + .065 * fall[j]) * tau;
        const double amplitude = tied ? .010 : .020;
        const double depth = amplitude * std::cos(phase);
        Vec v{side * (.5 * span + .016 - q * spread),
              -.084 + depth + (lining ? .0035 : 0.),
              (fall[j] - 1.) * length + (j ? 0. : depth * .36)};
        Vec t = glm::normalize(
            Vec{spread, side * amplitude * 2.5 * tau * std::sin(phase), 0.});
        if (lining)
          t = -t;
        auto linen = cloth;
        linen.color *= float(.905 - .095 * std::cos(phase));
        m.vertex(v, glm::cross(t, Z), t, {u * width, v.z}, linen);
      }
      if (j)
        m.join(row - slices - 1, slices);
    }
  }
  // The flat ribbon sits forward of the pinched folds.
  m.box({side * (.5 * span + .016 - width * .29), -.098, -.6705 * length},
        {width * .58 + .013, .009, .032 * length}, braid);
}

void dress(const Maker &base, const Window &w, const Room &room) {
  auto purpose = room.purpose;
  if (purpose == Purpose::Hall || purpose == Purpose::Shop ||
      purpose == Purpose::Workshop || purpose == Purpose::Warehouse)
    return;
  auto &b = w.opening;
  auto u = w.wall % 2, v = 1 - u;
  auto span = b.size()[u];
  auto center = b.center();
  center[v] = w.wall == 1 || w.wall == 2 ? b.lo[v] : b.hi[v];
  center.z = std::min(b.hi.z + .115, room.clear.hi.z - .108);
  auto m = base.at(center, std::array{-X, -Y, X, Y}[w.wall]);
  const bool patio = b.lo.z < room.clear.lo.z + .001;
  auto hem = patio ? b.lo.z + .04 : std::max(b.lo.z + .036, room.clear.lo.z + .98);
  auto length = center.z - hem;
  auto trim = fabric(derive(room.id, 958) % 4);
  auto linen = room.id & 2 ? cream : canvas;
  if (span > .91 && length > .76 &&
      (purpose == Purpose::Living || purpose == Purpose::Bedroom)) {
    auto extent = span * .5 + .046;
    m.rod({-extent, -.084, 0}, {extent, -.084, 0}, .015, walnut);
    for (double side : {-1., 1.}) {
      m.rod({side * .45 * span, -.084, 0}, {side * .45 * span, 0, 0}, .012,
            brass);
      m.at({side * extent, -.084, 0}, Y, X * side)
          .turn({}, {{.023, -.016}, {.026, .003}, {.019, .013}}, brass, 8);
      drop(m, span, length, side, linen, trim);
    }
  } else if (center.z - room.clear.lo.z > 2.22) {
    // A raised Roman blind above desks, tile and narrow openings. The
    // bracket bridges the head and the last fold stays above any fittings.
    m.box({0, -.039, 0}, {span, .078, .032}, walnut);
    for (int i = 0; i < 3; ++i) {
      auto c = Vec{0, -.066 + .013 * i, -.084 - i * .049};
      m.panel(c + Vec{0, .012, .037}, X * (span - .023), Vec{0, .024, .074},
              linen);
      m.panel(c, X * (span - .023), Vec{0, -.009, .013}, i == 2 ? trim : cream);
      if (i < 2) {
        Vec join{0, .037, .025};
        m.panel(c + join * .5, X * (span - .023), join, linen);
      }
    }
  }
}

// Clad only the clear pier between door trim and the nearest window.
// Returns the material-dependent outer surface for the light and plaque.
double pier(const Maker &m, const Building &building, double side, double span,
            double top, bool reduced) {
  auto use = building.use;
  constexpr double inset = .16;
  double depth = side < 0 ? .025 : .014;
  auto mid = side * (inset + span * .5);
  m.box({mid, -.003, top * .5}, {span, .006, top}, iron);
  auto skin = [&](double offset, double width, Paint paint) {
    m.box({side * (inset + offset), -depth * .5, top * .5}, {width, depth, top},
          paint);
  };
  auto key = building.designKey();
  if (use == Use::Shop) {
    Paint sage{{.041, .119, .093}, Finish::Lacquer, .39f};
    skin(span * .5, span - .004, sage);
    for (double pos : {.025, span - .025})
      m.box({side * (inset + pos), -depth - .002, top * .5}, {.006, .004, top},
            brass);
    for (double z : {.116, .888, top - .113})
      m.box({mid, -depth - .004, z}, {span, .008, .029}, brass);
    for (double z : {.061, top - .061})
      m.box({mid, -depth - .009, z}, {span + .009, .018, .081}, sage);
  } else if (use == Use::Office || use == Use::Factory) {
    constexpr Paint alloy{{.103, .15, .18}, Finish::Steel, .39f};
    skin(span * .5, span - .006, alloy);
    for (double pos : {.015, span - .014})
      m.box({side * (inset + pos), -depth - .004, top * .5}, {.009, .008, top},
            steel);
    for (double z : {.255, .91, top - .097})
      m.box({mid, -depth - .001, z}, {span - .015, .002, .009}, iron);
  } else if (use == Use::Civic || key % 3 == 1) {
    constexpr Paint stone{{.612, .544, .432}, Finish::Stone, .71f};
    constexpr int courses = 8;
    double step = top / courses;
    for (int i = 0; i < courses; ++i) {
      auto block = stone;
      block.color *= .895f + .029f * float((key >> (3 * i)) & 7);
      m.box({mid, -depth * .5, step * (i + .5)}, {span, depth, step - .006},
            block);
    }
    for (double z : {.082, top - .052})
      m.box({mid, -depth - .013, z}, {span + .015, .026, .09}, stone);
  } else {
    int count = int(std::ceil(span / (key % 3 == 2 ? .158 : .073)));
    double pitch = span / count;
    for (int i = 0; i < count; ++i) {
      auto slat = (key & 4) ? walnut : oak;
      slat.finish = Finish::Walnut;
      slat.color *= .89f + .041f * float((3 * i) % 5);
      // Count from left to right in the facade frame on BOTH piers.
      // Counting from the jamb would reverse the left pier on handover.
      auto x = mid + (i - .5 * count) * pitch;
      auto board = m.at({x, -depth, 0.});
      auto thick = depth - .006;
      if (!reduced) {
        joinery::plank(board, pitch, thick, top, slat,
                       .73 * (i + (side > 0. ? count : 0)));
        continue;
      }
      // The shell only needs the outer skin. Close the ends of the
      // cladding without submitting faces inside each joint.
      auto distant = joinery::tint(slat, .94f);
      auto middle = Vec{pitch, thick, top} * .5;
      board.panel({middle.x, 0., middle.z}, X * pitch, Z * top, distant);
      for (double sign : {-1., 1.}) {
        auto cap = middle + Z * (sign * middle.z);
        board.panel(cap, X * (sign * pitch), Y * thick, distant);
      }
      if (!i)
        board.panel({0., middle.y, middle.z}, -Y * thick, Z * top, distant);
      if (i + 1 == count)
        board.panel({pitch, middle.y, middle.z}, Y * thick, Z * top, distant);
    }
  }
  return depth;
}

std::optional<Vec> portal(const Maker &base, const Plan &plan,
                          const Building &building, bool reduced) {
  std::optional<Vec> sconce;
  auto [l, h] = plan.doors.front().closed;
  auto end = plan.levels.front().inside.hi.x + plan.thickness;
  for (double side : {-1., 1.}) {
    auto jamb = side < 0 ? l.x : h.x;
    double gap = side < 0 ? jamb : end - jamb;
    for (auto &w : plan.windows) {
      if (w.wall || w.opening.lo.z > h.z)
        continue;
      auto d = side < 0 ? jamb - w.opening.hi.x : w.opening.lo.x - jamb;
      if (d >= 0.)
        gap = std::min(gap, d);
    }

    // Reserve the 150 mm door casing and leave the window sill clear.
    // Mount both the address and the sconce on the left pier.
    constexpr double inset = .16;
    auto span = std::min(gap - inset - .08, .505);
    if (span < .22)
      continue;
    auto m = base.at({jamb, 0, 0});
    double top = h.z + .13;
    double depth = pier(m, building, side, span, top, reduced);
    if (side > 0)
      continue;
    // Keep a 5 mm margin on both sides of the plaque. A tight pier can
    // take a smaller plate without displacing the sconce from the button.
    constexpr double offset = .33 - inset;
    auto width = 2. * (std::min(offset, span - offset) - .005);
    auto pitch = std::min(.068, width / plaqueSize(4, 1.).x);
    if (pitch < .05)
      continue;
    if (reduced) {
      auto size = plaqueSize(4, pitch);
      m.panel({-.33, -depth - .02, 1.72}, X * size.x, Z * size.y, iron);
      m.panel({-.33, -depth - .08, 1.35}, X * .15, Z * .246, iron);
    } else
      plaque(m.at({-.33, -depth, 1.72}), building.id, 4, pitch);
    auto light = m.at({-.33, -depth, 2.13});
    // Keep the point source just outside the housing on the street side.
    sconce = light.position({0., -.165, 0.});
    if (reduced) {
      light.box({0., -.067, 0.}, {.13, .134, .29},
                plan.powered ? Paint{{.95, .665, .321}, Finish::Luminous, .53f}
                             : china);
      continue;
    }
    if (building.use == Use::Office || building.use == Use::Factory) {
      light.box({0, -.051, 0}, {.124, .102, .352}, iron);
      light.box({0, -.104, 0}, {.080, .009, .30},
                plan.powered ? Paint{{.89, .727, .475}, Finish::Luminous, .43f}
                             : china);
      for (double z : {-.13, .13})
        light.box({0, -.109, z}, {.118, .012, .01}, steel);
      continue;
    }
    light.box({0, -.021, 0}, {.13, .042, .309}, iron);
    light.turn({0, -.080, -.149}, {{.079, 0}, {.079, .035}}, brass);
    auto shade =
        plan.powered ? Paint{{.95, .665, .321}, Finish::Luminous, .53f} : china;
    light.turn({0, -.080, -.114}, {{.067, 0}, {.067, .228}}, shade, 12, false);
    light.turn({0, -.080, .114}, {{.083, 0}, {.079, .028}, {.051, .051}}, iron);
    for (double x : {-.068, .068})
      light.rod({x, -.080, -.116}, {x, -.080, .115}, .007, iron);
  }
  return sconce;
}

// A botanical block print in a shallow walnut frame. Each leaf pair opens
// from the same stem. Millimetre relief keeps the layers legible at oblique
// angles without protruding farther than the existing wall skirting.
void botanical(const Maker &m, Id seed) {
  m.box({0, -.006, 0}, {.53, .012, .72}, walnut);
  m.panel({0, -.013, 0}, X * .486, Z * .676, pulp);
  auto inkColor = fabric(seed & 1);
  inkColor.finish = Finish::Paper;
  m.panel({0, -.014, 0}, X * .011, Z * .50, inkColor);
  for (int j = 0; j < 4; ++j) {
    for (double side : {-1., 1.}) {
      double z = -.192 + .111 * j + side * .024;
      auto tone = inkColor;
      tone.color *= float(.82 + side * .17 + .095 * j);
      double reach = (.178 - .023 * j) * side;
      Vec foot{0, -.015, z};
      Vec tip{reach, 0, .096};
      Vec a = foot + tip * .43 + Vec{0, 0, .047};
      Vec b = foot + tip * .55 - Vec{0, 0, .045};
      if (side > 0)
        std::swap(a, b);
      m.quad(foot, a, foot + tip, b, tone);
    }
  }
}

// The runner stays entirely in the hall and stops before the first
// riser on each floor. Cross-stitches sit on the same 5 mm woven base.
void runner(const Maker &m, double length, Id seed) {
  constexpr Paint cotton{{.67, .49, .291}, Finish::Rug, .84f};
  Paint wool{pigments[(seed & 1) ? 0 : 3], Finish::Rug, .87f};
  m.box({0, 0, .0025}, {.94, length, .005}, wool);
  for (double side : {-1., 1.}) {
    m.panel({side * .402, 0, .0058}, X * .026, Y * (length - .112), cotton);
    m.panel({side * .351, 0, .0058}, X * .008, Y * (length - .112), cotton);
    m.panel({0, side * (.5 * length - .069), .0058}, X * .778, Y * .026,
            cotton);
  }
  int repeats = int(std::clamp(std::round(length / .52), 3., 30.));
  for (int i = 0; i < repeats; ++i) {
    auto c = Vec{0, length * ((i + .5) / repeats - .5), .0058};
    m.panel(c, Vec{.087, .132, 0}, Vec{-.087, .132, 0}, cotton);
    m.panel(c + .0008 * Z, Vec{.063, .094, 0}, Vec{-.063, .094, 0}, wool);
    for (double side : {-1., 1.})
      m.panel(c + side * .246 * X, Vec{.036, .036, 0}, Vec{-.036, .036, 0},
              cotton);
  }
}

void wainscot(const Maker &m, double width) {
  constexpr Paint wash{{.20, .31, .262}, Finish::Plaster, .75f};
  m.box({0, -.003, .495}, {width, .006, .75}, wash);
  m.box({0, -.009, .884}, {width, .018, .036}, oak);
  int panels = int(std::clamp(std::round(width / .88), 1., 20.));
  double pitch = width / panels;
  for (int i = 0; i < panels; ++i) {
    auto c = Vec{pitch * (i + .5 - panels * .5), -.006, .495};
    auto x = X * (pitch * .5 - .051), z = Z * .312;
    auto dx = x - .017 * X, dz = z - .017 * Z;
    auto q = c - .009 * Y;
    m.panel(q, dx * 2., dz * 2., wash);
    for (double s : {-1., 1.}) {
      m.quad(c - x * s - z * s, c + x * s - z * s, q + dx * s - dz * s,
             q - dx * s - dz * s, wash);
      m.quad(c + x * s - z * s, c + x * s + z * s, q + dx * s + dz * s,
             q + dx * s - dz * s, wash);
    }
  }
}

// Recessed wall fittings project less than the baseboard and stay above
// both the wainscot and any low shoe bench.
void mailBank(const Maker &m) {
  m.box({}, {.83, .012, .69}, iron);
  for (int row = 0; row < 4; ++row)
    for (int col = 0; col < 3; ++col) {
      auto unit = m.at({(col - 1) * .269, -.006, (1.5 - row) * .165});
      unit.box({0, -.002, 0}, {.261, .004, .155},
               {{.26, .34, .30}, Finish::Lacquer, .39f});
      unit.panel({0, -.0045, .034}, X * .201, Z * .017, ink);
      unit.panel({-.058, -.0046, -.032}, X * .072, Z * .032, pulp);
      unit.rod({.085, -.004, -.032}, {.085, -.010, -.032}, .009, brass);
    }
}

void noticeBoard(const Maker &m) {
  m.box({}, {.90, .019, .625}, walnut);
  m.panel({0, -.010, 0}, X * .848, Z * .575,
          {{.35, .235, .141}, Finish::Coir, .83f});
  for (int i = 0; i < 3; ++i) {
    auto page = m.at({.246 * (i - 1), -.011, i == 1 ? .031 : -.027});
    page.panel({}, X * .212, Z * .304, pulp);
    page.panel({0, -.0005, .102}, X * .170, Z * .033,
               {pigments[unsigned(i)], Finish::Paper, .76f});
    for (int j = 0; j < 8; ++j) {
      const auto w = j % 4 == 3 ? .115 : .171;
      page.panel({.5 * w - .086, -.0006, .058 - j * .024}, X * w, Z * .006,
                 ink);
    }
    page.rod({0, 0, .131}, {0, -.006, .131}, .007, brass);
  }
}

void courtyardGarden(const Maker &base, Box well, Id seed) {
  Vec center{Point(well.center()), -.02};
  const double radius = .5 * std::min(well.size().x, well.size().y);
  // The garden sits below the gallery and entirely inside the guard.
  auto planter = base.at(center);
  planter.turn({},
               {{.54 * radius, 0},
                {.54 * radius, .23},
                {.57 * radius, .23},
                {.57 * radius, .29},
                {.51 * radius, .29},
                {.51 * radius, .26}},
               porcelain, 24);
  planter.turn(Z * .26, {{.51 * radius, 0}, {.51 * radius, .015}},
               {{.056, .037, .024}, Finish::Stone, .98f}, 24);
  plant(planter.at(Z * .275), .79 * radius, seed);
  for (int i = 0; i < 6; ++i) {
    auto direction = tau * i / 6.;
    Vec radial{std::cos(direction), std::sin(direction), 0.};
    plant(planter.at(radial * (radius * .39) + Z * .275),
          (.29 + i % 2 * .06) * radius, derive(seed, 1524, i));
  }
}

// Join adjacent partition faces before cutting the trim at real door
// reveals. Nothing extends farther into the hall than the skirting.
void corridor(const Maker &base, const Plan &p, const Room &hall) {
  auto &level = p.levels[hall.floor];
  auto [a, b] = hall.clear;
  double limit = b.y;
  if (!p.stairs.empty()) {
    auto &stair = p.stairs[hall.floor ? hall.floor - 1 : 0];
    if (hall.id == (hall.floor ? stair.upper : stair.lower))
      limit = stair.well.lo.y;
  }
  bool lobby = p.planetary && !hall.floor && p.levels.size() >= 5;
  bool mail{}, notice{};
  if (!p.planetary && limit - a.y > 2.90)
    runner(base.at({(a.x + b.x) * .5, (a.y + limit) * .5, a.z}),
           limit - a.y - 1.1, p.building);
  bool signedFloor{}, framed{};
  for (bool left : {true, false}) {
    std::vector<Point> spans;
    for (auto i = level.firstPartition; i < level.endPartition; ++i) {
      auto [l, h] = p.barriers.at(i);
      if (l.z > a.z + .001 || std::abs(left ? h.x - a.x : l.x - b.x) > .001)
        continue;
      spans.push_back({std::max(l.y, a.y), std::min(h.y, limit)});
    }
    std::ranges::sort(spans, {}, [](Point q) { return q.x; });
    for (size_t i = 0; i < spans.size();) {
      auto [start, end] = std::pair{spans[i].x, spans[i].y};
      ++i;
      while (i < spans.size() && spans[i].x <= end + .00001)
        end = std::max(end, spans[i++].y);
      double width = end - start - .18;
      if (width < .32)
        continue;
      auto m =
          base.at({left ? a.x : b.x, .5 * (start + end), a.z}, left ? Y : -Y);
      wainscot(m, width);
      if (lobby && width > .90 && !mail && p.use==Use::Apartment) {
        mailBank(m.at({0,-.006,1.385}));
        mail = true;
      } else if (lobby && width > .96 && !notice) {
        noticeBoard(m.at({0,-.0095,1.44}));
        notice = true;
      } else if (!signedFloor && width > .58) {
        plaque(m.at(Z * 1.53), hall.floor + 1, 2, .095);
        signedFloor = true;
      } else if (!framed && width > 1.12) {
        botanical(m.at(Z * 1.58), hall.id);
        framed = true;
      }
    }
  }
}

void validate(const Plan &plan, const Building &building, unsigned floor) {
  if (!plan.building || plan.building != building.id ||
      floor >= plan.levels.size() || plan.doors.empty() ||
      !(plan.thickness > 0. && plan.thickness <= .5) ||
      plan.doors.front().from || !valid(plan.doors.front().closed) ||
      !valid(plan.levels[floor].inside))
    throw std::invalid_argument("invalid architectural detail address");
}
} // namespace

std::optional<Vec> detail::appendEntrance(Mesh &fittings, const Plan &plan,
                                          const Building &building,
                                          bool reduced) {
  validate(plan, building, 0);
  if (!fittings.subsets.empty())
    throw std::invalid_argument("cannot extend finalized shell fittings");
  for (auto &w : plan.windows)
    if (w.wall >= 4 || (!w.wall && !valid(w.opening)))
      throw std::invalid_argument("invalid entrance opening");
  Fitout result;
  result.mesh = std::move(fittings);
  auto sconce = portal(Maker{result}, plan, building, reduced);
  if (plan.planetary && building.use == Use::Shop) {
    // The surveyed shop has one canopy and a single operator for both wings.
    constexpr std::u32string_view labels[][3]{
        {U"BEAN AND LEAF", U"PECAN BAKERY", U"WILLOW TEA"},
        {U"GROVE MARKET", U"FRESH GROCERY", U"HARVEST MART"},
        {U"LINDEN BOOKS", U"MAPLE BOOKS", U"FIELD BOOKS"},
        {U"RIVER CLINIC", U"CEDAR PHARMACY", U"SAGE PHARMACY"}};
    constexpr glm::vec3 ink[]{{.24,.043,.027},{.022,.103,.092},{.18,.087,.041},{.05,.083,.18}};
    auto label = labels[plan.storefront][building.designKey() % 3];
    const auto &door = plan.doors.front().closed;
    auto board = Maker{result}.at({door.center().x,-.90,door.hi.z+.206});
    auto width = door.size().x + 1.31;
    board.box({}, {width,.044,.222}, {ink[plan.storefront], Finish::Lacquer,.44f});
    double pitch = std::min(.024,width/(6.*label.size()+4.));
    for (size_t i=0; i<label.size(); ++i) {
      auto glyph = hud::bitmap(label[i],7);
      for (int y=0; y<glyph.height; ++y)
        for (int x=0; x<glyph.width; ++x)
          if (glyph.coverage[y*glyph.width+x])
            board.panel({(6.*(double(i)-.5*label.size())+x+.5)*pitch,-.024,(3.-y)*pitch},
                        X*pitch,Z*pitch,{{.91,.81,.60},Finish::Ceramic,.47f});
    }
  }
  fittings = std::move(result.mesh);
  return sconce;
}

Mesh architecturalDetails(const Plan &plan, const Building &building,
                          unsigned floor) {
  validate(plan, building, floor);
  Fitout result;
  Maker m{result};
  if (!floor && plan.levels.front().court)
    courtyardGarden(m, *plan.levels.front().court, plan.building);
  for (auto &room : plan.rooms) {
    if (room.floor != floor)
      continue;
    if (!valid(room.clear))
      throw std::invalid_argument("invalid architectural trim room");
    if (room.purpose == Purpose::Hall) {
      corridor(m, plan, room);
      continue;
    }
    for (auto &w : plan.windows) {
      if (w.room != room.id)
        continue;
      if (w.wall >= 4 || !valid(w.opening))
        throw std::invalid_argument("invalid trim opening");
      dress(m, w, room);
    }
  }
  auto &mesh = result.mesh;
  if (!mesh.indices.empty()) {
    mesh.finalize();
    mesh.vertices.shrink_to_fit();
    mesh.indices.shrink_to_fit();
  }
  return std::move(mesh);
}
} // namespace omg::city::home
