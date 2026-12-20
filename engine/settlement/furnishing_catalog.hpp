#pragma once

#include "engine/settlement/furnishing_facilities.hpp"

namespace omg::city::home::rooms {
inline void shelf(const Maker &m, Unit type, double height, Id seed,
                  Paint timber) {
  const unsigned tiers = height > 1. ? 4 : 2;
  for (double s : {-1., 1.})
    m.box({s * .451, 0, height * .5}, {.03, .406, height}, timber);
  m.box({0, .189, height * .5}, {.872, .028, height}, walnut);
  for (unsigned i = 0; i <= tiers; ++i) {
    auto z = .109 + .38 * i;
    m.box({0, -.012, z - .018}, {.872, .372, .036}, timber);
    if (i == tiers)
      break;
    tabletop(m, z, [&](auto t) {
      if (type == Unit::Books || type == Unit::Library) {
        books(t.at({-.408, -.067, 0}), 8, derive(seed, 911, i));
        books(t.at({.025, .01, 0}), 8, derive(seed, 912, i));
      } else if (type == Unit::Produce) {
        for (double sign : {-1., 1.}) {
          auto tray = t.at({sign * .214, 0, 0});
          tray.box({0, 0, .009}, {.403, .313, .018}, maple);
          for (double y : {-.148, .148})
            tray.box({0, y, .055}, {.403, .017, .074}, oak);
          for (double x : {-.193, .193})
            tray.box({x, 0, .055}, {.017, .279, .074}, oak);
          for (int j = -1; j <= 1; ++j)
            for (double y : {-.063, .063}) {
              auto fruit = sign < 0
                               ? clay
                               : Paint{{.471, .625, .054}, Finish::Leaf, .49f};
              tray.turn({.118 * j, y, .018},
                        {{.029, 0}, {.055, .048}, {.049, .09}, {.013, .101}},
                        fruit, 8);
            }
        }
      } else if (type == Unit::Bakery) {
        t.box({0, 0, .009}, {.78, .293, .018}, walnut);
        for (int j = -1; j <= 1; ++j) {
          auto loaf = t.at({.245 * j, 0, .018});
          loaf.soft({0, 0, .066}, {.192, .248, .132}, .083,
                    {{.658, .244, .05}, Finish::Paper, .81f});
          for (int k = -1; k <= 1; ++k)
            loaf.soft({0, .045 * k, .131}, {.114, .013, .008}, .005, canvas);
        }
      } else {
        for (int j = -3; j <= 3; ++j) {
          auto pack = t.at({.116 * j, -.086, 0});
          double h = .166 + .03 * ((i + 3 + j) % 3);
          pack.box({0, 0, h * .5}, {.102, .16, h}, pulp);
          pack.panel({0, -.0805, h * .69}, X * .102, Z * .036,
                     {{.026, .295, .249}, Finish::Paper, .86f});
          pack.panel({0, -.0805, h * .29}, X * .061, Z * .015, iron);
        }
      }
    });
  }
}

inline void writeDesk(const Maker &m, double span, Paint timber, Paint book,
                      Id seed) {
  legs(m, span - .10, .60, .739, iron);
  m.soft({0, 0, .742}, {span, .713, .044}, .022, timber);
  double x = -span * .5 + .222;
  m.box({x, 0, .556}, {.336, .57, .329}, walnut);
  for (double z : {.482, .635}) {
    m.box({x, -.296, z}, {.33, .022, .147}, timber);
    m.box({x, -.322, z}, {.119, .03, .021}, brass);
  }
  tabletop(m, .764, [&](auto t) {
    t.soft({.117, .152, .014}, {.326, .191, .028}, .042, iron);
    t.box({.117, .204, .125}, {.083, .044, .211}, steel);
    auto screen = t.tilted({.117, .153, .372}, -.077);
    screen.soft({}, {.721, .051, .424}, .017, iron);
    screen.panel({0, -.026, 0}, X * .693, Z * .39, ink);
    t.soft({.117, -.164, .012}, {.453, .158, .024}, .022, iron);
    for (unsigned j = 0; j < 5; ++j)
      t.panel({.117, -.214 + .025 * j, .0244}, X * .422, Y * .018, steel);
    t.soft({.445, -.137, .018}, {.07, .112, .036}, .016, iron);
    books(t.at({x - .15, .157, 0}), 6, seed);
    journal(t.at({x, -.124, 0}), book);
  });
}

inline void bathFixture(const Maker &m, Unit type, Paint timber) {
  if (type == Unit::WC) {
    m.soft({0, .253, .495}, {.412, .207, .631}, .046, china);
    m.turn({0, .249, .81}, {{.032, 0}, {.032, .007}}, steel);
    m.turn({0, -.113, 0}, {{.15, 0}, {.131, .157}, {.2, .334}, {.2, .39}},
           china, 18);
    m.soft({0, -.089, .411}, {.404, .549, .055}, .167, china);
  } else if (type == Unit::Vanity) {
    legs(m, .767, .508, .246, walnut);
    m.box({0, 0, .502}, {.815, .53, .521}, timber);
    for (double z : {.377, .627}) {
      m.box({0, -.266, z}, {.783, .026, .226}, timber);
      m.box({0, -.291, z}, {.149, .033, .015}, brass);
    }
    m.soft({0, 0, .759}, {.852, .598, .052}, .04, porcelain);
    tabletop(m, .785, [](auto t) { basin(t.at({0, -.039, -.001})); });
    tabletop(m, .785, [](auto t) { tap(t.at({0, .231, 0}), brass); });
  } else if (type == Unit::Shower) {
    m.soft({0, 0, .038}, {.99, .99, .076}, .037, porcelain);
    m.turn({0, 0, .076}, {{.052, 0}, {.052, .004}}, steel);
    for (int i = -2; i <= 2; ++i)
      m.panel({0, i * .014, .0805}, X * .074, Y * .006, iron);
    for (double x : {-.467, .467}) {
      m.box({x, .456, 1.05}, {.027, .042, 1.967}, iron);
      m.box({x, -.456, 1.05}, {.027, .042, 1.967}, iron);
      m.box({x, 0, 2.028}, {.024, .94, .029}, iron);
      m.box({x, 0, 1.052}, {.009, .89, 1.925},
            {{.411, .639, .624}, Finish::ReededGlass, .21f});
    }
    m.box({0, .46, .995}, {.928, .032, 1.85},
          {{.658, .7, .69}, Finish::Tile, .27f});
    m.rod({0, .384, .88}, {0, .384, 1.952}, .017, steel);
    m.rod({0, .384, 1.946}, {0, .195, 1.946}, .017, steel);
    m.turn({0, .195, 1.911}, {{.106, 0}, {.102, .019}, {.021, .036}}, steel);
    m.box({0, .404, .885}, {.265, .107, .055}, steel);
  } else {
    m.turn({},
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
    m.turn({.396, 0, .096}, {{.041, 0}, {.041, .007}}, steel);
    tap(m.at({.772, 0, .535}, -Y), steel);
    m.soft({0, -.349, .56}, {.352, .185, .064}, .046, canvas);
    m.soft({0, -.407, .421}, {.347, .044, .275}, .017, canvas);
  }
}

inline void cabinet(const Maker &m, const Item &unit, Paint timber) {
  auto [width, depth, height] =
      std::tuple(unit.size.x, unit.size.y, unit.size.z);
  auto body = unit.type == Unit::Fridge
                  ? Paint{steel.color, Finish::Brushed, .335f}
                  : timber;
  bool stone = unit.type == Unit::Island || unit.type == Unit::Return;
  const double carcass = height - (stone ? .044 : 0.);
  m.box({0, .03, carcass * .5}, {width - .02, depth - .08, carcass}, body);
  if (stone)
    m.box({0, 0, height - .022}, {width, depth, .044}, porcelain);
  int n = std::max(1, int(width / .43));
  auto panel = (width - .035) / n;
  for (int j = 0; j < n; ++j) {
    double x = panel * (j - .5 * (n - 1));
    m.box({x, -depth * .5 + .063, height * .5},
          {panel - .009, .014, height - .13}, body);
    m.box({x + (panel * .5 - .078), -depth * .5 + .037, height * .6},
          {.017, .038, .209}, body.finish == Finish::Brushed ? iron : brass);
  }
}

inline void make(const Maker &m, const Item &u, Id seed, Purpose purpose,
                 unsigned shop) {
  const auto theme = m.fit.theme;
  auto cloth = fabric(std::array<unsigned, 4>{1, 2, 3, 0}[theme]);
  auto accent = fabric(std::array<unsigned, 4>{5, 4, 0, 5}[theme]);
  Paint timber = std::array{oak, walnut, maple, oak}[theme];
  Paint leather{{.298, .106, .046}, Finish::Leather, .57f};
  auto w = u.size.x;
  auto d = u.size.y;
  switch (u.type) {
  case Unit::Rack:
    rack(m, seed);
    break;
  case Unit::Pallet:
    pallet(m, seed);
    break;
  case Unit::Press:
    press(m, seed);
    break;
  case Unit::Tools:
    toolChest(m);
    break;
  case Unit::Lane:
    for (double s : {-1., 1.}) {
      m.panel({0, s * (.5 * d - .04), .003}, (w - .02) * X, .079 * Y, hazard);
      m.panel({s * (.5 * w - .04), 0, .003}, .079 * X, (d - .16) * Y, hazard);
    }
    break;
  case Unit::Information:
    serviceCounter(m, timber);
    break;
  case Unit::Waiting:
    waiting(m, w, cloth);
    break;
  case Unit::Bulletin:
    bulletin(m, seed);
    break;
  case Unit::ReadingTable:
    studyTable(m, timber, accent);
    break;
  case Unit::Couch:
    sofa(m.at(Y * .432), w, theme == 1 ? leather : cloth, accent);
    break;
  case Unit::Lounge:
    sofa(m.at(Y * .432), w, leather, accent);
    break;
  case Unit::Bed:
    bed(m.at(Y * 1.061), w, cloth);
    break;
  case Unit::Runner:
    if (purpose == Purpose::Bedroom) {
      m.box({0, 0, .006}, {w, d, .012}, {accent.color, Finish::Rug, .86f});
      for (double side : {-1., 1.})
        for (double inset : {.055, .086, .143})
          m.panel({side * (w * .5 - inset), 0, .0126}, X * .017, Y * d,
                  {cloth.color, Finish::Rug, .82f});
    } else {
      rug(m, w, d, theme == 0 ? cloth : accent);
    }
    break;
  case Unit::Mat:
    m.box({0, 0, .006}, {w, d, .012}, {{.304, .218, .129}, Finish::Coir, .93f});
    break;
  case Unit::Art:
    if (purpose == Purpose::Bath) {
      auto mirror = m.at({0, .018, 0}, X, -Y);
      mirror.turn({}, {{.324, 0}, {.324, .026}}, brass, 24);
      mirror.turn(Z * .026, {{.304, 0}, {.304, .005}}, steel, 24);
    } else if (purpose == Purpose::Bedroom) {
      // A pair of inset botanical panels over the headboard.
      for (double side : {-1., 1.}) {
        auto panel = m.at({side * .192, .004, 0});
        panel.box({}, {.343, .028, .493}, timber);
        panel.panel({0, -.0145, 0}, X * .307, Z * .457, pulp);
        panel.panel({0, -.015, 0}, X * .008, Z * .328, brass);
        for (int i = 0; i < 5; ++i) {
          double s = i % 2 ? side : -side;
          auto leaf = panel.at({s * .047, -.0155, -.112 + i * .054}, X, -Y);
          leaf.turn({}, {{.042, 0}, {.042, .001}}, i % 2 ? cloth : accent, 12);
        }
      }
    } else
      print(m.at({0, .004, 0}), seed);
    break;
  case Unit::Coffee:
    legs(m, .93, .45, .383, walnut);
    for (double x : {-.442, .442})
      m.rod({x, -.211, .157}, {x, .211, .157}, .018, brass);
    m.soft({0, 0, .181}, {.923, .392, .027}, .072, walnut);
    m.soft({0, 0, .381}, {1.06, .535, .046}, .104, timber);
    tabletop(m, .404, [&](auto t) {
      journal(t.at({-.249, .023, 0}, glm::normalize(Vec{1, .25, 0})), cloth);
    });
    tabletop(m, .404, [](auto t) { tea(t.at({.221, .024, 0})); });
    break;
  case Unit::Nightstand:
    legs(m, .39, .343, .266, walnut);
    m.soft({0, 0, .38}, {.49, .43, .253}, .021, timber);
    m.box({0, -.211, .38}, {.456, .019, .207}, maple);
    tabletop(m, .5065, [](auto t) {
      t.turn({}, {{.103, 0}, {.103, .015}, {.013, .032}, {.013, .232}}, brass);
      t.turn({0, 0, .21}, {{.134, 0}, {.094, .144}}, cream);
    });
    break;
  case Unit::Counter:
    counter(m, w, timber, seed);
    break;
  case Unit::Island:
  case Unit::Fridge:
  case Unit::Filing:
  case Unit::Locker:
  case Unit::Return:
    cabinet(m, u, timber);
    break;
  case Unit::Seat:
    chair(m, purpose == Purpose::Office ? leather : cloth);
    break;
  case Unit::Table:
  case Unit::Meeting:
    legs(m, 1.058, .698, .721, walnut);
    m.soft({0, 0, .73}, {w, d, .048}, .102, timber);
    tabletop(m, .754, [&](auto t) {
      for (double sign : {-1., 1.}) {
        auto set = t.at({sign * .367, 0, 0});
        if (u.type == Unit::Meeting)
          journal(set, cloth);
        else
          set.turn({}, {{.09, 0}, {.119, .011}, {.101, .011}, {.069, .006}},
                   china, 16);
      }
      if (u.type == Unit::Meeting)
        tea(t);
      else {
        t.turn({}, {{.065, 0}, {.125, .094}, {.114, .094}, {.061, .027}}, clay);
        for (unsigned i = 0; i < 3; ++i) {
          auto phase = tau * i / 3.;
          t.turn({.056 * std::cos(phase), .056 * std::sin(phase), .027},
                 {{.013, 0}, {.041, .044}, {.015, .075}},
                 i == 1 ? clay : accent, 10);
        }
      }
    });
    break;
  case Unit::Desk:
    writeDesk(m, w, timber, accent, seed);
    break;
  case Unit::Library:
  case Unit::Bakery:
  case Unit::Produce:
  case Unit::Medicine:
  case Unit::Books:
    shelf(m, u.type, u.size.z, seed, timber);
    break;
  case Unit::Vanity:
  case Unit::WC:
  case Unit::Shower:
  case Unit::Tub:
    bathFixture(m, u.type, timber);
    break;
  case Unit::Media:
    m.box({0, 0, .206}, {1.41, .39, .412}, timber);
    for (double x : {-.47, 0., .47})
      m.box({x, -.196, .218}, {.463, .008, .357}, walnut);
    tabletop(m, .412, [](auto t) {
      t.soft({0, 0, .019}, {.465, .25, .038}, .018, iron);
      t.box({0, 0, .134}, {.128, .062, .206}, iron);
      t.soft({0, -.026, .507}, {1.205, .063, .712}, .023, iron);
      t.panel({0, -.058, .507}, X * 1.183, Z * .685, ink);
    });
    break;
  case Unit::Checkout:
    m.box({0, 0, .455}, {1.415, .578, .91}, timber);
    for (int i = -8; i <= 8; ++i)
      m.box({.079 * i, -.292, .455}, {.046, .029, .809}, walnut);
    m.soft({0, 0, .897}, {w, d, .07}, .043, porcelain);
    tabletop(m, .932, [&](auto t) {
      t.soft({-.283, 0, .057}, {.344, .291, .114}, .036, iron);
      t.tilted({-.283, -.113, .184}, .275).box({}, {.312, .037, .182}, ink);
    });
    tabletop(m, .932, [&](auto t) { plant(t.at({.426, .042, 0}), .27, seed); });
    break;
  case Unit::Kiosk:
    m.box({0, 0, .245}, {w, d, .49}, timber);
    tabletop(m, .49, [&](auto t) {
      t.box({-.273, 0, .063}, {.205, .216, .126}, iron);
      t.box({-.273, -.092, .158}, {.188, .024, .103}, ink);
      if (shop == 2)
        books(t.at({-.086, 0, 0}), 9, seed);
      if (shop == 0)
        for (double x : {0., .198})
          t.soft({x, 0, .057}, {.16, .166, .114}, .051, clay);
      if (shop == 1)
        for (int j = 0; j < 4; ++j)
          t.turn({-.044 + .124 * j, 0, 0},
                 {{.022, 0}, {.056, .051}, {.013, .103}}, clay, 8);
      if (shop == 3)
        for (int j = 0; j < 4; ++j) {
          auto pack = t.at({-.044 + .124 * j, 0, 0});
          pack.box({0, 0, .114}, {.106, .17, .228}, pulp);
          pack.panel({0, -.0855, .16}, X * .097, Z * .055, teal);
        }
    });
    break;
  case Unit::Plant:
    plant(m, 1.10, seed);
    break;
  case Unit::Ottoman:
  case Unit::Bench:
  case Unit::Console:
    legs(m, w - .112, d - .085, .339, walnut);
    m.soft({0, 0, .358}, {w, d, .044}, .022, timber);
    m.soft({0, 0, .411}, {w - .032, d - .015, .068}, .027, cloth);
    if (u.type == Unit::Bench)
      m.box({0, 0, .138}, {w - .121, d - .055, .034}, timber);
    break;
  }
}

inline Fitout fit(const Plan &plan, const Room &room) {
  // All four galleries form a continuous clear path round the void.
  if (room.purpose == Purpose::Hall && (plan.levels[room.floor].court || plan.lift))
    return {};
  Constraints constraints(plan, room);
  auto arrangement = solve(constraints, plan.storefront);
  Fitout out;
  out.theme = interiorTheme(plan.building);
  if (!arrangement) {
    if (room.purpose!=Purpose::Hall)
      throw std::logic_error("no accessible installation for a functional room");
    return out;
  }
  out.layout = arrangement->variant;
  out.wall = arrangement->wall;
  out.core = arrangement->goal;
  out.mesh.vertices.reserve(4096);
  out.mesh.indices.reserve(12480);
  for (auto &item : arrangement->list) {
    auto center = item.bounds.center();
    if (item.mount != Mount::Wall)
      center.z = item.bounds.lo.z;
    Maker m{out, center, {item.right, glm::cross(Z, item.right), Z}};
    auto first = m.start();
    // Shared turned/soft furniture already supplies its own exact blocker.
    auto kind = item.type;
    bool fitted = kind == Unit::Couch || kind == Unit::Lounge ||
                  kind == Unit::Seat || kind == Unit::Bed ||
                  kind == Unit::Counter;
    if (!fitted && item.mount == Mount::Floor)
      out.obstacles.push_back(item.bounds);
    make(m, item, derive(constraints.seed, 1248, first), room.purpose,
         plan.storefront);
    out.pieces.push_back({item.bounds, first, m.start(), item.mount});
  }
  for (auto &v : out.mesh.vertices)
    if (v.metalRough.x == finish(Finish::Oak, 0).x && v.albedo == walnut.color)
      v.metalRough.x = finish(Finish::Walnut, 0).x;
  // Glass shares the room vertex buffer. Keep the transparent index range
  // separate so the interior depth and shadow passes only see solid parts.
  if (room.purpose == Purpose::Bath) {
    auto &mesh = out.mesh;
    std::vector<unsigned> screens;
    auto split = std::remove_if(
        mesh.indices.begin(), mesh.indices.end(), [&](unsigned i) {
          if (mesh.vertices[i].metalRough.x != finish(Finish::ReededGlass, 0).x)
            return false;
          screens.push_back(i);
          return true;
        });
    if (!screens.empty()) {
      auto count = unsigned(split - mesh.indices.begin());
      mesh.subsets = {{0, count, 0}, {count, unsigned(screens.size()), 1}};
      std::copy(screens.begin(), screens.end(), split);
    }
  }
  out.mesh.finalize();
  out.mesh.vertices.shrink_to_fit();
  out.mesh.indices.shrink_to_fit();
  return out;
}
} // namespace omg::city::home::rooms
