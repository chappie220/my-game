#include "engine/settlement/furnishing_items.hpp"

namespace omg::city::home {
namespace {
using namespace craft;

// All layouts look away from the hall, with the door at y=0. The first
// 82 cm stay free across the entire room even if the door is off centre.
struct Studio {
  Maker m;
  const Plan &plan;
  const Room &room;
  double width, depth;
  Id seed;
  Paint primary, accent;

  bool glazed(double center, double span) const {
    for (const auto &w : plan.windows) {
      if (w.room != room.id || (w.wall != 1 && w.wall != 3))
        continue;
      auto mid = glm::dot(w.opening.center() - m.origin, m.axes[0]);
      if (std::abs(mid - center) < (w.opening.size().y + span) * .5 + .074)
        return true;
    }
    return false;
  }
};

// Narrow lots still have space for a wall-mounted writing ledge. The wall
// brackets, including their diagonal braces, terminate below the sill.
void ledge(const Studio &s) {
  auto m = s.m.at({s.width * .5, s.depth - .132, 0});
  m.block({0, 0, .663}, {1.149, .255, .243});
  m.soft({0, 0, .755}, {1.149, .255, .045}, .026, oak);
  for (double x : {-.41, .41}) {
    m.box({x, .121, .64}, {.034, .02, .204}, iron);
    m.rod({x, .121, .56}, {x, -.08, .735}, .012, iron);
  }
  books(m.at({-.468, -.018, .7775}), 6, s.seed);
  journal(m.at({.066, .006, .7775}), s.primary);
  tea(m.at({.42, -.037, .7775}));
}

void sideboard(const Maker &m, Id seed) {
  m.block({0, 0, .289}, {.88, .39, .578});
  legs(m, .78, .32, .137, walnut);
  m.box({0, 0, .342}, {.864, .354, .424}, walnut);
  for (double x : {-.21, .21}) {
    m.box({x, -.183, .345}, {.413, .022, .398}, oak);
    m.box({x, -.205, .437}, {.134, .028, .017}, brass);
  }
  m.soft({0, 0, .561}, {.88, .39, .034}, .021, oak);
  books(m.at({-.356, -.052, .578}), 7, seed);
  plant(m.at({.21, .02, .578}), .49, seed);
}

void sofa(const Maker &m, double width, Paint cloth, Paint accent) {
  m.block({0, -.432, .427}, {width, .864, .854});
  legs(m.at({0, -.437, 0}), width - .14, .68, .113, walnut);
  m.box({0, -.429, .122}, {width - .038, .805, .043}, walnut);
  m.soft({0, -.431, .214}, {width, .85, .16}, .071, cloth);
  m.soft({0, -.082, .506}, {width - .014, .164, .589}, .058, cloth);
  for (double sign : {-1., 1.})
    m.soft({sign * (width * .5 - .076), -.458, .43}, {.152, .808, .373}, .06,
           cloth);

  int n = width > 2.13 ? 3 : width > 1.46 ? 2 : 1;
  double span = (width - .311) / n;
  for (int i = 0; i < n; ++i) {
    double x = span * (i - .5 * (n - 1));
    m.soft({x, -.55, .366}, {span - .008, .593, .16}, .073, cloth);
    m.tilted({x, -.24, .631}, -.14)
        .soft({}, {span - .009, .185, .435}, .078, cloth);
  }
  // Toss pillows tilt away from the sitter, resting on the seat.
  for (double sign : {-1., 1.}) {
    if (sign > 0 && width < 1.6)
      continue;
    auto p = m.at({sign * (width * .5 - .38), -.438, .617},
                  glm::normalize(Vec{1, sign * .14, 0}));
    p.tilted({}, -.22).soft({}, {.374, .144, .36}, .071,
                            sign > 0 ? cream : accent);
  }
}

void living(const Studio &s) {
  auto &m = s.m;
  auto w = s.width, d = s.depth, c = w * .5;
  double span = std::clamp(w - 1.34, 1.14, 2.36);
  sofa(m.at({c, d - .082, 0}), span, s.primary, s.accent);
  if (w - span > 2.53)
    sideboard(m.at({c + span * .5 + .59, d - .313, 0}), s.seed);
  if (w - span > 1.68) {
    auto p = m.at({c - span * .5 - .45, d - .467, 0});
    plant(p, 1.14, s.seed);
    p.block({0, 0, .18}, {.4, .4, .36});
  }

  const bool coffee = d >= 2.98;
  rug(m.at({c, d - (coffee ? 1.60 : 1.04), 0}), std::min(w - .3, span + .41),
      coffee ? 1.64 : 1.03, s.accent);
  if (coffee) {
    auto t = m.at({c, d - 1.81, 0});
    t.block({0, 0, .202}, {1.06, .535, .404});
    legs(t, .93, .45, .383, walnut);
    for (double x : {-.442, .442})
      t.rod({x, -.211, .157}, {x, .211, .157}, .018, brass);
    t.soft({0, 0, .181}, {.923, .392, .027}, .072, walnut);
    t.soft({0, 0, .381}, {1.06, .535, .046}, .104, maple);
    journal(t.at({-.249, .023, .404}, glm::normalize(Vec{1, .25, 0})), teal);
    tea(t.at({.221, .024, .404}));
  }
  if (!s.glazed(c, .86))
    print(m.at({c, d - .017, 1.594}), s.seed);
}

void bed(const Maker &m, double width, Paint accent) {
  m.block({0, -1.061, .43}, {width, 2.122, .86});
  legs(m.at({0, -1.059, 0}), width - .135, 1.91, .168, walnut);
  m.soft({0, -1.068, .213}, {width, 2.106, .159}, .037, oak);
  m.soft({0, -.048, .496}, {width, .094, .73}, .043, walnut);
  int panels = std::max(3, int(width / .216));
  double span = (width - .058) / panels;
  for (int j = 0; j < panels; ++j)
    m.soft({span * (j - .5 * (panels - 1)), -.104, .625},
           {span - .004, .049, .403}, .028, canvas);

  m.soft({0, -1.103, .368}, {width - .055, 1.974, .216}, .071, cream);
  m.soft({0, -1.30, .488}, {width - .024, 1.606, .125}, .087, cream);
  m.soft({0, -.611, .549}, {width - .029, .239, .054}, .035, canvas);
  m.soft({0, -1.716, .553}, {width - .011, .535, .039}, .042, accent);
  for (double y : {-1.936, -1.482})
    m.panel({0, y, .5729}, X * (width - .142), Y * .012, cream);
  unsigned pillows = width < 1.39 ? 1u : 2u;
  for (unsigned i = 0; i < pillows; ++i) {
    double x = (i - .5 * (pillows - 1)) * width * .46;
    m.tilted({x, -.332, .554}, .11)
        .soft({}, {std::min(.69, width * .88 / pillows), .39, .16}, .112,
              cream);
  }
}

void bedroom(const Studio &s) {
  const auto &m = s.m;
  double w = s.width, d = s.depth, c = w * .5;
  bool sideways = d < 3.06;
  if (sideways) {
    double span = std::min(s.glazed(1.144, 2.122) ? 1.16 : 1.42, d - .91);
    bed(m.at({.084, d - .088 - span * .5, 0}, Y), span, s.accent);
    if (w > 3.36)
      sideboard(m.at({2.846, d - .319, 0}), s.seed);
    return;
  }
  double span = std::clamp(w - 1.41, .94, 1.74);
  bed(m.at({c, d - .08, 0}), span, s.primary);
  rug(m.at({c, d - 1.932, 0}), std::min(w - .16, span + .82), 1.061, s.accent);
  if (w - span >= 1.97)
    for (double sign : {-1., 1.}) {
      auto t = m.at({c + sign * (span * .5 + .349), d - .33, 0});
      t.block({0, 0, .254}, {.49, .432, .508});
      legs(t, .39, .343, .266, walnut);
      t.soft({0, 0, .38}, {.49, .43, .253}, .021, oak);
      t.box({0, -.211, .38}, {.456, .019, .207}, maple);
      t.box({0, -.23, .411}, {.113, .021, .017}, brass);
      if (sign < 0) {
        t.turn({0, 0, .5065},
               {{.103, 0}, {.103, .015}, {.013, .032}, {.013, .232}}, brass);
        t.turn({0, 0, .716}, {{.134, 0}, {.094, .144}}, cream);
      } else {
        journal(t.at({0, 0, .5065}), s.accent);
      }
    }
  if (!s.glazed(c, .86))
    print(m.at({c, d - .017, 1.55}), s.seed);
}

void desk(const Studio &s) {
  auto &m = s.m;
  double c = s.width * .5, d = s.depth;
  auto t = m.at({c, d - .434, 0});
  double span = std::min(1.907, s.width - .3);
  t.block({0, 0, .382}, {span, .713, .764});
  legs(t, span - .108, .625, .733, iron);
  t.soft({0, 0, .742}, {span, .713, .044}, .026, oak);
  t.box({-.5 * span + .248, .032, .563}, {.39, .579, .314}, walnut);
  for (double z : {.495, .639}) {
    t.box({-.5 * span + .248, -.263, z}, {.383, .028, .134}, maple);
    t.box({-.5 * span + .248, -.286, z}, {.124, .02, .014}, brass);
  }

  // Keep a window overlook clear on the opposite half of the desk.
  t.soft({.117, .152, .778}, {.326, .191, .028}, .042, iron);
  t.box({.117, .204, .889}, {.083, .044, .211}, steel);
  auto screen = t.tilted({.117, .153, 1.136}, -.077);
  screen.soft({}, {.721, .051, .424}, .017, iron);
  screen.panel({0, -.026, 0}, X * .693, Z * .39, ink);
  t.soft({.117, -.164, .776}, {.453, .158, .024}, .022, iron);
  for (unsigned j = 0; j < 5; ++j)
    t.panel({.117, -.214 + .025 * j, .789}, X * .422, Y * .018,
            {{.134, .151, .149}, Finish::Ceramic, .48f});
  t.soft({.445, -.137, .782}, {.07, .112, .042}, .031, iron);
  books(t.at({-.5 * span + .068, .157, .764}), 6, s.seed);
  if (s.room.purpose == Purpose::Office)
    tea(t.at({-.5 * span + .138, -.122, .764}));
  else
    journal(t.at({-.5 * span + .213, -.124, .764}), s.accent);

  if (d > 2.225)
    chair(m.at({c + .118, d - 1.127, 0}), s.primary);
  if (s.width > 4.21)
    sideboard(m.at({c - 1.611, d - .353, 0}), s.seed);
}

// A recessed steel sink with an actual opening in the stone top.
void counter(const Maker &m, double span, Paint fronts, Id seed) {
  m.block({0, 0, .455}, {span, .658, .91});
  m.box({0, .019, .067}, {span - .078, .54, .134}, walnut);
  m.box({0, .012, .467}, {span - .03, .6, .678}, oak);
  for (double side : {-1., 1.})
    m.box({side * (span * .5 - .024), .012, .838}, {.018, .6, .064}, oak);
  m.box({0, .29, .838}, {span - .038, .025, .064}, oak);
  int modules = std::clamp(int(span / .61), 3, 7);
  double w = (span - .058) / modules;
  int oven = modules - 1;
  for (int i = 0; i < modules; ++i) {
    auto f = m.at({w * (i + .5 - .5 * modules), -.304, 0});
    if (i == oven) {
      f.box({0, 0, .489}, {w - .008, .028, .729}, iron);
      f.panel({0, -.015, .414}, X * (w - .097), Z * .446, ink);
      f.box({0, -.039, .694}, {w - .111, .048, .024}, steel);
      for (double sign : {-1., 1.})
        f.at({sign * .13, -.014, .788}, X, -Y)
            .turn({}, {{.035, 0}, {.033, .03}}, steel);
    } else {
      f.box({0, 0, .499}, {w - .011, .031, .726}, fronts);
      f.box({0, -.029, .779}, {.191, .03, .019}, brass);
    }
  }
  const double sink = -span * .5 + w * .5 + .07;
  auto top = [&](double l, double r, double y, double depth) {
    m.box({(l + r) * .5, y, .89}, {r - l, depth, .04}, porcelain);
  };
  top(-span * .5, sink - .24, 0, .658);
  top(sink + .24, span * .5, 0, .658);
  top(sink - .24, sink + .24, -.274, .11);
  top(sink - .24, sink + .24, .244, .17);
  // Cabinet material is recessed below the visible basin.
  m.box({sink, -.03, .814}, {.48, .378, .033}, steel);
  for (double sign : {-1., 1.}) {
    m.box({sink + sign * .238, -.03, .871}, {.005, .378, .078}, steel);
    m.box({sink, -.03 + sign * .187, .871}, {.469, .005, .078}, steel);
  }
  m.turn({sink, -.019, .8305}, {{.042, 0}, {.042, .002}}, iron);
  tap(m.at({sink, .222, .91}), steel);

  Vec hob{w * (oven + .5 - .5 * modules), 0, .91};
  m.soft(hob + Z * .009, {.608, .518, .018}, .027, ink);
  for (double x : {-.142, .142})
    for (double y : {-.116, .116})
      m.turn(hob + Vec{x, y, .018}, {{.094, 0}, {.089, .006}}, iron, 16);
  plant(m.at({-.176, .102, .91}), .416, seed);
  m.soft({.083, -.09, .925}, {.311, .306, .03}, .019, maple);
}

void kitchen(const Studio &s) {
  double c = s.width * .5, d = s.depth, span = std::min(s.width - .24, 3.78);
  auto &m = s.m;
  counter(m.at({c, d - .404, 0}), span, s.seed % 2 ? oak : walnut, s.seed);
  if (!s.glazed(c, .96)) {
    m.box({c, d - .14, 1.475}, {.952, .27, .04}, oak);
    for (double x : {c - .314, c + .314}) {
      m.box({x, d - .01, 1.39}, {.026, .018, .145}, brass);
      m.rod({x, d - .01, 1.33}, {x, d - .213, 1.455}, .008, brass);
    }
    books(m.at({c - .387, d - .153, 1.495}), 4, s.seed);
    tea(m.at({c + .276, d - .155, 1.495}));
  }
  if (d < 3.63 || s.width < 3.62)
    return;
  auto t = m.at({c, 1.621, 0});
  t.block({0, 0, .377}, {1.18, .781, .754});
  legs(t, 1.058, .698, .721, walnut);
  t.soft({0, 0, .73}, {1.18, .781, .048}, .102, maple);
  for (double sign : {-1., 1.}) {
    chair(t.at({sign * .927, 0, 0}, Y * sign), s.primary);
    t.turn({sign * .367, 0, .754},
           {{.09, 0}, {.119, .011}, {.101, .011}, {.069, .006}}, china, 16);
  }
  auto fruit = t.at({0, 0, .754});
  fruit.turn({}, {{.065, 0}, {.125, .094}, {.114, .094}, {.061, .027}}, clay);
  constexpr Color fruitColor[] = {
      {.73, .23, .025}, {.42, .52, .036}, {.63, .044, .021}};
  for (unsigned j = 0; j < 3; ++j) {
    auto angle = j * tau / 3;
    fruit.turn({.056 * std::cos(angle), .056 * std::sin(angle), .057},
               {{.015, 0}, {.042, .034}, {.037, .069}, {.012, .082}},
               {fruitColor[j], Finish::Leaf, .54f}, 10);
  }
}

void bath(const Studio &s) {
  auto &m = s.m;
  double c = s.width * .5, d = s.depth;
  double x = c - (s.width >= 3.91 ? 1.256 : .453);
  auto t = m.at({x, d - .397, 0});
  t.block({0, 0, .452}, {.852, .598, .904});
  legs(t, .767, .508, .246, walnut);
  t.box({0, 0, .502}, {.815, .53, .521}, oak);
  for (double z : {.377, .627}) {
    t.box({0, -.266, z}, {.783, .026, .226}, (s.seed & 1) ? maple : walnut);
    t.box({0, -.291, z}, {.149, .033, .015}, brass);
  }
  t.soft({0, 0, .759}, {.852, .598, .052}, .04, porcelain);
  basin(t.at({0, -.039, .785}));
  tap(t.at({0, .231, .785}), brass);
  if (!s.glazed(x, .752)) {
    auto mirror = m.at({x, d - .035, 1.494}, X, -Y);
    mirror.turn({}, {{.344, 0}, {.344, .026}}, brass, 24);
    mirror.turn(Z * .026, {{.327, 0}, {.327, .005}}, steel, 24);
  }

  auto wc = m.at({x + .941, d - .462, 0});
  wc.block({0, 0, .405}, {.419, .733, .81});
  wc.soft({0, .253, .495}, {.412, .207, .631}, .046, china);
  wc.turn({0, .249, .81}, {{.032, 0}, {.032, .007}}, steel);
  wc.turn({0, -.113, 0}, {{.15, 0}, {.131, .157}, {.2, .334}, {.2, .39}}, china,
          18);
  wc.soft({0, -.089, .411}, {.404, .549, .055}, .167, china);

  if (s.width < 3.91)
    return;
  auto tub = m.at({c + .955, d - .485, 0});
  tub.block({0, 0, .534 * .5}, {1.644, .79, .534});
  tub.turn({},
           {{.288, 0},
            {.31, .026},
            {.383, .43},
            {.394, .486},
            {.394, .521},
            {.381, .535},
            {.356, .535},
            {.344, .523},
            {.334, .48},
            {.269, .143},
            {.234, .096}},
           china, 24, true, 2.085);
  tub.turn({.396, 0, .096}, {{.041, 0}, {.041, .007}}, steel);
  tap(tub.at({.772, 0, .535}, -Y), steel);
  auto towel = fabric(s.seed >> 12);
  tub.soft({0, -.349, .56}, {.352, .185, .064}, .046, towel);
  tub.soft({0, -.407, .421}, {.347, .044, .275}, .017, towel);
}

void shop(const Studio &s) {
  auto &m = s.m;
  double c = s.width * .5, d = s.depth;
  for (double x : {c - .486, c + .486}) {
    auto r = m.at({x, d - .305, 0});
    auto shelves = s.glazed(x, .921) ? 2 : 4;
    double height = .102 + .383 * shelves;
    r.block({0, 0, height * .5}, {.92, .401, height});
    for (double sign : {-1., 1.})
      r.box({sign * .444, 0, height * .5}, {.032, .382, height}, walnut);
    for (int i = 0; i <= shelves; ++i) {
      double z = .08 + .383 * i;
      r.box({0, 0, z}, {.865, .39, .044}, oak);
      if (i == shelves)
        break;
      for (double offset : {-.388, .036}) {
        auto row = derive(s.seed, 973, 4 * i + 2 * (x > c) + (offset > 0));
        books(r.at({offset, -.079, z + .022}), 4 + row % 4, row);
      }
    }
  }
  if (d > 3.324 && s.width >= 2.95) {
    auto t = m.at({c, 1.373, 0});
    t.block({0, 0, .466}, {1.495, .63, .932});
    t.box({0, 0, .455}, {1.415, .578, .91}, oak);
    for (int i = -8; i <= 8; ++i)
      t.box({.079 * i, -.292, .455}, {.046, .029, .809}, walnut);
    t.soft({0, 0, .897}, {1.495, .63, .07}, .043, porcelain);
    t.soft({-.283, 0, .989}, {.344, .291, .114}, .036, iron);
    t.tilted({-.283, -.113, 1.122}, .275).box({}, {.312, .037, .208}, ink);
    plant(t.at({.426, .042, .932}), .527, s.seed);
  }
}

} // namespace

Fitout furnish(const Plan &plan, const Room &room) {
  auto size = room.clear.size();
  if (!std::isfinite(glm::length(room.clear.lo)) ||
      !std::isfinite(glm::length(size)) || size.x <= 0 || size.y <= 0 ||
      size.z <= 0)
    throw std::invalid_argument("invalid room bounds");
  if (room.purpose == Purpose::Hall || size.x < 1.15 - 1.e-7 ||
      size.y < 1.45 - 1.e-7 || size.z < 2.)
    return {};
  Fitout out;
  const auto door = std::ranges::find(plan.doors, room.id, &Door::to);
  bool positive = door == plan.doors.end() ||
                  door->closed.center().x < room.clear.center().x;
  Vec start = room.clear.lo + (positive ? Y * size.y : X * size.x);
  Maker m{out, start, glm::dmat3{positive ? -Y : Y, positive ? X : -X, Z}};
  Id seed = derive(plan.building, 971, room.id);
  Studio s{m,
           plan,
           room,
           size.y,
           size.x,
           seed,
           fabric(seed % 4),
           fabric(seed % 4 == 2 ? 0 : 4 + (seed >> 4) % 2)};
  // Reserve near a typical room's output. Drop any spare storage before
  // the renderer pins the immutable mesh for the duration of the visit.
  out.mesh.vertices.reserve(4096);
  out.mesh.indices.reserve(12480);

  // Minimum depth includes the entrance lane. Rooms squeezed by a
  // setback can still take a low console or writing ledge.
  auto place = [&](double depth, void (*populate)(const Studio &)) {
    if (size.x < 1.3 - 1.e-7)
      ledge(s);
    else if (size.x < depth - 1.e-7 || size.y < 2.4 - 1.e-7)
      sideboard(m.at({s.width * .5, s.depth - .262, 0}), s.seed);
    else
      populate(s);
  };
  switch (room.purpose) {
  case Purpose::Living:
    place(1.78, living);
    break;
  case Purpose::Kitchen:
    place(1.57, kitchen);
    break;
  case Purpose::Bedroom:
    place(1.65, bedroom);
    break;
  case Purpose::Study:
  case Purpose::Office:
    place(1.63, desk);
    break;
  case Purpose::Bath:
    place(1.68, bath);
    break;
  case Purpose::Shop:
    place(1.36, shop);
    break;
  case Purpose::Hall:
    break;
  }
  out.mesh.finalize();
  out.mesh.vertices.shrink_to_fit();
  out.mesh.indices.shrink_to_fit();
  return out;
}
} // namespace omg::city::home
