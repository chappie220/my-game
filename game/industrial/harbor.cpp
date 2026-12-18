#include "game/industrial/fabrication.hpp"
#include "game/industrial/rail_models.hpp"
namespace omg::industrial {
namespace {
using namespace shop;
using B = Tooling;
constexpr Finish floorTile{{.623, .592, .526}, Surface::Tile},
    white{{.801, .802, .747}, Surface::Enamel},
    ceramic{{.335, .442, .461}, Surface::Enamel},
    seaGlass{{.064, .219, .284}, Surface::Tint},
    pavement{{.128, .14, .151}, Surface::Asphalt},
    signalGreen{{.098, .83, .396}, Surface::Green};
double wave(double x, double y) {
  return 12.3 + 2.16 * cos((x - 2) / 7.22) + 1.85 * cos((y + 1) / 9.62);
}
void canopy(B &b) {
  for (int i = -24; i < 24; ++i) {
    double x = i * 3.;
    for (int j = -6; j < 10; j++) {
      double y = 3 * j;
      V a{x, y, wave(x, y)}, c{x + 3, y, wave(x + 3, y)};
      auto d = V{x, y + 3, wave(x, y + 3)};
      b.beam(steel, a, c, .123, .175);
      b.beam(inox, a, d, .081, .116);
      b.patch((j == 8 || j == -6 || i % 5 == 0) ? white : glass, 5, 5, Z,
              [&](double u, double v) {
                return V{x + 3 * u, y + 3 * v,
                         wave(x + 3 * u, y + 3 * v) + .076};
              });
    }
    for (int j = -3; j <= 5; j++) {
      double y = j * 6.;
      for (int k = 0; k < 3; k++) {
        double a = x + k, d = a + 1;
        V from{a, y, wave(a, y) - .437}, to{d, y, wave(d, y) - .437};
        b.beam(wood, from, to, .52, .88);
        b.beam(j == 5 ? white : inox, from + Z * .411, to + Z * .411, .611,
               .183);
        b.beam(lamp, from - .451 * Z, to - .451 * Z, .048, .028);
      }
    }
  }
  for (int i = -6; i <= 6; i++) {
    double x = i * 12.;
    for (double y : {-12., 12.}) {
      V p{x, y, 0};
      b.tube(inox, p, p + Z * 6.85, .398, 36);
      b.tube(edge, p, p + .621 * Z, .493, 32);
      b.tube(steel, p + 6.41 * Z, p + 6.879 * Z, .44, 32);
      for (double s : {-1., 1.}) {
        double dx = x + 4.8 * s;
        b.bend(white, p + 6.7 * Z, p + 8.299 * Z, V{dx, y, wave(dx, y) - .644},
               .241);
        b.beam(steel, p + 5.24 * Z, V{x, y + s * 6, wave(x, y + s * 6) - .642},
               .197, .267);
      }
    }
    for (double y : {-6., 6., 18.}) {
      V a{x, y, 7.69};
      b.tube(edge, a, {x, y, wave(x, y) - .227}, .047);
      b.box(lamp, a, {3.899, .214, .092});
    }
  }
}
void palm(B &b, V p, int seed) {
  b.box(floorTile, p + Z * .325, {3.826, 2.37, .69}, .065);
  b.box({{.16, .293, .033}}, p + Z * .69, {3.637, 2.21, .146}, .069);
  double h = 5.53 + 2.48 * geology::fraction(151 + seed);
  b.patch(wood, 20, 13, X, [&](double u, double t) {
    double radius = .129 + .137 * (1. - t) * (1. - t);
    return p + V{.72 * t * t + radius * cos(2 * pi * u),
                 radius * sin(2 * pi * u), .643 + h * t};
  });
  for (int i = 0; i < 26; i++) {
    double a = i * 2.399, theta = .37 + .51 * sin(i + 2.);
    V dir{cos(a), sin(a), 0}, side = cross(Z, dir),
                              top = p + V(.72, 0, h + .643);
    Finish leaf{
        {.055f + .068f * float(i % 3), .264f + .043f * float(i % 4), .049f}};
    for (int k = 0; k < 18; k++) {
      double u = k / 18.;
      auto q = [&](double t) {
        return top + dir * (2.46 * t) + Z * (theta * 3.48 * t - 2.22 * t * t);
      };
      b.beam(leaf, q(u), q(u + 1. / 18), .029, .034);
      for (double sign : {-1., 1.}) {
        double r = (1 - u * .64) * .4;
        quad(b, leaf, q(u), q(u + .053),
             q(u + .125) + r * sign * side - .36 * Z,
             q(u + .11) + r * sign * side - .31 * Z, Z);
      }
    }
  }
}
void plaza(B &b) {
  for (double s : {-1., 1.}) {
    double y = s > 0 ? 1.913 : -7.114;
    b.box(floorTile, {0, y + s * 9.562, -.639}, {160, 19.124, 1.278});
    b.box(edge, {0, y, -.624}, {160, .145, 1.186});
    for (int k = 0; k < 7; k++)
      b.box(gold, {0, y + s * (.724 + .057 * k), .013}, {159.93, .031, .02});
    for (int i = 0; i < 4; i++)
      palm(b, {s * (17.1 + i * 15.), 20.1, 0}, 2 * i + int(s));
  }
  b.box(floorTile, {0, 31.351, -.38}, {490., 20.899, .757});
  // Fine asphalt aggregate with a rotated, longer wearing-course tile.
  b.box(pavement, {180., 56., -.201}, {413., 29., .393});
  for (auto &v : b.layers.at(Surface::Asphalt).vertices) {
    auto p = v.position;
    v.uv = {.336f * p.x + .178f * p.y, -.178f * p.x + .336f * p.y};
  }
  for (int j = -3; j < 48; j++) {
    b.box(ivory, {8.2 * j, 56., .004}, {3.97, .124, .014});
    for (int y : {43, 69})
      b.box(gold, {8.2 * j, double(y), .001}, {8.178, .105, .015});
  }
  for (int i = 0; i < 7; i++)
    b.box(ivory, {-5., 43.69 + .917 * i, .013}, {2.667, .455, .013});
  for (int i = -5; i <= 5; i++)
    if (std::abs(i) > 1)
      palm(b, {11. * i, 32.05, 0}, i + 31);
  for (int i = -24; i < 24; i++) {
    double x = i * 3.;
    double z = wave(x, 23) - .667;
    b.tube(inox, {x, 23, 0}, {x, 23, z}, .078);
    for (int k = 0; k < 4; k++) {
      double h = 4.864 + (z - 4.864) * k / 4.;
      b.beam(steel, {x, 23, h},
             {x + 3, 23, 4.864 + (wave(x + 3, 23) - 5.531) * k / 4.}, .111,
             .132);
    }
    auto base = std::abs(x + 1.5) < 4.6 ? 4.72 : 0.;
    b.patch(glass, 4, 1, Y, [&](double u, double v) {
      return V{x + 3 * u, 23., std::lerp(base, wave(x + 3 * u, 23) - .617, v)};
    });
    if (base == 0) {
      b.box(steel, {x + 1.5, 23, .234}, {2.99, .203, .468});
      b.box(white, {x + 1.5, 23, 3.61}, {2.99, .189, .624});
    }
  }
  b.box(navy, {0, 23.3, 7.961}, {21.74, .417, 2.08}, .067);
  b.box(edge, {0, 24.53, 4.798}, {22.3, 3.68, .328}, .081);
  b.box(lamp, {0, 26.316, 4.711}, {21.93, .198, .061});
  for (double side : {-1., 1.})
    for (double h : {.171, 1.037})
      b.beam(inox, {side * 4.7, 22.64, h}, {side * 10.71, 22.64, h}, .088,
             .071);
  for (double x : {-8., 8.})
    b.tube(edge, {x, 23.37, 4.784}, {x, 23.37, 7.11}, .088);
  // Broad, rain-protected pedestrian forecourt and a raised curb.
  for (int j = -8; j <= 8; j++) {
    double x = 6.6 * j;
    b.box(white, {x, 41.88, .037}, {6.563, .337, .097}, .032);
    if (std::abs(j) <= 2)
      continue;
    V p{x, 38.6, 0};
    b.box(floorTile, p + .26 * Z, {5.3, 2.41, .552}, .092);
    for (int k = 0; k < 3; k++)
      b.box({{.047, .181, .057}}, p + 1.58 * (k - 1) * X + .592 * Z,
            {1.827, 2.125, .266}, .108);
  }
  for (double s : {-1., 1.}) {
    for (int i = 0; i < 5; i++) {
      auto p = V{s * (5.8 + i * 1.29), 28.55, 0};
      b.tube(inox, p, p + .846 * Z, .113, 16);
      b.tube(lamp, p + .77 * Z, p + .839 * Z, .117, 16);
    }
  }
  // Covered local bus bay.
  for (double x : {7., 10., 13.}) {
    b.tube(inox, {x, 38, 0}, {x, 38, 3.22}, .102, 22);
    b.beam(edge, {x, 37.2, 3.22}, {x, 41.32, 3.044}, .132, .174);
    b.beam(inox, {x, 38., 2.54}, {x, 40.62, 3.052}, .071, .062);
  }
  b.panel(glass, {10., 39.27, 3.154}, 7.962 * X, 4.123 * Y - .17 * Z);
  b.box(teal, {10., 41.332, 3.04}, {7.942, .118, .373}, .042);
  b.box(inox, {10., 38.6, .459}, {5.89, .517, .109}, .049);
  for (double x : {7.5, 9., 11., 12.5})
    b.tube(inox, {x, 38.58, 0}, {x, 38.58, .449}, .057);
  b.panel(glass, {10, 38, 1.52}, 5.98 * X, 2.634 * Z);
  for (double x : {6.131, 13.869}) {
    b.beam(inox, {x, 37.2, 3.22}, {x, 41.32, 3.044}, .139, .111);
    b.tube(inox, {x, 38., .02}, {x, 38., 3.208}, .058, 16);
    b.panel(glass, {x, 39.49, 1.56}, 2.951 * Y, 2.758 * Z);
    b.box(steel, {x, 39.49, .172}, {.061, 3.04, .104});
  }
  b.box(edge, {13.48, 38.07, 1.691}, {1.183, .187, 2.341}, .042);
  b.panel(sheet(Surface::HarborMap), {13.48, 38.19, 1.691}, -1.08 * X,
          2.226 * Z);
}
void coast(B &b) {
  b.box({{.032, .265, .366}, Surface::Pool}, {240, 0, -2.638},
        {5900, 6000, .476});
  for (auto [a, z] :
       {std::pair{-1536., -43.}, {-37., -32.}, {-28., -7.1}, {1.92, 1536.}})
    b.box({{.297, .329, .314}, Surface::Tile}, {-768., (a + z) / 2., -.423},
          {3072., z - a, .604});
  for (int i = -16; i <= 15; i++) {
    double y = 96. * i;
    if (std::abs(y) > 100)
      b.box(pavement, {-768, y, -.177}, {3072, 18., .291});
    for (double x : {-2304., 768.})
      b.box(steel, {x, y + 48, .24}, {.478, 95.97, .841});
  }
  for (int i = -24; i < 8; i++)
    for (double side : {-1., 1.})
      b.box(pavement, {96. * i, side * 808., -.174}, {17.87, 1456., .292});
}
void tower(B &b) {
  // Elliptic curtain wall with a stepped mechanical crown.
  for (int j = 0; j < 22; j++) {
    double h = 4.72 * j;
    b.patch(j % 3 ? seaGlass : Finish{{.091, .254, .306}, Surface::Tint}, 28, 1,
            -X, [&](double a, double t) {
              return V{24 * cos(a * 2 * pi), 24 * sin(a * 2 * pi),
                       h + 4.72 * t};
            });
    b.patch(white, 28, 1, -X, [&](double a, double t) {
      return V{24.32 * cos(a * 2 * pi), 24.32 * sin(a * 2 * pi), h + .327 * t};
    });
  }
  for (int i = 0; i < 28; i++) {
    V p{24.07 * cos(i * 2 * pi / 28), 24.07 * sin(i * 2 * pi / 28), 0};
    b.box(inox, p + 51.92 * Z, {.339, .334, 103.87});
  }
  b.tube(white, {0, 0, 103.83}, {0, 0, 105.}, 24.34, 32);
  b.tube(edge, {0, 0, 104.982}, {0, 0, 109.65}, 18., 32);
}
} // namespace
void RailModels::harborStation() {
  B b;
  // A shallow contact lobe under the floor pan and each pneumatic tyre.
  auto shadow = [&](V center, double x, double y) {
    b.patch(glass, 1, 1, Z, [&](double u, double v) {
      return center + (u - .5) * x * X + (v - .5) * y * Y;
    });
  };
  shadow({0, 0, .018}, 9.86, 3.39);
  for (double axle : transport::axles)
    for (double s : {-1., 1.})
      shadow({axle, s * 1.035, .021}, 1.77, 1.103);
  for (auto &v : b.layers.at(Surface::Glass).vertices)
    v.metalRough.x = -29;
  contact = b.finish();
  b.box(pavement, {10, 805, -.029}, {32, 1460, .056});
  b.box(navy, {5., 92., 2.78}, {.225, 8., .777});
  for (double y : {89., 95.})
    b.tube(inox, {5., y, 0}, {5., y, 2.44}, .079);
  canopy(b);
  plaza(b);
  harbor = b.finish();
  harbor.push_back(
      placard(U"A1  AIRPORT EXPRESS", {5.133, 92., 2.78}, 7.96 * Y, .731));
  harbor.push_back(
      placard(U"HBR HARBOR CITY", {0, 23.526, 7.941}, -20.79 * X, 1.841));
  harbor.push_back(
      placard(U"H6  WATERFRONT", {10., 41.403, 3.04}, -6.6 * X, .336));
  for (double x : {-42., -18., 18., 42.}) {
    b.box(navy, {x, 6.77, 4.748}, {.281, 7.114, 1.163}, .059);
    for (double y : {4., 9.})
      b.tube(steel, {x, y, 5.277}, {x, y, wave(x, y) - .43}, .044);
    for (double s : {-1., 1.})
      harbor.push_back(placard(U"G101 HARBOR CITY", {x + s * .147, 6.77, 4.75},
                               s * 6.773 * Y, 1.015));
  }
  auto boards = b.finish();
  harbor.insert(harbor.end(), boards.begin(), boards.end());
  coast(b);
  terminal = b.finish();
  tower(b);
  office = b.finish();
  // Gate housings hinge independently from the passenger detector.
  for (double s : {-1., 1.}) {
    b.box(inox, {s * .843, 0, .511}, {.342, 1.627, 1.026}, .103);
    b.box(black, {s * .843, 0, 1.031}, {.319, 1.562, .148}, .061);
    b.box(signalGreen, {s * .843, .713, 1.084}, {.168, .121, .041});
    b.box(edge, {s * 2.65, 0, .163}, {3.25, .123, .326});
    b.panel(glass, {s * 2.65, 0, .716}, 3.254 * X, 1.093 * Z);
    b.box(steel, {s * 2.65, 0, 1.237}, {3.234, .067, .067});
  }
  gate = b.finish();
  b.panel(glass, {.329, 0, .606}, .654 * X, .674 * Z);
  b.box(teal, {.331, 0, .95}, {.659, .039, .027});
  glassLeaf = b.finish();
  for (double side : {-1., 1.}) {
    b.box(floorTile, {0, -30 + side * 5.519, -.62}, {139., 6.784, 1.24});
    for (int k = 0; k < 6; k++)
      b.box(gold, {0, -30 + side * (2.809 + .061 * k), .013},
            {139., .039, .021});
    for (int j = -5; j <= 5; j++) {
      V a{12. * j, -30 + side * 7.62, 0};
      b.tube(inox, a, a + 5.8 * Z, .16, 16);
      for (double d : {-4., 1.})
        b.beam(steel, a + 4.222 * Z, a + 5.94 * Z + d * side * Y, .142, .148);
    }
    b.box(white, {0, -30 + side * 6.063, 6.043}, {139., 7.331, .211});
    b.box(lamp, {0, -30 + side * 4.042, 5.913}, {138., .14, .066});
  }
  constexpr double quay = -45.1;
  b.box(ceramic, {20., quay, .719}, {8., 3.43, 1.442});
  b.beam(ceramic, {24., quay, 1.393}, {33., quay, -.051}, 3.43, .096);
  for (double y : {quay - 1.635, quay + 1.635}) {
    b.beam(gold, {16., y, 2.419}, {24., y, 2.419}, .068, .061);
    b.beam(gold, {24., y, 2.419}, {33., y, .979}, .068, .061);
    for (int i = 0; i < 18; ++i) {
      double z = i < 9 ? 1.44 : 1.44 - .16 * (i - 8);
      b.tube(steel, {16. + i, y, z - .058}, {16. + i, y, z + .983}, .034, 10);
    }
  }
  b.box(floorTile, {0, -51.5, -.47}, {198., 17., .925});
  for (int i = -5; i <= 5; i++) {
    V p{double(i) * 13., -57.1, 1.35};
    b.box({i % 3 ? Color(.052, .144, .199) : Color(.518, .119, .053),
           Surface::Rib},
          p, {12.1, 2.49, 2.69});
    for (double s : {-1., 1.})
      b.box(edge, p + s * 5.941 * X, {.171, 2.562, 2.704});
  }
  for (double x : {-43., -8., 52.}) {
    for (double y : {-54., -35.95}) {
      b.box(safety, {x, y, 5.39}, {.773, .76, 10.78});
      for (double d : {-1., 1.})
        b.beam(edge, {x, y, 4.356}, {x + 3.5 * d, y, 10.67}, .221, .284);
      b.box(iron, {x, y, .38}, {1.21, 1.22, .764});
    }
    b.box(safety, {x, -44.92, 10.997}, {1.58, 23., 1.199}, .101);
    b.box(navy, {x, -40, 9.964}, {1.825, 2.275, .947}, .064);
    for (double side : {-1., 1.}) {
      for (double y : {-40.6, -39.4}) {
        auto point = V{x + .691 * side, y, 9.5};
        b.tube(iron, point, point - 2.886 * Z, .037, 12);
      }
      b.box(iron, {x + side * .861, -40., 6.438}, {.298, 2.519, .472}, .051);
      b.box(safety, {x + side * 2.671, -40, 6.523}, {3.632, .523, .444}, .042);
      for (double y : {-41.1, -38.9})
        b.box(black, {x + side * 4.44, y, 6.018}, {.238, .323, .498}, .044);
      b.box(gold, {x + side * 4.44, -40., 6.352}, {.359, 2.656, .373}, .061);
      for (int k = 0; k < 15; k++)
        b.beam(inox, {x + side * .846, -55.6 + 1.419 * k, 11.591},
               {x + side * .846, -54.181 + 1.419 * k, 10.494}, .082, .079);
      b.box(edge, {x + side * .846, -44.92, 11.61}, {.129, 22., .123});
    }
    b.box(safety, {x, -40., 6.533}, {2.096, .591, .598});
    b.box(white, {x + 1.3, -45, 9.862}, {1.44, 2.377, 1.92}, .092);
    b.box(tint, {x + 1.334, -45, 10.12}, {1.479, 2.389, 1.058}, .048);
  }
  b.box(navy, {0, -33.67, 5.438}, {10.4, .181, 1.04}, .042);
  conventional = b.finish();
  for (double s : {-1., 1.})
    conventional.push_back(placard(U"K2  K201 INTERCITY",
                                   {0, -33.67 + .105 * s, 5.438},
                                   -s * 10.25 * X, .922));
  for (int i = 0; i < 5; i++)
    for (int k = -3; k <= 3; k++)
      b.tube(i == 4 ? inox : steel, {-5.68, k * .281, 1.637 + .276 * i},
             {5.68, k * .281, 1.637 + .276 * i}, .138, 16);
  for (double x : {-4.627, -1.642, 1.642, 4.627})
    b.box(rust, {x, 0, 2.211}, {.108, 2.107, 1.47});
  flatSteel = b.finish();
  for (int i = 0; i < 3; i++) {
    b.tube(inox, {0, 0, -1.45}, {0, 0, 2.586}, .077, 12);
    b.box(black, {0, 0, 2.681}, {.309, .435, 1.175}, .131);
    for (int j = 0; j < 3; j++)
      b.tube(i == j ? (j == 0   ? signalGreen
                       : j == 1 ? amber
                                : red)
                    : edge,
             {.128, 0, 2.33 + .341 * j}, {.193, 0, 2.33 + .341 * j}, .134, 24);
    signals[i] = b.finish();
  }
}
} // namespace omg::industrial
