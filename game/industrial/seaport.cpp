#include "game/industrial/fabrication.hpp"
#include "game/industrial/global_models.hpp"
namespace omg::industrial {
namespace {
using namespace shop;
constexpr Finish oxideRed{{.38, .061, .031}, Surface::Patina},
    oceanBlue{{.012, .055, .124}, Surface::Enamel},
    ochre{{.731, .117, .012}, Surface::Enamel},
    gelcoat{{.843, .837, .791}, Surface::Coat},
    glassBlue{{.007, .058, .071}, Surface::Tint},
    rubberFender{{.026, .026, .032}, Surface::Tyre},
    quayStone{{.412, .39, .356}, Surface::Concrete};
void hull(Tooling &b, bool passenger) {
  double bow = passenger ? 18.1 : 84., beam = passenger ? 5.11 : 14.41,
         deck = passenger ? 2.4 : 12.2;
  auto surface = [&](double x, double t, double s) {
    double v = (2 * x - 1);
    double end = pow(std::abs(v), passenger ? 4. : 6.);
    double width =
        beam * (1. - end * (v > 0 ? .988 : .517)) * (1. - .4 * pow(1 - t, 4));
    return V{v * bow * (1. - end * (1 - t) * .084), s * width,
             deck * (-.255 + 1.255 * t + .098 * t * end)};
  };
  for (double side : {-1., 1.}) {
    for (int j = 0; j < 3; j++) {
      auto levels = std::array{0., .287, .923, 1.};
      b.patch(j == 0      ? oxideRed
              : j == 2    ? edge
              : passenger ? teal
                          : oceanBlue,
              112, 9, Y * side,
              [&](double u, double v) {
                return surface(u, std::lerp(levels[j], levels[j + 1], v), side);
              },
              {float(bow / 4), 3});
    }
    for (int i = 0; i < 72; i++) {
      V a = surface(i / 72., 1, side), d = surface((i + 1) / 72., 1, side);
      b.beam(edge, a, d, .157, .146);
      b.tube(gelcoat, a, a + Z * 1.061, .034, 8);
      for (double z : {.396, .729, 1.061})
        b.beam(gelcoat, a + z * Z, d + z * Z, .043, .049);
    }
    if (!passenger) {
      for (int j = 0; j < 5; j++) {
        auto p = surface(.898 + .018 * j, .455 + .041 * j, side);
        b.tube(gelcoat, p - .071 * X, p + X * .527, .046, 8);
      }
      auto p = surface(.923, .819, side);
      b.tube(iron, p, p + side * .21 * Y, .925, 24);
      rim(b, inox, p + .217 * side * Y, Y, .876, .108);
      b.tube(black, p + .236 * side * Y, p + .292 * side * Y, .601, 24);
    }
  }
  for (double u : {0., 1.})
    b.patch(passenger ? teal : oceanBlue, 6, 16, u == 1. ? X : -X,
            [&](double a, double v) { return surface(u, v, 2 * a - 1); });
  b.patch(passenger ? gelcoat : edge, 112, 4, Z,
          [&](double u, double v) { return surface(u, 1, 2 * v - 1); });
}
void stack(Tooling &b, V p) {
  for (int j = 0; j < 4; j++) {
    double z = 1.78 * j;
    b.box(gelcoat, p + Z * (z + .884), {6.48, 8.18, 1.776}, .092);
    b.box(edge, p + Z * (z + 1.774), {7.26, 9.12, .154}, .064);
    for (int i = 0; i < 5; i++)
      for (double s : {-1., 1.})
        b.box(glassBlue, p + V(3.264 * s, (i - 2) * 1.46, z + 1.127),
              {.142, 1.161, .776}, .054);
  }
  b.box(gelcoat, p + 7.753 * Z, {5.521, 13.827, 1.526}, .166);
  for (int i = -6; i <= 6; ++i)
    b.box(glassBlue, p + V(2.753, .986 * i, 7.85), {.29, .883, .969}, .12);
  b.tube(steel, p + 8.46 * Z, p + 15. * Z, .109, 16);
  for (int k = 0; k < 4; ++k)
    b.tube(gelcoat, p + V(0, -1.6, 10. + k), p + V(0, 1.6, 10. + k), .061, 10);
}
void roPax(Tooling &b) {
  hull(b, true);
  for (double z : {2.42, 5.48}) {
    b.box(gelcoat, {0, 0, z + 2.919}, {26.227, 8.443, .284}, .128);
    for (double s : {-1., 1.}) {
      V v{0, 3.671 * s, z};
      b.box(gelcoat, v + .542 * Z, {24.762, .197, 1.082}, .082);
      b.patch({{.004, .234, .315}, Surface::Coat}, 52, 7, s * Y,
              [&](double u, double t) {
                return v + V(24.69 * (u - .5), .109 * s,
                             .101 + .256 * (1. - cos(u * 2 * pi)) + .455 * t);
              });
      if (z < 3) {
        b.tube(rubber, {-11.97, 4.89 * s, 2.096}, {11.97, 4.89 * s, 2.096},
               .152, 16);
        for (int j = -3; j <= 3; j++)
          b.tube(inox, {3.92 * j, 4.79 * s, 2.086}, {3.92 * j, 4.99 * s, 2.124},
                 .173, 12);
      }
      b.box(gelcoat, v + 2.51 * Z, {24.76, .232, .539}, .094);
      for (int k = -9; k <= 9; k++) {
        V p = v + V(k * 1.297, 0, 1.667);
        b.box(black, p, {1.298, .205, 1.311}, .059);
        b.box(gelcoat, p + .12 * s * Y + .627 * Z, {1.29, .089, .071}, .022);
        b.box({{.011, .086, .119}, Surface::RailGlass}, p + .095 * s * Y,
              {1.166, .085, 1.122}, .042);
        b.box(gelcoat, p + .65 * X, {.065, .321, 1.297});
        b.box(edge, p + .141 * s * Y + .36 * Z, {1.15, .047, .046}, .018);
        b.box(steel, p + .147 * s * Y - .593 * Z, {1.221, .109, .051}, .023);
      }
      for (double x : {-13.94, 13.94}) {
        V p{x, s * 3.871, z + 1.317};
        b.tube(inox, p - 1.306 * Z, p + 1.46 * Z, .079, 12);
        rim(b, ochre, p, Y, .342, .097, 34);
        for (double a : {-.25, .25})
          b.box(gelcoat, p + Z * a, {.093, .215, .083});
      }
      for (int j = 0; j < 12; j++) {
        b.box(teal, {(j - 5.5) * 1.926, 2.081 * s, z + .483},
              {.52, 1.446, .268}, .086);
        b.box(navy, {(j - 5.5) * 1.926 - .26, 2.081 * s, z + .793},
              {.159, 1.431, .746}, .065);
      }
      for (double x : {-12.4, 12.4})
        b.box(steel, {x, s * 2.119, z + 1.341}, {.138, 2.773, 2.627}, .056);
    }
  }
  for (double s : {-1., 1.}) {
    // Inboard stair stringers follow the narrowing foredeck.
    auto a = V(12.94, 1.87 * s, 5.47), end = V(15.433, 1.87 * s, 2.58);
    for (int i = 0; i < 16; i++) {
      auto t = glm::mix(a, end, i / 15.);
      b.box(edge, t, {.201, .994, .108}, .017);
      b.box(ivory, t + .053 * Z + .08 * X, {.043, .966, .021});
    }
    for (double d : {-.51, .51}) {
      auto u = a + d * Y, w = end + d * Y;
      b.beam(gelcoat, u, w, .11, .269);
      rail(b, u, w, 1.014, inox);
    }
    for (double level : {5.51, 8.56})
      rail(b, {-12.94, s * 4.041, level}, {12.94, s * 4.041, level}, .964,
           gelcoat);
    b.tube(steel, {-11.71, 3.113 * s, 8.673}, {-5.5, 3.113 * s, 8.673}, .247,
           16);
    for (int i = 0; i < 4; i++) {
      auto c = V(-10.92 + 1.479 * i, 3.161 * s, 9.074);
      b.tube(gelcoat, c - .674 * X, c + .674 * X, .4, 24);
      for (double d : {-.44, .44})
        rim(b, edge, c + d * X, X, .402, .039);
    }
    for (int j = 0; j < 8; ++j) {
      V c{4.992 + .87 * j, 3.628 * s, 9.842};
      b.beam(gelcoat, c - .557 * Z, c + .594 * Z + .131 * s * Y, .086, .139);
    }
    b.tube(inox, {5.96, s * 3.077, 10.66}, {6.47, 0, 14.1}, .029, 8);
    b.tube(gelcoat, {8.229, s * 2.24, 10.663}, {8.229, s * 2.24, 11.246}, .196);
    dome(b, gelcoat, {8.229, s * 2.24, 11.245}, .52, .627);
    b.box(black, {8.229, s * 2.24, 11.225}, {1.17, 1.12, .091}, .044);
    b.box(teal, {1.56, s * 1.317, 9.19}, {2.834, 1.145, 2.09}, .348);
    b.tube(steel, {1.19, s * 1.337, 10.1}, {1.19, s * 1.337, 10.693}, .387, 22);
  }
  b.box(gelcoat, {8.12, 0, 8.775}, {7.232, 7.327, 1.216}, .332);
  b.box(glassBlue, {8.12, 0, 9.837}, {7.38, 7.248, 1.274}, .202);
  b.box(gelcoat, {8.12, 0, 10.524}, {8.053, 7.839, .281}, .131);
  for (int i = -3; i <= 3; i++)
    b.beam(gelcoat, {11.752, i * 1.054, 9.193}, {12.061, i * 1.054, 10.49},
           .084, .09);
  b.tube(steel, {6.47, 0, 10.41}, {6.47, 0, 15.43}, .103, 16);
  for (int j = 0; j < 3; j++) {
    b.tube(gelcoat, {6.47, -1.5, 11.71 + j}, {6.47, 1.5, 11.71 + j}, .069);
    b.tube(red, {6.47, 1.5, 11.71 + j}, {6.47, 1.5, 11.86 + j}, .083);
  }
  b.tube(gelcoat, {6.47, 0, 12.65}, {6.47, 0, 13.19}, .429, 28);
}
void container(Tooling &b) {
  b.box({{1., 1., 1.}, Surface::Rib}, {0, 0, 1.273}, {12.16, 2.44, 2.546});
  for (double s : {-1., 1.}) {
    b.box(edge, {s * 6.078, 0, 1.27}, {.093, 2.487, 2.597});
    for (double y : {-.79, -.342, .342, .79})
      b.tube(inox, {s * 6.171, y, .16}, {s * 6.171, y, 2.395}, .034, 8);
    for (double z : {.07, 2.48})
      b.box(steel, {0, s * 1.216, z}, {12.145, .068, .127});
  }
}
void gantry(Tooling &b) {
  for (double s : {-1., 1.}) {
    for (double d : {-1., 1.}) {
      V foot{-22. + d * 15., s * 11., .41};
      auto roof = V(-22. + d * 8., s * 9., 33.);
      b.box(ochre, foot + 1.379 * Z, {3.691, 7.177, 2.426}, .154);
      for (int k = -2; k <= 2; k++)
        b.tube(black, foot + V(-1.47, k * 1.297, 0),
               foot + V(1.47, k * 1.297, 0), .63, 14);
      b.beam(ochre, foot + 1.274 * Z, roof, 2.338, 2.511);
      b.beam(ochre, foot + 4.876 * Z, {-22. + d * 8, s * -9., 32.}, .912, .837);
      b.box(ochre, {-22. + d * 10, 0, 22.717}, {1.844, 23., 1.716});
    }
    b.beam(ochre, {-58, s * 9., 33.8}, {55, s * 9., 33.8}, 1.48, 2.849);
    b.beam(ochre, {-14, s * 9., 33.}, {-15, s * 6., 64.7}, 2.284, 2.092);
    b.beam(ochre, {-35, s * 9., 33.}, {-15, s * 6., 64.7}, 1.114, 1.167);
    for (double x : {-54., 22., 51.})
      for (double z : {0., .493})
        b.tube(edge, {-15, s * 6., 64. - z}, {x, s * 9., 34.94 - z}, .093, 12);
    rail(b, {-58., s * 10., 35.311}, {55., s * 10., 35.311}, 1.15, ochre);
    for (int i = 0; i < 22; i++)
      b.beam(ochre, {-57. + 5 * i, s * 9., 32.56},
             {-52. + 5 * i, s * 9., 34.89}, .307, .346);
  }
  for (double y : {-9., 9.}) {
    for (int i = 0; i < 15; ++i) {
      double x = -57 + 7.3 * i;
      b.beam(safety, {x, y, 32.11}, {x, y, 35.27}, .121, 1.73);
      for (int j = 0; j < 8; ++j) {
        auto p = [&](int k) {
          return V{x + 7.3 * k / 8., y, 32.34 - 2.41 * sin(k * pi / 8)};
        };
        b.tube(black, p(j), p(j + 1), .076, 8);
      }
    }
    for (int i = 0; i < 4; i++) {
      V p{-15., y, 8. + i * 6.};
      b.box(ochre, p, {6.12, 4.113, .281});
      rail(b, p + V(-3., 2., .14), p + V(3., 2., .14), 1.2, ochre);
      ladder(b, p + V(-1., 1.127, .1), .887, 5.98);
    }
  }
  b.box(ochre, {-15, 0, 64.43}, {2.451, 14., 2.07});
  b.box(gelcoat, {-39, 0, 38.824}, {11., 14., 6.449}, .287);
  for (int k = -4; k <= 4; k++)
    b.box(glassBlue, {-38.9 + k * 1.048, -7.026, 39.9}, {.782, .152, 1.511});
}
void spreader(Tooling &b) {
  b.box(safety, {0, 0, .26}, {2.121, 12.728, .514});
  for (double side : {-1., 1.}) {
    b.box(ochre, {0, side * 5.78, .55}, {2.843, 1.15, .83});
    for (double x : {-.96, .96})
      b.box(black, {x, side * 5.996, .17}, {.154, .218, .357});
  }
}
void dock(Tooling &b) {
  b.box(quayStone, {-89., -160., -3.63}, {178., 422., 7.245});
  for (double x : {-37., -7.})
    b.box(edge, {x, -156., .067}, {.163, 348., .153});
  for (int k = 0; k < 46; k++) {
    V p{-.542, 35. - 8.81 * k, 0};
    b.box(k % 2 ? charcoal : safety, p - .166 * Z, {1.14, 8.771, .379});
    b.box(rubberFender, p + V(.8, 0, -1.737), {.727, 1.221, 2.786}, .087);
    rim(b, black, p + V(1.211, 0, -1.575), X, .521, .201);
    auto base = p - .537 * X;
    b.box(iron, base + .068 * Z, {1.076, 1.155, .143}, .056);
    for (double x : {-.428, .428})
      for (double y : {-.446, .446})
        b.tube(inox, base + V(x, y, .13), base + V(x, y, .209), .073, 6);
    b.tube(edge, p - .537 * X, p - .537 * X + .58 * Z, .269, 24);
    b.tube(iron, p - .537 * X + .524 * Z, p - .537 * X + .72 * Z, .424, 24);
  }
  for (int k = 0; k < 3; k++) {
    V p{-121., k ? -62. - k * 106. : 10., 6.14};
    b.box({{.621, .609, .551}, Surface::Rib}, p, {51., 82., 12.18});
    for (int i = 0; i < 9; i++)
      b.box(glassBlue, p + V(25.63, 8. * (i - 4), 3.48), {.217, 7.59, 2.911});
  }
  b.box(gelcoat, {-38., 23., 4.582}, {21., 14., 9.161}, .26);
  for (int i = -4; i < 5; i++)
    for (int j = 0; j < 2; j++)
      b.box(glassBlue, {-27.413, 23. + i * 1.454, 2.46 + j * 4.383},
            {.196, 1.281, 2.285});
}
void landing(Tooling &b) {
  b.box(quayStone, {6., 0, -1.846}, {30, 8., 3.688});
  b.box(glassBlue, {-12., -13., 2.514}, {12., 20., 5.11}, .184);
  b.box(gelcoat, {-11.1, -13., 5.146}, {17.56, 22., .298}, .094);
  for (double s : {-1., 1.}) {
    for (int k = 0; k < 6; k++) {
      V p{-2.6 + k * 4.513, s * 2.4, 0};
      b.tube(iron, p - 3.821 * Z, p + 1.152 * Z, .211, 16);
      b.tube(ivory, p + 1.144 * Z, p + 1.242 * Z, .227, 14);
    }
    rail(b, {0, s * 1.549, 0}, {20.7, s * 1.549, 0}, 1.13, inox);
  }
}
} // namespace
void GlobalModels::port() {
  Tooling b;
  dock(b);
  metreChart(b, Surface::Concrete, FieldFinish::Apron);
  quay = b.finish();
  for (int k : {6, 8, 23, 25}) {
    V start{-1.079, 35. - 8.81 * k, .458};
    V end{k < 10 ? 18.8 : 14., k < 10 ? -59. : -183., 10.29};
    auto along = normalize(end - start);
    auto u = normalize(cross(along, Z)), v = cross(along, u);
    for (int strand = 0; strand < 3; strand++) {
      auto finish = Finish{Color(.32 + .071 * strand, .211 + .038 * strand,
                                 .092 + .023 * strand),
                           Surface::Fabric};
      b.patch(finish, 492, 8, u,
              [&](double t, double w) {
                double a = 2. * pi * (49 * t + strand / 3.);
                auto axis = u * cos(a) + v * sin(a);
                return glm::mix(start, end, t) - Z * (2.44 * t * (1. - t)) +
                       axis * .038 +
                       .05 * (u * cos(2 * pi * w) + v * sin(2 * pi * w));
              },
              {228, 2});
    }
  }
  lines = b.finish();
  gantry(b);
  crane = b.finish();
  spreader(b);
  hoist = b.finish();
  b.box(navy, {0., 0, 32.06}, {7.35, 18., 2.109}, .128);
  b.box(ochre, {-1.81, 5., 30.18}, {2.828, 3.86, 2.09}, .091);
  b.box(glassBlue, {-1.81, 5., 30.03}, {2.97, 3.97, 1.139}, .091);
  trolley = b.finish();
  b.tube(black, {}, Z, .054, 10);
  rope = b.finish();
  container(b);
  box = b.finish();
  hull(b, false);
  metreChart(b, Surface::Enamel, FieldFinish::Hull);
  for (double s : {-1., 1.}) {
    V a{65.8, s * 10.26, 7.21};
    b.tube(iron, a - 1.63 * s * Y, a + .97 * s * Y, 1.065, 28);
    rim(b, rust, a + .994 * s * Y, Y, 1.084, .168, 32);
    b.beam(iron, a + 1.16 * s * Y, a + V(.82, s * 1.16, -2.576), .34, .37);
    for (double d : {-1., 1.})
      b.beam(iron, a + V(.82, s * 1.16, -2.576),
             a + V(.82 + d * 1.18, s * 1.16, -1.802), .37, .33);
    for (double z : {.2, 1.6, 3.6, 5.6, 7.6, 9.6})
      for (int j = 0; j < 7; j++) {
        double x = 14. * j - 49;
        b.beam(edge, {x, s * 14.416, z}, {x + 14., s * 14.416, z}, .033, .031);
      }
  }
  b.tube(gelcoat, {77., 0, 13.12}, {77., 0, 21.21}, .212, 16);
  for (double s : {-1., 1.}) {
    b.tube(gelcoat, {77., 0, 19.869}, {77., 2.147 * s, 19.869}, .098, 12);
    b.tube(iron, {77., 0, 20.513}, {65., 6.94 * s, 13.36}, .037, 8);
  }
  stack(b, {-47, 0, 12.36});
  b.box(oxideRed, {-56, 0, 18.324}, {5.938, 7.11, 12.225}, .269);
  for (int k = -1; k <= 1; k++)
    b.tube(iron, {-56.2, k * 1.827, 23.34}, {-56.2, k * 1.827, 26.39}, .774,
           28);
  ship = b.finish();
  roPax(b);
  ferry = b.finish();
  landing(b);
  pier = b.finish();
  pier.push_back(
      placard(U"W1  ISLAND PIER", {-5.88, -13., 4.02}, 10. * Y, 1.39));
}
} // namespace omg::industrial
