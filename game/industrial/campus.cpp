#include "game/industrial/models.hpp"
#include "game/xiangzhou/presentation.hpp"
namespace omg::industrial {
namespace {
using namespace architecture;
using enum Program;
using B = Tooling;
constexpr Finish cement{{.519, .533, .528}, Surface::Concrete},
    flooring{{.57, .591, .57}, Surface::Epoxy},
    green{{.069, .327, .188}, Surface::Epoxy};
constexpr std::array titles{
    U"M01 BODY IN WHITE",       U"P02 PRESS  +  BODY SHOP",
    U"A03 FINAL ASSEMBLY",      U"W04 PARTS LOGISTICS",
    U"R05 ENGINEERING",         U"E06 PLANT SERVICES",
    U"C07 PRECISION MACHINING", U"F08 FOOD  /  COLD CHAIN"};
void parapet(B &b, const Hall &h) {
  double w = h.width * .5, d = h.depth, z = h.height;
  Finish cladding{h.palette.skin, Surface::Rib},
      cap{h.palette.band, Surface::Steel};
  auto sheetRoof = [&](double x, double end, double a, double e) {
    V u{end - x, 0, e - a};
    auto n = glm::normalize(glm::cross(u, Y));
    b.box(cladding, {(x + end) * .5, d * .5, (a + e) * .5 + .092},
          {glm::length(u), d + .4, .184}, 0, {glm::normalize(u), Y, n});
    for (double y : {0., d}) {
      b.beam(cap, {x, y, a + .102}, {end, y, e + .102}, .21, .238);
      if (a != z || e != z)
        b.patch(cap, 1, 1, y == 0 ? -Y : Y, [&](double f, double v) {
          return V{std::lerp(x, end, f), y,
                   std::lerp(z - .06, std::lerp(a, e, f), v)};
        });
    }
  };
  switch (h.profile) {
  case Profile::Parapet:
    sheetRoof(-w, w, z, z);
    for (double y : {.03, d - .03})
      b.box(cap, {0, y, z + .238}, {2 * w, .228, .487});
    break;
  case Profile::Gable:
    sheetRoof(-w, 0, z, z + 1.985);
    sheetRoof(0, w, z + 1.985, z);
    break;
  case Profile::Stepped:
    sheetRoof(-w, -w * .61, z, z);
    sheetRoof(w * .61, w, z, z);
    sheetRoof(-w * .61, w * .61, z + 1.56, z + 1.56);
    for (double s : {-1., 1.}) {
      b.panel(glass, {w * .61 * s, d * .5, z + .823}, d * Y, 1.56 * Z);
      for (double y = 0; y < d; y += 1.41)
        b.box(cap, {w * .61 * s, y, z + .821}, {.123, .077, 1.62});
    }
    break;
  case Profile::NorthLight:
    for (int i = 0; i < 4; i++) {
      double x = -w + i * w * .5;
      sheetRoof(x, x + w * .5, z + 2.07, z);
      b.panel(glass, {x, d * .5, z + 1.064}, d * Y, 2.091 * Z);
      for (double y = .07; y < d; y += 1.38)
        b.box(cap, {x, y, z + 1.082}, {.081, .073, 2.16});
    }
    break;
  }
  for (double s : {-1., 1.}) {
    b.box(cap, {s * w, d * .5, z}, {.306, d + .381, .249});
    for (double y : {.6, d - .61}) {
      V p{s * (w + .194), y, 0};
      b.tube(steel, p + .245 * Z, p + z * Z, .086, 18);
      for (double a = .518; a < z; a += 1.805)
        b.tube(silver, p + a * Z, p + (a + .051) * Z, .096);
      b.bend(steel, p + .345 * Z, p + .126 * Z, p + .126 * Z + s * .197 * X,
             .086);
    }
  }
  for (int i = 0; i < 3; i++) {
    V p{w - .82 - i * .617, d - 1.21, z};
    b.tube(steel, p, p + Z * (1.76 + .18 * i), .166, 22);
    b.tube(navy, p + Z * (1.593 + .18 * i), p + Z * (1.689 + .18 * i), .216,
           24);
  }
  b.box(steel, {-w + 2.385, 2.652, z + .98}, {2.342, 2.57, 1.31}, .062);
  for (double y : {2.131, 3.26}) {
    b.tube(black, {-w + 2.385, y, z + 1.61}, {-w + 2.385, y, z + 1.668}, .487,
           28);
    for (int j = -3; j <= 3; j++)
      b.box(silver, {-w + 2.385, y + j * .129, z + 1.68}, {.943, .024, .029});
  }
}
void doors(B &b, const Hall &h) {
  double x = h.program == Warehouse ? 7. : h.width * .256;
  Finish band{h.palette.band, Surface::Steel};
  for (double s : {-1., 1.}) {
    b.box(band, {s * 1.074, 0, 1.395}, {.166, .263, 2.79});
    b.box(silver, {s * 1.012, -.127, 1.394}, {.036, .077, 2.771});
    b.box(steel, {s * 1.456, -.84, 2.968}, {.101, 1.65, .098});
    b.tube(silver, {s * 1.456, -1.526, 3.016}, {s * 1.456, -.108, 3.748}, .014);
    b.box(black, {x + s * 1.879, -.158, 2.143}, {.22, .361, 4.286}, .038);
    b.box(rubber, {x + s * 1.692, -.215, .556}, {.257, .477, .847}, .034);
    b.tube(gold, {x + s * 2.15, -.655, 0}, {x + s * 2.15, -.655, 1.167}, .096);
    for (int j = 0; j < 3; j++)
      b.tube(black, {x + s * 2.15, -.655, .404 + j * .246},
             {x + s * 2.15, -.655, .513 + j * .246}, .098);
  }
  b.box(steel, {0, 0, 2.75}, {2.19, .251, .135});
  b.panel(glass, {0, -.843, 3.025}, 3.21 * X, 1.652 * Y);
  b.box(lamp, {0, -1.613, 2.945}, {2.841, .044, .038});
  b.box(navy, {0, -.148, 3.9}, {6.349, .226, .799}, .028);
  b.box(steel, {x, 0, 2.099}, {3.72, .137, 4.198});
  for (int j = 0; j < 9; j++)
    b.box({{.471, .506, .517}}, {x, -.076, .234 + j * .467},
          {3.663, .048, .445}, .017);
  for (double a : {-1.124, 0., 1.124}) {
    b.box(black, {x + a, -.123, 2.113}, {.996, .071, .329}, .034);
    b.box(tint, {x + a, -.162, 2.113}, {.912, .046, .248}, .022);
  }
  b.box(navy, {x, -.135, 4.302}, {4.01, .388, .247});
  b.box(steel, {x, -.847, .032}, {3.18, 1.489, .061});
  for (int i = -9; i <= 9; i++)
    b.box(charcoal, {x + i * .156, -1.474, .067}, {.067, .148, .013});
}
void services(B &b, const Hall &h) {
  double w = h.width * .5, z = h.height, d = h.depth;
  for (int i = 0; i <= h.frame.spans; i++) {
    double y = .37 + (d - .74) * i / h.frame.spans;
    for (double s : {-1., 1.}) {
      V p{(w - .342) * s, y, 0};
      b.box(navy, p + Z * z * .5, {h.frame.section, .037, z});
      for (double q : {-1., 1.}) {
        V a = p + X * (q * h.frame.section * .5);
        b.box(navy, a + Z * z * .5, {.029, .312, z});
        for (double t : {-.183, .183})
          b.tube(silver, a + Y * t, a + Y * t + .113 * Z, .034, 6);
      }
      b.box(steel, p + .034 * Z, {.56, .489, .068});
      b.beam(steel, p + (z - 1.706) * Z, p + (z - .841) * Z - s * 1.283 * X,
             .207, .138);
      b.tube(silver, {s * w * .57, y, h.services.ductHeight},
             {s * w * .57, y, z}, .021);
    }
    for (double t : {z - .159, z - .907})
      b.box(navy, {0, y, t}, {2 * w - .44, .146, .139});
    int n = int(w * 1.6);
    for (int j = 0; j < n; j++) {
      V p{-w + h.width * j / n, y, z - .91 + .756 * (j % 2)};
      b.beam(steel, p, p + V{h.width / n, 0, j % 2 ? -.756 : .756}, .076, .078);
    }
    for (int k = -1; k <= 1; k++) {
      V p{k * w * .4, y, z - 1.217};
      b.box(steel, p, {2.25, .287, .109}, .023);
      b.box(lamp, p - .063 * Z, {2.17, .226, .033});
      for (double t : {-.98, .98})
        b.tube(silver, p + t * X, p + t * X + .345 * Z, .013);
    }
  }
  for (double x = -w + .48; x < w; x += 1.219)
    b.box(steel, {x, d * .5, z - .066}, {.087, d, .128});
  for (double s : {-1., 1.}) {
    double x = s * w * .57;
    double a = h.services.ductHeight - .183;
    b.tube(silver, {x, .112, a}, {x, d - .12, a}, .241, 28);
    b.patch(steel, int(d * 80), 1, Z, [&](double u, double v) {
      double theta = 2 * pi * u * d / .502;
      return V{x + .244 * std::sin(theta), .137 + (d - .34) * u + .023 * v,
               a + .244 * std::cos(theta)};
    });
    for (double y = .26; y < d - .21; y += 2.388)
      b.tube(steel, {x, y, a}, {x, y + .055, a}, .256, 24);
    for (double t : {-.18, .18})
      b.box(steel, {.76 * w * s + t, d * .5, z - 1.312}, {.054, d, .138});
    for (double y = .3; y < d - .11; y += .241)
      b.box(steel, {.76 * w * s, y, z - 1.371}, {.386, .036, .031});
    for (unsigned k = 0; k < h.services.circuits; k++)
      b.tube(k == 1 ? orange : rubber,
             {.76 * w * s - .09 + k * .07, .21, z - 1.324},
             {.76 * w * s - .09 + k * .07, d - .12, z - 1.324}, .029);
    if (h.services.crane)
      b.box(navy, {(w - .553) * s, d * .5, z - 2.457}, {.36, d, .352});
  }
  if (h.services.crane) {
    double y = d * .682;
    b.box(gold, {0, y, z - 2.095}, {h.width - .72, .552, .537}, .04);
    for (double t : {-.275, .275})
      b.box(gold, {0, y, z - 2.095 + t}, {h.width - .691, .694, .067});
    for (double x = -w + .7; x < w - .31; x += 1.382)
      b.box(steel, {x, y - .283, z - 2.095}, {.041, .061, .503});
    b.box(steel, {0, y, z - 2.445}, {1.15, .968, .265}, .044);
    for (double t : {-.11, .11})
      b.tube(black, {t, y, z - 2.57}, {t, y, z - 3.41}, .021);
    b.box(gold, {0, y, z - 3.397}, {.304, .209, .304}, .049);
    b.bend(steel, {0, y, z - 3.512}, {-.115, y, z - 3.964},
           {.244, y, z - 3.674}, .028);
  }
  V p{-w + .38, 2.344, .638};
  b.tube({{.641, .022, .019}}, p, p + .64 * Z, .132, 24);
  b.tube(ivory, p + .212 * Z, p + .373 * Z, .135, 24);
  b.bend(black, p + .673 * Z, p + .815 * Z + .397 * Y, p + .224 * Z + .219 * Y,
         .019);
  b.box(steel, {-w + .291, 4.33, 1.171}, {.362, 1.752, 2.341}, .027);
  for (int i = 0; i < 2; i++)
    b.panel(sheet(Surface::Warning), {-w + .477, 3.931 + i * .789, 1.719},
            .648 * Y, .107 * Z);
}
void offices(B &b, const Hall &h) {
  auto &well = h.plan.stairs.front();
  double m = h.height * .5;
  for (double s : {-1., 1.}) {
    b.box(cement, {s * (h.width * .25 + .5), h.depth * .5, m - .115},
          {h.width * .5 - 1., h.depth, .23});
    b.box(navy, {s * 1.278, 4., 1.634}, {.053, 3.851, 3.268});
    b.panel(glass, {s * 1.211, 11.97, 1.579}, 7.727 * Y, 3.16 * Z);
    if (s > 0)
      for (double x : {-2.5, 0., 2.5})
        b.tube(silver, {x, 4.33, m}, {x, 4.33, h.height}, .089);
    for (int j = 0; j < 3; j++)
      b.box(wood, {s * 3.231, 2.54 + j * 4., m + .74}, {2.47, 1.055, .136},
            .018);
  }
  for (unsigned i = 0; i < well.count; i++) {
    double t = (i + .5) / well.count;
    for (double s : {-1., 1.}) {
      double z = s > 0 ? m * (i + 1) / (2 * well.count)
                       : m * (1. - double(i) / well.count / 2);
      b.box(steel, {s * .501, 9 + 4 * t, z - .052},
            {.986, 4. / well.count, .104});
    }
  }
  b.box(steel, {0, 13.5, m * .5 - .05}, {2, 1, .1});
  b.box(cement, {0, 4.5, m - .115}, {2, 9, .23});
  for (double s : {-.979, .979})
    b.beam(silver, {s, 9, s > 0 ? .92 : m + .92}, {s, 13, m * .5 + .92}, .041,
           .041);
}
// Bake contact occlusion into the epoxy itself. No shadow decals competing
// for depth with the walkway paint. Only stationary equipment casts here.
void plantFloor(B &b, const Hall &h, Finish finish, double w, double d,
                double z) {
  using enum Machine;
  auto &vertices = b.layers[Surface::Epoxy].vertices;
  auto start = vertices.size();
  b.patch(
      finish, unsigned(ceil(w * 5)), unsigned(ceil(d * 5)), Z,
      [&](double u, double v) { return V{w * (u - .5), d * v, z}; },
      glm::vec2(w, d) / 2.65f);
  for (auto &unit : h.units) {
    if (unit.type == Crane || unit.type == Carrier)
      continue;
    auto half = Point(industry::specification(unit.type).size) * .5;
    for (auto i = start; i < vertices.size(); ++i) {
      auto &v = vertices[i];
      Point q = Point(v.position) - unit.at;
      Point delta = glm::abs(q) - half;
      if (delta.x > 1 || delta.y > 1)
        continue;
      double contact =
          .84 * (1. - glm::smoothstep(-.23, .84, std::max(delta.x, delta.y)));
      if (unit.type == Vessel || unit.type == Forklift) {
        bool vat = unit.type == Vessel;
        Point center = vat ? Point(0) : Point(0, .7085);
        auto foot =
            glm::abs(q - center) - (vat ? Point(.68, .66) : Point(.786, .8805));
        contact =
            .42 * (1. - glm::smoothstep(.4, 1.73, glm::length(q - center))) +
            .55 * (1. - glm::smoothstep(.01, .422, glm::length(foot)));
      }
      v.albedo *= float(1. - contact);
    }
  }
}
Model building(const Hall &h) {
  B b;
  double w = h.width * .5, z = h.height, d = h.depth;
  auto wear = exposure(h.palette.condition);
  Finish band{h.palette.band, Surface::Steel};
  Finish skin{h.envelope.finish, h.program == Food || h.program == Office
                                     ? Surface::Matte
                                     : Surface::Rib};
  double upper = z - .51,
         lower = std::max(4.61, z - z * h.palette.glazing - .51);
  double dock = h.program == Warehouse ? 7. : h.width * .256;
  b.box(cement, {0, d * .5, -h.frame.plinth * .5}, {2 * w, d, h.frame.plinth});
  plantFloor(b, h, flooring, 2 * w, d, .014);
  for (double t : {-1., 1.}) {
    b.box(gold, {1.337 * t, d * .435, .022}, {.079, d * .87, .015});
    b.box(band, {t * (w - .041), d * .5, z - .177}, {.155, d, .658});
    b.box(h.program == Office ? glass : skin,
          {t * (w - .054), d * .5, (lower + 1.8) * .5}, {.136, d, lower - 1.8});
    b.box(cement, {t * (w - .071), d * .5, .895}, {.165, d, 1.79});
    b.panel(glass, {t * (w - .071), d * .5, (lower + upper) * .5}, d * Y,
            (upper - lower) * Z);
    for (double y = .26; y < d; y += 1.436)
      b.box(steel, {t * (w - .068), y, z * .5}, {.236, .089, z});
    for (double a : {-.236, .236})
      b.tube(steel, {t * (w + .294), d - 1.48 + a, .28},
             {t * (w + .294), d - 1.48 + a, z + .624}, .034);
    for (double j = .421; j < z + .5; j += .307)
      b.tube(silver, {t * (w + .294), d - 1.716, j},
             {t * (w + .294), d - 1.244, j}, .019);
  }
  plantFloor(b, h, green, 2.572, d * .864, .027);
  b.box(skin, {0, d - .066, z * .5}, {2 * w, .14, z});
  b.box(band, {0, 0, z - .245}, {2 * w, .215, .522});
  b.panel(glass, {0, 0, (lower + upper) * .5}, 2 * w * X, (upper - lower) * Z);
  for (double x = -w; x < w; x += 1.252)
    b.box(steel, {x, 0, (lower + upper) * .5}, {.061, .181, upper - lower});
  auto wall = [&](double a, double e, double bottom) {
    double x = .5 * (a + e);
    if (bottom == 0) {
      b.box(cement, {x, 0, .9}, {e - a, .218, 1.8});
      b.box({cement.c * float(1. - wear.splash), Surface::Concrete},
            {x, -.115, .226}, {e - a, .011, .45});
      b.box(silver, {x, -.13, 1.81}, {e - a, .095, .052});
    }
    double start = std::max(1.8, bottom);
    b.box(skin, {x, 0, (start + lower) * .5}, {e - a, .206, lower - start});
    for (double u = a + .17; u < e; u += 1.29) {
      double len = std::min(lower - start, .35 + 2. * wear.runoff);
      b.box({skin.c * float(1. - wear.runoff), Surface::Weathered},
            {u, -.111, lower - len * .5}, {.111, .009, len});
    }
  };
  wall(-w, -1, 0);
  wall(-1, 1, 2.72);
  wall(1, dock - 1.828, 0);
  wall(dock - 1.828, dock + 1.828, 4.182);
  wall(dock + 1.828, w, 0);
  for (double s : {-1., 1.})
    b.box({flooring.c * float(.84 - wear.oil), Surface::Epoxy},
          {dock + s * .945, 3.181, .018}, {.279, 6.29, .006});
  doors(b, h);
  parapet(b, h);
  services(b, h);
  if (h.program == Office)
    offices(b, h);
  // The far wall carries the incoming services in a continuous service strip.
  for (double x = -w + 1.; x < w - .5; x += 2.425) {
    b.box(steel, {x, d - .229, z * .478}, {.155, .198, z * .956});
    for (double t : {.13, .204})
      b.tube(silver, {x + t, d - .316, .33}, {x + t, d - .316, z * .685}, .026);
  }
  for (int j = 0; j < 4; j++) {
    double level = z * .678 + .137 * j;
    b.tube(j == 2 ? orange : steel, {-w + .18, d - .365, level},
           {w - .18, d - .365, level}, .047, 16);
  }
  if (!h.frame.core) {
    b.box(navy, {0, d - .405, z * .553}, {8.93, .162, 1.177}, .036);
    for (double s : {-1., 1.})
      for (int i = 0; i < 4; i++) {
        double x = (.516 + i * 1.107) * s;
        b.box(steel, {x, d - .43, 1.221}, {1.094, .565, 2.442}, .027);
        b.box({{.68, .703, .714}}, {x, d - .734, 1.239}, {.979, .055, 2.226},
              .015);
        b.panel(sheet(Surface::Warning), {x, d - .77, 1.764}, .74 * X,
                .104 * Z);
        for (int j = 0; j < 6; j++)
          b.box(charcoal, {x, d - .773, .343 + j * .066}, {.636, .022, .024});
        b.tube(navy, {x + .361, d - .799, 1.046}, {x + .361, d - .799, 1.33},
               .015);
      }
  }
  if (h.program == Assembly) {
    // Test gantry, door stillages and the wheel feed bank.
    for (double side : {-1., 1.}) {
      V p{-5.35, 15 + side * 2.22, 0};
      b.box(ivory, p + 2.18 * Z, {.37, .33, 4.36}, .067);
      b.box(lamp, p + V{.197, 0, 2.311}, {.035, .136, 3.274});
      if (side < 0)
        continue;
      for (int j = 0; j < 4; j++) {
        V tire{9.62, 4.8 + .364 * j, .382};
        b.tube(sheet(Surface::Tyre), tire - .143 * Y, tire + .143 * Y, .357,
               28);
        b.tube(silver, tire - .155 * Y, tire + .155 * Y, .235, 22);
        b.tube(steel, tire - .162 * Y, tire + .162 * Y, .105, 16);
      }
      b.box(steel, {9.62, 5.37, .018}, {1.04, 1.951, .036});
      b.box(blue, {8.55, 12.81, .374}, {3.216, .84, .717}, .038);
      for (int i = 0; i < 3; i++) {
        V base{7.47 + i * 1.075, 12.81, 1.12};
        b.box(enamel, base, {.932, .159, .786}, .038);
        b.panel(tint, base + Z * .662, .876 * X, .497 * Z);
        for (double a : {-.426, .426})
          b.box(charcoal, base + V{a, 0, .648}, {.061, .069, .626});
      }
    }
    b.box(silver, {-5.35, 15, 4.362}, {.381, 4.724, .233});
  }
  if (h.program == Food) {
    for (double x : {-8.42, -4.64}) {
      b.tube(silver, {x + 1.356, 2., 4.98}, {x + 1.356, d - .23, 4.98}, .082,
             24);
      for (double y : {6.55, 11.65})
        b.tube(steel, {x + 1.356, y - .063, 4.98}, {x + 1.356, y + .067, 4.98},
               .123, 18);
    }
    b.box(ivory, {4.933, d - 6.57, 2.329}, {9.577, .225, 4.658});
    b.box(steel, {4.902, d - 6.697, 1.877}, {3.611, .16, 3.754}, .043);
    for (double x : {3.063, 6.732})
      b.box(black, {x, d - 6.824, 1.89}, {.164, .38, 3.78});
    b.box(black, {4.9, d - 6.824, 3.788}, {3.754, .36, .141});
  }
  Model m = b.finish();
  if (!h.frame.core && h.program != Food)
    m.push_back(placard(titles[unsigned(h.program)], {0, d - .494, z * .553},
                        8.769 * X, 1.046));
  if (h.program == Food) {
    m.push_back(
        placard(U"F08 PROCESS", {-2.56, d - .494, z * .553}, 4.52 * X, .768));
    m.push_back(placard(U"F08 CHILLED STORAGE", {4.9, d - 6.701, 4.238},
                        4.506 * X, .559));
  }
  m.push_back(
      placard(titles[unsigned(h.program)], {0, -.267, 3.9}, 6.251 * X, .717));
  return m;
}
void fence(B &b, Point a, Point e) {
  auto u = e - a;
  int n = int(std::ceil(glm::length(u) / 3.45));
  for (int j = 0; j <= n; j++) {
    V p{a + u * (double(j) / n), 0};
    b.box(steel, p + Z * .966, {.087, .087, 1.932});
    b.box(cement, p + .126 * Z, {.24, .24, .252});
  }
  for (double z : {.16, 1.824})
    b.beam(navy, {a, z}, {e, z}, .052, .064);
  b.patch({{.012, .021, .028}, Surface::Wire}, 1, 1, Z,
          [&](double t, double v) { return V{a + t * u, .16 + 1.66 * v}; },
          {glm::length(u), 1.66});
}
Model grounds(const Campus &c) {
  B b;
  for (auto [lo, hi] : {std::pair{-27., 27.}, std::pair{39., 111.}}) {
    double x = (lo + hi) * .5;
    b.box({{.752, .764, .785}, Surface::Asphalt}, {x, 26, -.812},
          {hi - lo, 58, 1.616});
    fence(b, {lo, 55}, {hi, 55});
    for (double side : {lo, hi}) {
      fence(b, {side, -3}, {side, 24.3});
      fence(b, {side, 27.7}, {side, 55});
      for (double y : {4., 19., 33., 51.}) {
        V p{side == lo ? side + .44 : side - .44, y, 0};
        b.tube(steel, p, p + 6.42 * Z, .097, 16);
        b.tube(charcoal, p, p + .538 * Z, .181);
        V end = p + V{side == lo ? 1.946 : -1.946, 0, 6.673};
        b.bend(steel, p + Z * 6.28, p + Z * 6.681, end, .054);
        b.box(navy, end, {.873, .394, .15}, .049);
        b.box(lamp, end - Z * .076, {.769, .331, .035});
      }
    }
    for (double y : {22.7, 29.431})
      b.box(y < 26 ? ivory : gold, {x, y, .005}, {hi - lo, .094, .012});
    b.box(green, {x, 26, .019}, {hi - lo, 2.354, .029});
    for (double y : {24.78, 27.22})
      b.box(gold, {x, y, .017}, {hi - lo, .104, .031});
  }
  for (int j = 0; j < 39; j++) {
    double x = 27. + (j + .5) * 12 / 39.;
    b.patch(j % 2 ? ivory : charcoal, 3, 1, Z, [&](double u, double v) {
      Point p{x + (u - .5) * 12 / 39., 24.61 + 2.78 * v};
      return V{p, c.height(p) + .019};
    });
  }
  b.box({{.51, .52, .53}, Surface::Tile}, {14.8, -4.94, -.14},
        {9.36, 4.21, .282});
  b.box(cement, {105, -4.95, -.109}, {8.8, 4.06, .217});
  for (double x : {101.2, 108.8})
    b.box(gold, {x, -4.938, .007}, {.12, 3.984, .013});
  b.box(green, {13.6, -4.941, .014}, {2.144, 3.886, .012});
  for (double s : {-1., 1.})
    b.box(gold, {13.6 + 1.133 * s, -4.941, .012}, {.079, 3.886, .014});
  b.box(green, {6.806, -2.341, .045}, {11.26, .961, .023});
  for (double y : {-2.87, -1.81})
    b.box(gold, {6.806, y, .046}, {11.26, .062, .028});
  fence(b, {-27, -3}, {-1.68, -3});
  fence(b, {1.68, -3}, {2.22, -3});
  fence(b, {5.97, -3}, {12.15, -3});
  fence(b, {15.13, -3}, {27, -3});
  fence(b, {39, -3}, {100, -3});
  fence(b, {109, -3}, {111, -3});
  auto route = [&](double x, double a, double e) {
    b.box(green, {x, .5 * (a + e), .012}, {2.149, e - a, .023});
    for (double s : {-1., 1.})
      b.box(gold, {x + 1.133 * s, .5 * (a + e), .016}, {.079, e - a, .021});
  };
  route(13.6, -2.93, 24.82);
  for (auto &h : c.halls)
    if (h.program != Welding) {
      double y = h.entrance.y;
      route(h.entrance.x, std::min(y, 27.18), std::max(y, 24.82));
    }
  b.box(cement, {17.9, 1.6, .606}, {4.6, 4.3, 1.212});
  b.box(navy, {17.9, 1.6, 3.26}, {5.29, 4.96, .284}, .066);
  for (double s : {-1., 1.}) {
    b.panel(glass, {17.9, 1.6 + 2.136 * s, 2.177}, 4.497 * X, 1.923 * Z);
    b.panel(glass, {17.9 + 2.289 * s, 1.6, 2.177}, 4.247 * Y, 1.926 * Z);
    for (int j = -2; j <= 2; j++) {
      b.box(navy, {17.9 + 1.129 * j, 1.6 + s * 2.116, 2.175},
            {.09, .124, 2.003});
      b.box(navy, {17.9 + s * 2.217, 1.6 + j * 1.048, 2.175},
            {.118, .064, 2.017});
    }
    b.box(steel, {13.6 + s * 1.462, -.367, 2.13}, {.239, .238, 4.26});
    b.box(blue, {13.6 + s * 1.467, -.363, .611}, {.426, .415, 1.222}, .05);
    b.box(lamp, {13.6 + s * 1.467, -.575, 1.118}, {.346, .032, .083});
  }
  b.box(charcoal, {17.9, -.619, 1.043}, {3.886, .183, .382}, .021);
  b.box(wood, {17.92, .131, 1.383}, {3.32, 1.276, .084});
  b.box(steel, {17.313, .185, 1.657}, {.067, .072, .506});
  b.box(black, {17.313, .164, 1.969}, {.901, .089, .551}, .037);
  b.panel(sheet(Surface::Ready), {17.313, .115, 1.962}, .822 * X, .462 * Z);
  for (int i = 0; i < 4; i++)
    b.box(lamp, {16.424 + i * .96, 1.64, 3.099}, {.071, 3.318, .046});
  for (double x : {12.143, 15.061}) {
    b.box(charcoal, {x, -.501, 1.538}, {.192, .123, .351}, .02);
    b.box(lamp, {x, -.576, 1.609}, {.143, .043, .036});
    for (int i = 0; i < 9; i++)
      b.box(silver, {x + (i % 3 - 1) * .047, -.576, 1.534 - i / 3 * .039},
            {.029, .026, .021});
  }
  b.box(navy, {15.816, -.389, 4.1}, {8.476, .713, .98}, .076);
  b.box(lamp, {15.806, -.552, 3.605}, {8.172, .061, .029});
  b.box(steel, {105, -2.593, 4.975}, {9.446, .321, .36});
  for (double s : {-1., 1.})
    b.box(navy, {105 + s * 4.383, -2.593, 2.47}, {.335, .356, 4.94});
  b.box(cement, {99.654, 11.055, -.023}, {17.74, 27.271, .077});
  for (int i = 0; i < 24; i++) {
    double a = i * pi / 24;
    V p{99 + 6 * std::cos(a), 14 + 6 * std::sin(a), .022};
    b.box(gold, p, {.12, .426, .012}, 0,
          glm::dmat3(glm::rotate(glm::dmat4(1), a, Z)));
  }
  for (double x : {93., 105.})
    for (int j = 0; j < 12; j++)
      b.box(gold, {x, -1.86 + 1.298 * j, .021}, {.124, .761, .01});
  for (int i = 0; i < 5; i++)
    b.box(ivory, {21., 6.4 + 2.78 * i, .018}, {5.77, .062, .012});
  fence(b, {17.733, 36}, {24.931, 36});
  fence(b, {24.931, 36}, {24.931, 46});
  fence(b, {17.733, 36}, {17.733, 46});
  for (double x : {17.11, 25.331})
    for (double y : {34., 46.}) {
      V p{x, y, 0};
      b.tube(steel, p, p + 6.332 * Z, .099);
      b.box(navy, p + Z * 6.298, {.826, .247, .223});
    }
  for (double x : {17.11, 25.331})
    for (double side : {-.261, .261})
      b.patch(black, 32, 6, X, [&](double u, double v) {
        return V{x + side + .023 * std::sin(v * pi * 2), 34 + u * 12,
                 6.316 - u * (1 - u) * 3 + .023 * std::cos(v * pi * 2)};
      });
  Model m = b.finish();
  m.push_back(
      placard(U"SEC STAFF ACCESS", {17.9, -.716, 1.047}, 3.798 * X, .321));
  m.push_back(placard(U"B1  MOTOR WORKS   /   GATE 01", {15.816, -.751, 4.1},
                      8.174 * X, .884));
  m.push_back(placard(U"02  LOGISTICS   /   DOCK 04", {105, -2.761, 4.975},
                      8.591 * X, .351));
  return m;
}
} // namespace
void Models::campusModels(const architecture::Campus &c) {
  campusYard = grounds(c);
  auto vehicle = xiangzhou::car(vehicles::Model::electric);
  for (auto &piece : vehicle.parts)
    car.push_back({piece.mesh, piece.material});
  auto include = [&](const Unit &u) {
    if (u.type == Machine::Station || u.type == Machine::Pallet ||
        u.type == Machine::Tote)
      return;
    if (!equipmentModels.contains(u.type))
      equipmentModels.emplace(u.type, equipment(u.type));
  };
  for (auto &h : c.halls) {
    if (h.program != Welding)
      halls[unsigned(h.program)] = building(h);
    for (auto &u : h.units)
      include(u);
  }
  for (auto &u : c.outdoor)
    include(u);
}
} // namespace omg::industrial
