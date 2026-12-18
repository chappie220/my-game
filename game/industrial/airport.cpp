#include "game/industrial/fabrication.hpp"
#include "game/industrial/global_models.hpp"
namespace omg::industrial {
namespace {
using namespace shop;
constexpr Finish pearl{{.799, .828, .845}, Surface::Enamel},
    tar{{.112, .119, .124}, Surface::Asphalt},
    pad{{.565, .53, .51}, Surface::Concrete},
    grout{{.31, .294, .274}, Surface::Stone},
    glazing{{.061, .176, .201}, Surface::Tint};
void runway(Tooling &b, double length) {
  auto strip = [&](Finish f, V p, V q, double width) {
    b.beam(f, p, q, width, .014);
  };
  b.box(tar, {0, 340, -.132}, {length, 49., .264});
  for (double s : {-1., 1.}) {
    auto x = s * length / 2;
    strip(pearl, {-length / 2, 340 + 22. * s, .014},
          {length / 2, 340 + 22. * s, .014}, .374);
    for (int k = 0; k < 13; k++)
      if (k != 6)
        b.box(pearl, {x - 33 * s, 340 + (k - 6) * 3.32, .019},
              {38., 1.71, .016});
    for (int i = 0; i < 5; i++) {
      for (double d : {-1., 1.})
        b.box(pearl, {x - s * (184 + 124 * i), 340 + 11.34 * d, .014},
              {i == 1 ? 54. : 24., i == 1 ? 5.7 : 3.13, .024});
    }
    for (double i = 12; i < length * .5 - 60; i += 52)
      b.box(pearl, {s * i, 340., .022}, {22., .63, .018});
    for (double i = 0; i < length; i += 28) {
      V base{i - length / 2, 340 + 24 * s, 0};
      b.tube(edge, base, base + .337 * Z, .061, 8);
      b.tube(lamp, base + .337 * Z, base + .513 * Z, .093, 10);
    }
  }
  for (double side : {-1., 1.}) {
    b.box({{.197, .196, .162}, Surface::Asphalt},
          {0., 340 + side * 28.5, -.081}, {length, 8.21, .114});
    for (int j = 0; j < 7; j++) {
      auto mid = V{side * (length / 2 + 32 + j * 47.), 340., .45};
      for (int i = -3; i <= 3; i++) {
        b.box(iron, mid + V(0, 2. * i, 0), {.631, 1.374, .903});
        b.box(lamp, mid + V(0, 2. * i, .54), {.851, 1.551, .228});
      }
    }
  }
  for (int x = -370; x <= 370; x += 37)
    b.box(pearl, {double(x), 86., -.116}, {18., .35, .021});
}
void apronGeometry(Tooling &b) {
  // Container dollies and tow tractors parked outside the swept envelope.
  for (int group = 0; group < 4; ++group)
    for (int k = 0; k < 5; k++) {
      V p = group < 2 ? V((group ? 1. : -1.) * 34. + (k - 2) * 4.3, -22.42, 0)
            : group == 2 ? V(40.5 - k * 4.3, .417, 0)
                         : V(-38. + k * 4.3, 24.41, 0);
      for (double x : {-.963, .963})
        for (double s : {-1., 1.}) {
          auto wheel = p + V(x, s * .913, .344);
          b.tube(rubber, wheel - .138 * Y, wheel + .138 * Y, .345, 18);
          b.tube(steel, wheel - .151 * Y, wheel + .151 * Y, .164, 12);
        }
      b.box(iron, p + .68 * Z, {3.49, 1.983, .283}, .073);
      b.box(safety, p + .855 * Z, {3.56, 2.01, .097}, .034);
      b.tube(inox, p + V(1.56, 0, .64), p + V(2.52, 0, .647), .044);
      for (double s : {-1., 1.}) {
        b.box(edge, p + V(.122, 1.024 * s, .621), {1.261, .091, .242}, .042);
        b.box(red, p + V(-1.754, .71 * s, .68), {.067, .211, .144}, .019);
      }
      if (k == 4) {
        b.box(pearl, p + 1.114 * Z, {3.66, 1.98, .721}, .124);
        b.box(glazing, p + .633 * X + 1.966 * Z, {1.29, 1.916, 1.073}, .092);
        b.box(pearl, p + .633 * X + 2.531 * Z, {1.367, 2.03, .141}, .049);
        for (double sign : {-1., 1.}) {
          for (double x : {.06, 1.204})
            b.box(pearl, p + V(x, sign * .958, 1.96), {.138, .081, 1.156});
          b.box(lamp, p + V(-1.821, sign * .783, 1.147), {.062, .291, .136},
                .026);
          b.beam(black, p + V(.23, sign * .92, 2.119),
                 p + V(.23, sign * 1.302, 2.284), .037, .047);
          b.box(steel, p + V(.231, sign * 1.302, 2.248), {.051, .122, .184},
                .019);
          b.box(safety, p + V(.018, sign * .986, 1.039), {3.41, .029, .218});
        }
        for (int j = -6; j <= 6; j++)
          b.box(black, p + V(-1.84, j * .077, 1.151), {.038, .048, .31});
        b.tube(amber, p + 2.6 * Z + .609 * X, p + 2.82 * Z + .609 * X, .127);
      } else {
        b.box(pad, p + 1.804 * Z, {2.984, 1.819, 1.82}, .239);
        for (double x : {-1.16, 1.16})
          b.box(edge, p + V(x, 0, 1.802), {.072, 1.86, 1.851});
      }
    }
  for (int j = 0; j < 7; j++) {
    auto p = V(21., -8.1 + j * 2.52, 0);
    b.box(black, p + .042 * Z, {.66, .66, .089}, .037);
    b.patch({{.97, .144, .023}, Surface::Enamel}, 24, 4, Y,
            [&](double u, double v) {
              return p + (.084 + .721 * v) * Z +
                     radial(Z, 2 * pi * u) * (.266 - .211 * v);
            });
    b.tube(ivory, p + .431 * Z, p + .559 * Z, .169, 18);
  }
  b.box(tar, {-617, 140, -.189}, {1446, 39, .296});
  b.box(tar, {-1245, 224, -.207}, {284, 213, .288});
  b.box(tar, {-712, 170, -.231}, {363, 316, .297});
  b.box(tar, {-325, 2, -.213}, {703, 46, .306});
  b.box(tar, {-67, 59, -.178}, {176, 162, .282});
  for (int i = -10; i < 10; ++i)
    for (int j = -4; j < 8; ++j) {
      auto c =
          Color(.51f + .046f * float(geology::fraction((i + 10) * 31 + j + 4)));
      b.box({c, Surface::Concrete}, {10. * i + 5, 10. * j + 5, -.121},
            {10., 10., .231});
    }
  for (int i = -1; i <= 1; i++) {
    V o{double(i) * 56., 0, 0};
    b.box(safety, o - 10. * X + .014 * Z, {46., .194, .014});
    for (int j = 0; j < 3; j++)
      b.box(safety, o + V(12. + 1.56 * j, 0, .024), {.154, 4.82, .018});
    for (double sign : {-1., 1.}) {
      b.box(ivory, o + V(sign * 24, 0, .021), {.133, 53.11, .02});
      b.box({{.641, .056, .047}, Surface::Enamel}, o + V(sign * 24.33, 0, .022),
            {.137, 53.11, .024});
    }
  }
  for (int i = 0; i < 5; i++)
    b.box(safety, {-1349. + i * .34, 266, .036}, {.209, 33.87, .021});
  auto curve = [&](double x, double y, double r, double start) {
    for (int i = 0; i < 48; i++) {
      auto pt = [&](int k) {
        auto a = start + pi * k / 48.;
        return V(x + r * cos(a), y + r * sin(a), .044);
      };
      b.beam(safety, pt(i), pt(i + 1), .183, .023);
    }
  };
  curve(-60, 70, 70, -pi * .5);
  curve(-1260, 240, 100, pi / 2);
  b.box(safety, {-660, 140, .043}, {1200., .216, .024});
  for (double y : {-26., 25.5})
    for (int i = 0; i < 7; i++) {
      V p{-24. + 7 * i, y, 0};
      if (y < 0 && std::abs(p.x - 12) < 2)
        continue;
      b.box(rubber, p + .041 * Z, {.511, .51, .083}, .014);
      b.patch(safety, 20, 1, X, [&](double u, double v) {
        return p + .067 * Z + radial(Z, 2 * pi * u) * (.212 - .166 * v) +
               v * .69 * Z;
      });
      b.tube(ivory, p + .371 * Z, p + .505 * Z, .131, 16);
    }
}
void tower(Tooling &b, V p) {
  b.tube(pearl, p, p + 32. * Z, 4.21, 12);
  for (int i = 0; i < 14; i++) {
    auto a = 2 * pi * i / 14;
    auto d = radial(Z, a), e = radial(Z, a + 2 * pi / 14);
    b.beam(steel, p + d * 3.9, p + d * 4.183 + 32. * Z, .27, .21);
    auto f = p + d * 7. + 36. * Z, g = p + e * 7. + 36. * Z;
    quad(b, glazing, f, g, p + e * 8.85 + 41. * Z, p + d * 8.85 + 41. * Z, d);
    b.beam(inox, f, p + d * 8.85 + 41. * Z, .237, .237);
    b.beam(pearl, f, g, .42, .71);
  }
  for (double z : {32., 35.7, 41.4}) {
    b.tube(pearl, p + z * Z, p + (z + .73) * Z, z > 41 ? 9.6 : 8.44, 32);
    rim(b, inox, p + z * Z, Z, 8.594, .109, 32);
  }
  b.tube(steel, p + 42 * 1. * Z, p + 52. * Z, .221, 14);
  for (int k = 0; k < 5; k++) {
    auto q = p + radial(Z, k * 1.256) * 6.;
    b.tube(inox, q + 42. * Z, q + (44. + k) * Z, .097);
    b.tube(red, q + (44. + k) * Z, q + (44.38 + k) * Z, .157);
  }
}
void hall(Tooling &b, bool alpine) {
  auto roof = [&](double x, double y) {
    return V{x, y,
             14.6 + sin((x + 3) * .091) * (alpine ? 4. : 1.66) +
                 1.43 * cos(y * .097)};
  };
  auto trim = alpine ? wood : pearl;
  for (int i = -9; i <= 9; ++i) {
    double x = i * 5.;
    for (double y : {-79., -32.}) {
      auto p = V(x, y, 0);
      b.tube(inox, p, roof(x, y), .139, 16);
      for (double h : {3.36, 7.906, 10.374}) {
        if (i == 9)
          continue;
        b.box(steel, {x + 2.5, y, h}, {5., .162, .186});
      }
      if (i < 9) {
        bool entry = y < -50 ? (i == -1 || i == 0) : i == 2;
        auto top = roof(x, y).z - .56;
        b.box(glazing, {x + 2.5, y, 1.616}, {4.86, .093, 3.191});
        auto base = entry ? 7.7 : 3.58;
        if (entry)
          b.panel(glass, {x + 2.5, y, (base + top) * .5},
                  (y < -50 ? 5. : -5.) * X, (top - base) * Z);
        if (!entry) {
          b.box(glazing, {x + 2.5, y, (base + top) * .5},
                {4.81, .093, top - base});
          b.box(inox, {x + 2.5, y - .084, (base + top) * .5},
                {.11, .16, top - base});
        }
        if (!entry)
          b.box(trim, {x + 2.5, y, 4.148}, {4.82, .257, 1.062}, .037);
      }
    }
    for (int k = 0; k < 25; k++) {
      double y = -86. + 2.613 * k;
      auto a = roof(x, y), q = roof(x, y + 2.613);
      b.beam(trim, a, q, .262, .459);
      if (i < 9) {
        auto p = roof(x + 5, y), z = roof(x + 5, y + 2.613);
        quad(b, (k % 6 == 0 ? glass : pearl), a, q, z, p, Z);
        if (k % 6 != 0) {
          quad(b, wood, a - .12 * Z, q - .12 * Z, z - .12 * Z, p - .12 * Z, -Z);
          for (int rib = 1; rib < 8; rib++) {
            double t = rib / 8.;
            b.beam(wood, glm::mix(a, p, t) - .178 * Z,
                   glm::mix(q, z, t) - .178 * Z, .416, .16);
          }
        }
        if (!k)
          b.beam(pearl, a - .179 * Z, p - .179 * Z, .643, .841);
        b.beam(wood, a - .232 * Z, p - .232 * Z, .442, .189);
        if (k % 4 == 0)
          b.beam(lamp, a - .41 * Z, p - .41 * Z, .096, .092);
      }
    }
    if (i % 3 == 0) {
      for (double y : {-73., -39.}) {
        V p{x + 2.5, y, 3.58};
        if (std::abs(p.x) < 6 || std::abs(x - 10) < 4)
          continue;
        b.tube(pearl, p, p + 5.88 * Z, .287, 22);
        for (double s : {-1., 1.})
          b.beam(pearl, p + 4.234 * Z, roof(x + 2.5 + 4.41 * s, y), .41, .46);
      }
    }
  }
  b.box({{.664, .624, .581}, Surface::Tile}, {0, -55.5, 3.385},
        {92., 47., .39});
  b.beam(pad, {0, -103, -.152}, {0, -79, 3.428}, 9.55, .303);
  for (double s : {-1., 1.}) {
    b.beam(inox, {s * 4.57, -103, 1.04}, {s * 4.57, -79, 4.62}, .066, .079);
    b.box(glazing, {s * 46, -55.5, 6.026}, {.16, 47., 12.1});
    for (int j = 0; j < 11; j++) {
      V p{s * (2.52 + j * 2.46), -59.31, 4.061};
      b.box(trim, p, {2.229, 1.349, .962}, .056);
      b.box(navy, p + .519 * Z, {2.278, 1.412, .09}, .031);
      b.box(navy, p + V(0, -.245, .884), {.544, .158, .431}, .029);
      b.tube(inox, p + .517 * Z, p + .812 * Z, .056, 10);
    }
    for (int j = 0; j < 10; j++) {
      V p{s * (19.34 + j * 1.817), -53., 3.813};
      b.box(teal, p + .196 * Z, {1.754, .537, .147}, .069);
      b.box(navy, p + .51 * Z + .21 * Y, {1.761, .138, .61}, .063);
      b.tube(inox, p - .225 * Z, p + .154 * Z, .074);
    }
  }
  for (double x : {10.6, 13.4})
    b.box(edge, {x, -47, 4.188}, {.472, 1.496, 1.216}, .094);
  b.box(navy, {12, -47, 6.849}, {8.427, .168, 1.203}, .044);
  b.box(navy, {0, -59, 6.911}, {15.423, .29, 1.34}, .056);
  // The fascia sits in front of the canopy ties, clear of the sightline
  // from the shuttle lane. The side trestles carry it across the ramp.
  for (double side : {-1., 1.}) {
    V base{side * 14.96, -87., 0};
    b.tube(inox, base, base + 7.73 * Z, .228, 20);
    b.tube(edge, base, base + .72 * Z, .341, 20);
    b.beam(steel, base + 6.851 * Z, base + V(0, 7.84, 10.18), .191, .297);
    b.beam(steel, base + 6.673 * Z, base + V(-2.56 * side, 0, 7.231), .19,
           .224);
  }
  b.box(edge, {0, -87., 7.196}, {31.95, .553, .233}, .053);
  b.box(navy, {0, -87.12, 8.871}, {31.516, .441, 3.136}, .112);
  b.box(inox, {0, -87.122, 10.479}, {31.711, .616, .103}, .033);
  b.box(lamp, {0, -87.301, 7.297}, {31.09, .087, .059}, .018);
  // Covered drop-off, retaining wall fins and sheltered planting beds.
  for (int i = -17; i <= 17; i++) {
    if (std::abs(i) < 2)
      continue;
    b.box(steel, {2.53 * i, -79.176, 1.626}, {.181, .228, 3.23});
    for (int j = 0; j < 5; j++)
      b.box(wood, {2.53 * i, -79.18, .48 + j * .5}, {2.424, .172, .115});
  }
  for (double s : {-1., 1.}) {
    for (int k = 0; k < 5; k++) {
      V a{s * (9. + 7 * k), -96, 0};
      b.box(pad, a + .423 * Z, {6.717, 2.819, .849}, .139);
      b.box(edge, a + .841 * Z, {6.798, 2.896, .093}, .044);
      b.box({{.081, .221, .061}, Surface::Matte}, a + 1.071 * Z,
            {6.36, 2.45, .444}, .211);
    }
    for (double x : {17., 33., 55.}) {
      V p{x * s, -106., 0};
      b.tube(inox, p, p + 6.5 * Z, .123, 16);
      b.tube(edge, p, p + .841 * Z, .179, 16);
      b.bend(steel, p + 5.51 * Z, p + 7.16 * Z, p + 7.37 * Z - 2. * Y, .097);
      b.box(navy, p + 7.37 * Z - 2.08 * Y, {.519, 1.116, .161}, .066);
      b.box(lamp, p + 7.29 * Z - 2.08 * Y, {.438, 1.02, .076}, .027);
    }
    for (int j = 0; j < 8; j++) {
      auto a = V(s * (5.51 + j * 1.5), -104., 0);
      b.tube(inox, a, a + .786 * Z, .122, 12);
      b.tube(safety, a + .628 * Z, a + .722 * Z, .137, 12);
    }
  }
  b.box(tar, {0, -126, -.18}, {244., 45., .359});
  // Keep passenger crossings level with the bus stop. Tapered bays for
  // the shuttle pull-in and contrasting tactile strips at the kerb.
  for (double side : {-1., 1.}) {
    for (int i = 0; i < 40; i++) {
      double x = side * (4.92 + 1.54 * i);
      b.box(i % 2 ? ivory : charcoal, {x, -107.1, .073}, {1.523, .448, .161},
            .032);
      b.box(safety, {x, -106.526, .011}, {1.523, .631, .021});
    }
    for (double y : {-108., -125.4})
      b.box(safety, {side * 34.81, y, .021}, {60.12, .19, .029});
    for (int j = 0; j < 4; ++j) {
      V p{side * (10.43 + 16.43 * j), -122.91, .026};
      b.box(ivory, p, {5.24, .184, .029});
      for (double sign : {-1., 1.})
        b.beam(ivory, p + 2.58 * X, p + 1.23 * X + .73 * sign * Y, .212, .026);
    }
    for (double y : {-119., -119.26})
      b.box(ivory, {side * 34.517, y, .024}, {60.45, .131, .031});
    for (int j = 0; j < 11; j++) {
      auto p = V(side * (6.62 + 1.518 * j), -117.411, .021);
      b.beam(safety, p, p + 1.41 * X + .966 * Y, .164, .026);
    }
    for (int i = 0; i < 12; ++i)
      b.box(ivory, {side * 4.37, -107.55 - 1.459 * i, .024},
            {.374, .446, .032});
    // Stainless steel balustrades and canopied portal.
    for (int i = 0; i <= 12; ++i) {
      V a{side * 4.57, -103. + 2 * i, 3.58 * i / 12};
      b.tube(steel, a, a + 1.046 * Z, .049, 12);
      if (i != 12) {
        auto v = V(0, 2., 3.58 / 12.);
        b.panel(glass, a + .5 * v + .58 * Z, v, .884 * Z);
        b.beam(edge, a + .119 * Z, a + .119 * Z + v, .084, .081);
      }
    }
    V end{side * 5.82, -87., 7.15};
    b.beam(inox, end, {side * 5.82, -79., 10.246}, .116, .121);
    b.beam(edge, end, {side * 5.82, -79., 7.15}, .191, .215);
    b.tube(steel, end - 7.15 * Z, end, .146, 18);
  }
  for (int i = -3; i <= 3; i++)
    b.box(ivory, {i * 1.088, -115.553, .022}, {.621, 17.47, .023});
  for (int i = 0; i < 5; ++i) {
    b.box(edge, {0, -87. + i * 1.97, 7.119}, {12.42, .174, .252});
    if (i != 4)
      b.panel(glass, {0, -86.016 + i * 1.97, 7.18}, 12.12 * X, 1.85 * Y);
  }
  for (double x : {-2.81, 2.81})
    b.box(lamp, {x, -83.082, 6.968}, {.097, 7.833, .077});
}
void jetbridge(Tooling &b) {
  for (double s : {-1., 1.}) {
    for (int i = 0; i < 9; i++) {
      V p{s * 1.39, -32 + i * 3.252, 3.58};
      b.beam(steel, p, p + 2.861 * Z, .101, .108);
      b.beam(pearl, p, p + 3.252 * Y + 2.861 * Z, .138, .117);
      b.panel(glass, p + 1.626 * Y + 1.431 * Z, s * 3.252 * Y, 2.843 * Z);
      b.beam(inox, p + .925 * Z, p + .925 * Z + 3.252 * Y, .079, .079);
    }
    for (double y : {-9., -23.}) {
      V p{s * 1., y, 0};
      b.tube(inox, p, p + 3.31 * Z, .214, 20);
      b.box(pearl, p + 1.628 * Z, {.617, .592, 2.7}, .055);
      b.tube(rubber, p - .37 * X + .411 * Z, p + .371 * X + .411 * Z, .408, 32);
    }
  }
  b.box(pad, {0, -16.935, 3.356}, {3.019, 30.12, .448}, .075);
  b.box(pearl, {0, -16.935, 6.491}, {3.049, 30.12, .268}, .078);
  b.box(lamp, {0, -17., 6.329}, {.235, 29.36, .049});
  for (int i = 0; i < 21; ++i)
    b.box(edge, {2.046, -21.72 + i * .301, .106 + .166 * i},
          {1.227, .341, .132});
  for (double s : {-1., 1.}) {
    V a{2.046 + s * .578, -21.76, .064}, q = a + V(0, 6.212, 3.391);
    b.beam(pearl, a, q, .127, .221);
    rail(b, a, q, 1.131, safety);
  }
  b.box(edge, {2.046, -14.97, 3.442}, {1.31, 1.466, .211});
  for (int i = 0; i < 9; i++) {
    double y = -2.794 + .121 * i;
    for (double s : {-1., 1.})
      b.box(rubber, {1.172 * s, y, 4.897}, {.314, .083, 2.633}, .032);
    b.box(rubber, {0, y, 6.175}, {2.63, .087, .19}, .027);
  }
}
} // namespace
void GlobalModels::airport(const transport::AirRoute &air) {
  Tooling b;
  for (int i = 0; i < 2; i++) {
    auto &a = i ? air.alpine : air.harbor;
    runway(b, a.runway);
    for (unsigned j = 3; j < a.stands; j++) {
      auto center = V(-164. - (j - 3) * 55., -1., 0);
      b.box(pad, center - .125 * Z, {54.956, 55., .206});
      b.box(safety, center + .03 * Z, {37., .196, .027});
      for (double side : {-1., 1.})
        b.box(pearl, center + side * 23. * X + .018 * Z, {.163, 51., .022});
    }
    hall(b, i);
    metreChart(b, Surface::Asphalt, FieldFinish::Runway);
    field[i] = b.finish();
    auto &f = field[i];
    f.push_back(placard(i ? U"ALP ALPINE INTERNATIONAL" : U"HBA HARBOR AIRPORT",
                        {0, -87.37, 8.871}, 30.9 * X, 2.975));
    f.push_back(
        placard(U"A1  DEPARTURES", {12, -47.116, 6.849}, 8.28 * X, 1.11));
    f.push_back(placard(U"101 CHECK IN", {0, -59.182, 6.911}, 15.21 * X, 1.23));
  }
  apronGeometry(b);
  metreChart(b, Surface::Concrete, FieldFinish::Apron);
  metreChart(b, Surface::Asphalt, FieldFinish::Runway);
  apron = b.finish();
  jetbridge(b);
  bridge = b.finish();
  tower(b, {-105, -157, 0});
  for (int i = 0; i < 4; ++i) {
    double x = 220 + 91 * i;
    b.box(pearl, {x, 14, 9}, {81, 84, 18}, .337);
    b.box(glazing, {x, 56., 7.5}, {71., .14, 14.89});
    for (int j = 0; j < 12; j++)
      b.box(inox, {x - 34. + j * 6., 56.3, 8.43}, {.239, .273, 16.75});
    b.patch(pearl, 8, 24, Z, [&](double u, double v) {
      return V{x + 85 * (u - .5), 14 + 87 * (v - .5), 17.98 + 5 * sin(pi * v)};
    });
  }
  hangars = b.finish();
  for (double x : {-4., 4.}) {
    b.tube(inox, {x, 0, 0}, {x, 0, 3.626}, .137);
    b.beam(steel, {x, 0, 3.626}, {x, -3.75, 3.414}, .168, .161);
  }
  b.panel(glass, {0, -1.837, 3.521}, 9.78 * X, 3.74 * Y + .212 * Z);
  b.box(navy, {0, -3.81, 3.259}, {9.98, .134, .423});
  b.box(edge, {0, -1., .512}, {6.41, .631, .122}, .044);
  for (double x : {-2.63, 2.63})
    b.tube(inox, {x, -1, 0}, {x, -1, .485}, .052);
  airportStop = b.finish();
  airportStop.push_back(
      placard(U"A1  AIRPORT EXPRESS", {0, -3.899, 3.262}, 9.77 * X, .39));
  busSign.push_back(
      placard(U"A1  AIRPORT", {4.166, 0, 2.518}, -2.22 * Y, .329));
}
} // namespace omg::industrial
