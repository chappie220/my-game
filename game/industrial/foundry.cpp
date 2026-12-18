#include "game/industrial/civic_models.hpp"
#include "game/industrial/fabrication.hpp"

namespace omg::industrial {
namespace {
using namespace shop;
constexpr Finish concrete{{.49, .459, .415}, Surface::Concrete},
    grout{{.255, .256, .244}, Surface::Concrete},
    mill{{.265, .248, .213}, Surface::Weathered},
    clinker{{.399, .166, .084}, Surface::Patina},
    marine{{.091, .143, .19}, Surface::Weathered},
    primer{{.411, .053, .023}, Surface::Weathered},
    lift{{.782, .165, .021}, Surface::Weathered},
    ochre{{.954, .406, .026}, Surface::Enamel},
    cobalt{{.021, .103, .234}, Surface::Rib},
    smoke{{.016, .055, .071}, Surface::Tint};
constexpr double sides[]{-1., 1.};

void strut(Tooling &b, Finish f, V a, V d, double r) { b.beam(f, a, d, r, r); }

// Raised joints and annular platforms share a rolled shell profile.
// Keep UVs in metres around each course, including the tapered throat.
void course(Tooling &b, Finish f, V foot, double lo, double hi, double r,
            double top) {
  b.patch(f, 64, 3, -X,
          [=](double u, double v) {
            return foot + std::lerp(lo, hi, v) * Z +
                   std::lerp(r, top, v) * radial(Z, u * 2 * pi);
          },
          {float(pi * (r + top)), float(hi - lo)});
}
void gallery(Tooling &b, V p, double r) {
  b.tube(iron, p - .23 * Z, p, r, 64);
  course(b, steel, p, -.19, .083, r + .018, r + .018);
  constexpr int sectors = 24;
  for (int j = 0; j < sectors; j++) {
    auto a = p + r * radial(Z, 2 * pi * j / sectors);
    auto d = p + r * radial(Z, 2 * pi * (j + 1) / sectors);
    strut(b, safety, a, a + 1.04 * Z, .065);
    for (double h : {.51, 1.04})
      strut(b, safety, a + h * Z, d + h * Z, .057);
    if (j % 2 == 0)
      strut(b, iron, a - .19 * Z, a - 1.48 * normalize(a - p) - 1.4 * Z, .154);
  }
}
void stack(Tooling &b, V foot, double h, double r) {
  b.tube(grout, foot, foot + 2.1 * Z, 1.48 * r, 48);
  for (int j = 0; j < 10; j++) {
    double v = j * .1;
    double radius = r * (1. - .41 * v);
    course(b, j >= 5 ? (j % 2 ? primer : enamel) : mill, foot, h * v,
           h * (v + .1), radius, radius - .041 * r);
    course(b, iron, foot, h * v, h * v + .105, radius + .048, radius + .048);
    if (j == 4 || j == 7 || j == 9)
      gallery(b, foot + v * h * Z, radius + .76);
  }
  auto tip = foot + h * Z;
  course(b, edge, tip, -.48, .12, .634 * r, .634 * r);
  b.tube(black, tip - .21 * Z, tip - .19 * Z, .62 * r, 48);
  rim(b, iron, tip + .115 * Z, Z, .614 * r, .079);
  for (double s : sides) {
    auto a = foot + V(.331 * s, -r - .25, .04);
    auto d = tip + V(.331 * s, -.59 * r - .25, 0);
    strut(b, inox, a, d, .072);
    for (double z = .25; z < h; z += .321) {
      auto q = mix(a, d, z / h);
      if (s < 0)
        strut(b, inox, q, q + .662 * X, .038);
      if (int(z / .321) % 6 == 0)
        strut(b, iron, q, q + .43 * Y, .061);
    }
    b.tube(red, tip + .55 * s * r * X, tip + .55 * s * r * X + .32 * Z, .104);
  }
}
void furnace(Tooling &b, V p) {
  b.tube(grout, p, p + 2. * Z, 5.86, 64);
  constexpr std::array levels{1.94, 6., 9., 14.1, 15.3, 22.7, 23.22, 26.4};
  constexpr std::array radii{4.16, 4.44, 5.74, 5.86, 5.62, 2.95, 2.62, 2.47};
  for (size_t j = 1; j < levels.size(); j++) {
    auto bottom = levels[j - 1], top = levels[j], r = radii[j - 1],
         end = radii[j];
    course(b, j == 5 ? clinker : mill, p, bottom, top, r, end);
    course(b, edge, p, bottom, bottom + .19, r + .094, r + .094);
    for (int k = 0; k < 24; k++) {
      auto n = radial(Z, k * pi / 12);
      strut(b, iron, p + bottom * Z + r * n, p + top * Z + end * n, .108);
    }
  }
  for (double v : {.25, .54, .83}) {
    double h = 15.3 + 7.4 * v, r = std::lerp(5.62, 2.95, v) + .078;
    course(b, iron, p, h, h + .099, r, r - .032);
  }
  for (double z : {10., 14.63})
    gallery(b, p + z * Z, 7.12);
  gallery(b, p + 22.94 * Z, 4.26);
  gallery(b, p + 26.36 * Z, 3.57);
  dome(b, iron, p + 26.34 * Z, 2.42, .98);
  course(b, mill, p, 27., 30., .939, 2.47);
  b.tube(charcoal, p + 29.4 * Z, p + 29.44 * Z, 2.2, 40);
  rim(b, iron, p + 30. * Z, Z, 2.45, .121);
  // The bustle main feeds the ring of downward-pointing tuyere stocks.
  rim(b, mill, p + 7.18 * Z, Z, 6.24, .78, 96);
  for (int i = 0; i < 16; i++) {
    V n = radial(Z, i * pi / 8.);
    V a = p + 6.24 * n + 7.13 * Z, d = p + 5.68 * n + 4.32 * Z;
    b.tube(iron, a, d, .344, 16);
    b.tube(mill, d - 1.44 * n, d + .417 * n, .391, 20);
    b.tube(steel, d + .318 * n, d + .472 * n, .47, 20);
    b.tube(charcoal, d + .464 * n, d + .53 * n, .29, 16);
    b.tube(amber, d + .525 * n, d + .55 * n, .157);
    if (i % 2 == 0) {
      V q = p + 7.04 * n;
      strut(b, iron, q, q + 14.62 * Z, .48);
      b.box(grout, q + .88 * Z, {1.23, 1.23, 1.76}, .045);
      for (double z : {3., 9.4, 13.9})
        b.box(mill, q + z * Z, {.83, .83, .25});
    }
  }
  for (double s : sides) {
    V a = p + V(s * 2.26, 0, 24.45), d = a + 2.62 * s * X;
    b.tube(iron, a, d, .687, 28);
    b.bend(mill, d, d + 1.44 * s * X, d + 1.44 * s * X + 1.44 * Z, .687);
    V riser = d + 1.44 * s * X + 1.44 * Z;
    b.tube(mill, riser, riser + 4.33 * Z, .687, 28);
    b.bend(mill, riser + 4.33 * Z, riser + 6.03 * Z, riser + 6.03 * Z + 1.7 * Y,
           .687);
    b.tube(iron, riser + 6.03 * Z + 1.7 * Y, p + V(s * 6.32, 14.2, 11.6), .687,
           28);
    for (double h : {.2, 2.18, 4.16})
      b.tube(edge, riser + h * Z, riser + (h + .16) * Z, .798, 28);
  }
}
void chargingTower(Tooling &b, V p) {
  for (double i : sides)
    for (double j : sides) {
      auto q = p + V(i * 2.18, j * 2.18, 0);
      b.box(grout, q + Z, {1.36, 1.36, 2}, .054);
      strut(b, iron, q, q + 35. * Z, .374);
      for (int k = 0; k < 8; k++) {
        V a = q + (.2 + k * 4.32) * Z;
        V d = a - 4.36 * (i * j > 0 ? i * X : j * Y);
        strut(b, mill, a, d, .305);
        strut(b, steel, a, d + 4.32 * Z, .172);
        strut(b, steel, d, a + 4.32 * Z, .172);
        b.box(steel, a + .32 * Z, {.58, .58, .91});
      }
    }
  for (int k = 0; k < 8; k++) {
    V a = p + V(k % 2 ? 1.73 : -1.73, -1.313, k * 4.32);
    V d = a + V(k % 2 ? -3.46 : 3.46, 0, 4.32);
    for (int j = 0; j < 19; j++)
      b.box(steel, mix(a, d, (j + .5) / 19.), {.269, 1.063, .064});
    for (double side : sides) {
      auto off = .495 * side * Y;
      strut(b, iron, a + off, d + off, .139);
    }
    rail(b, a - .56 * Y, d - .56 * Y, 1.06);
    auto landing = p + Z * (4.32 * (k + 1) - .094);
    b.box(iron, landing + .99 * Y, {4.85, 2.87, .188});
    for (double side : sides)
      b.box(iron, landing + V(side * 2.021, -1.435, 0), {.808, 1.98, .188});
    rail(b, p + V(-2.4, -2.41, 4.32 * (k + 1)),
         p + V(2.4, -2.41, 4.32 * (k + 1)), 1.06);
  }
  b.box(mill, p + 35.86 * Z, {4.33, 4.33, 2.64}, .068);
  b.box(edge, p + 37.17 * Z, {5.32, 5.32, .18});
  for (int i = -2; i <= 2; i++)
    b.box(smoke, p + V(i * .766, -2.17, 36.11), {.698, .15, .964});
  V a = p + V(2.16, 2., 33.73), d = p + V(11.5, 4.7, 30.36);
  b.beam(iron, a, d, 2.66, .48);
  b.beam(steel, a + .48 * Z, d + .48 * Z, 1.61, .576);
  for (double s : sides) {
    auto off = s * 1.29 * normalize(cross(Z, d - a));
    rail(b, a + off, d + off, 1.29);
    for (int k = 0; k < 9; k++)
      strut(b, iron, mix(a, d, k / 9.) + off,
            mix(a, d, (k + 1) / 9.) + off + 1.16 * Z, .091);
  }
}
void hotBlast(Tooling &b) {
  for (double x : {-19., -13.}) {
    V p{x, 17, 0};
    course(b, mill, p, 0, 21, 2.66, 2.55);
    dome(b, mill, p + 21. * Z, 2.55, 2.36);
    for (double z = 1.; z < 21.; z += 2.3)
      course(b, iron, p, z, z + .184, 2.75 - z * .005, 2.75 - z * .005);
    for (double h : {7.2, 15.6, 21.})
      gallery(b, p + h * Z, 3.14);
    ladder(b, p - 2.93 * Y, .73, 22.);
    b.tube(iron, p + 22.74 * Z, p + 25. * Z, 1.05, 32);
    b.tube(mill, p + 25. * Z, p + V(0, 14, 15), 1.05, 32);
  }
  // Main crosses the access lane high enough to clear trucks.
  V a{-19, 5, 14.7}, d{-3, 5, 14.7};
  for (auto q : {a, d}) {
    auto side = q.x == a.x ? -X : X;
    auto c = q + 2. * side;
    b.tube(inox, c - 11.46 * Z, c - 2. * Z, 1.067, 40);
    b.bend(inox, c - 2. * Z, c, q, 1.067);
    for (double h : {2.6, 5.36, 9.318})
      flange(b, c - h * Z, Z, 1.35, 16, iron);
    b.bend(inox, c - 11.46 * Z, c - 13.46 * Z, c - 13.46 * Z + 2. * Y, 1.067);
    b.tube(inox, c - 13.46 * Z + 2. * Y, c - 13.46 * Z + 12. * Y, 1.067, 36);
  }
  b.tube(inox, a, d, 1.067, 40);
  for (double t : {.04, .34, .66, .96})
    flange(b, mix(a, d, t), X, 1.33, 18, iron);
  for (int k = 1; k < 16; k++)
    b.tube(steel, a + X * double(k), a + X * (k + .056), 1.108, 36);
  for (double x : {-16., -7.}) {
    for (double s : sides) {
      V foot{x, 5 + s * 1.45, 0};
      b.box(grout, foot + .73 * Z, {1.24, 1.24, 1.46});
      strut(b, iron, foot, foot + 13.6 * Z, .41);
      strut(b, steel, foot + 10.3 * Z, foot + V(s * 2, 0, 13.18), .249);
    }
    b.box(iron, {x, 5, 13.4}, {4.24, 3.89, .458});
  }
  for (int i = 0; i < 3; i++) {
    V q{-21, 4, 5.13 + i * 1.12};
    b.tube(i == 1 ? mill : steel, q, q + 18.8 * X, .435, 28);
    for (int j = 0; j < 6; j++) {
      auto v = q + (1.54 + 3. * j) * X;
      b.tube(edge, v, v + .136 * X, .512, 20);
    }
    b.tube(iron, q + 18.8 * X, q + 18.8 * X + 12. * Y, .435, 24);
  }
}

void castingHall(Tooling &b) {
  for (int i = 0; i < 9; i++) {
    double x = 5. * i - 20.;
    double h = i < 6 ? 16.2 : 12.4;
    Finish wall{{.419, .396, .342}, Surface::Rib};
    b.box(wall, {x, 36, h * .5}, {4.99, 11., h});
    b.box(iron, {x, 36, h + .16}, {5., 12., .32});
    b.box(steel, {x, 36, h + 1.51}, {4.96, 4.6, 2.47});
    for (int j = -2; j <= 2; j++) {
      b.box(smoke, {x + .94 * j, 33.65, h + 1.5}, {.847, .126, 1.34});
      b.box(smoke, {x + .94 * j, 30.45, h - 2.1}, {.847, .126, 2.28});
    }
    b.box(iron, {x, 36, h + 2.84}, {5., 5.4, .2});
    b.box(iron, {x - 2.48, 30.39, h * .5}, {.31, .38, h});
    b.box(iron, {x, 30.34, 3.62}, {4.34, .371, 7.24});
    for (int j = 0; j < 19; j++)
      b.box(steel, {x, 30.13, .26 + j * .355}, {4.02, .124, .338});
    b.box(lamp, {x, 30.05, 7.406}, {1.42, .273, .16});
  }
}
void lightPole(Tooling &b, V p, double h) {
  b.tube(grout, p, p + .87 * Z, .37, 16);
  b.tube(steel, p, p + h * Z, .129, 18);
  p += h * Z;
  b.box(edge, p, {2.8, .248, .433});
  for (int i = -1; i <= 1; i++) {
    V q = p + .842 * i * X;
    b.box(navy, q, {.739, .38, .606}, .045);
    b.box(lamp, q - .204 * Y, {.639, .091, .431}, .038);
  }
}
} // namespace

Model steelworks() {
  Tooling b;
  castingHall(b);
  stack(b, {-19., 26.2, 0}, 43., 2.06);
  stack(b, {16.2, 24., 0}, 38.4, 1.95);
  stack(b, {-10., 25.5, 0}, 31.8, 1.38);
  chargingTower(b, {-6.5, 13, 0});
  furnace(b, {5, 17.7, 0});
  hotBlast(b);
  for (int i = 0; i < 3; i++) {
    V p{15. + 3.36 * i, 13, 0};
    course(b, i == 1 ? iron : mill, p, 1., 20. + i * 2., 1.39, 1.27);
    b.tube(iron, p, p + 1.1 * Z, 1.58, 40);
    for (double h : {6.64, 12.3, 18.2})
      gallery(b, p + h * Z, 1.64);
    b.tube(iron, p + (19.6 + i * 2.) * Z, p + (20.46 + i * 2.) * Z, 1.445, 40);
    b.tube(black, p + (20.46 + i * 2.) * Z, p + (20.49 + i * 2.) * Z, 1.24, 40);
    auto q = p + V(0, -1., 16.71);
    b.bend(steel, q, q - 2.16 * Y, q - 2.16 * Y - 2.16 * Z, .52);
    b.tube(steel, q - 2.16 * Y - 2.16 * Z, q - 2.16 * Y - 12.1 * Z, .52, 24);
    b.tube(iron, q - 2.16 * Y - 12.1 * Z, q + V(0, 15, -12.1), .52, 24);
  }
  b.box({{.61, .574, .494}, Surface::Rib}, {16., 6., 3.67}, {13., 6., 7.34});
  b.box(edge, {16., 6., 7.41}, {13.5, 6.75, .22});
  rail(b, {9.44, 2.67, 7.5}, {22.56, 2.67, 7.5}, 1.06);
  for (int i = 0; i < 12; i++)
    b.box(smoke, {10.39 + i * 1.02, 2.96, 5.79}, {.916, .19, 1.49});
  for (double x : {12., 18.8}) {
    b.box(edge, {x, 2.87, 2.17}, {4.02, .27, 4.34});
    for (int i = 0; i < 14; i++)
      b.box(mill, {x, 2.69, .21 + .27 * i}, {3.77, .11, .257});
    b.box(lamp, {x, 2.56, 4.65}, {1.71, .361, .13});
  }
  lightPole(b, {6.5, 3., 0}, 8.1);
  lightPole(b, {-15., 1.6, 0}, 8.7);
  return b.finish();
}

namespace {
// Each bay has an inner and outer row of uprights, transoms, decking,
// swivel clamps and a diagonal. The debris net sags between the clips.
void scaffold(Tooling &b, V p, V axis, int count, int lifts, bool net) {
  auto inside = cross(Z, axis);
  constexpr double pitch = 2.43, rise = 1.94;
  for (int i = 0; i <= count; i++) {
    auto a = p + axis * (pitch * i);
    for (double depth : {0., 1.14}) {
      auto q = a + depth * inside;
      b.box(iron, q + .063 * Z, {.29, .29, .126});
      b.tube(steel, q, q + (lifts * rise + .93) * Z, .047, 8);
    }
    for (int j = 0; j <= lifts; j++) {
      auto q = a + (rise * j + .19) * Z;
      strut(b, iron, q - .13 * inside, q + 1.27 * inside, .085);
      b.tube(mill, q - .078 * Z, q + .094 * Z, .086, 6);
      if (i == count)
        continue;
      auto end = q + axis * pitch;
      strut(b, steel, q, end, .081);
      strut(b, steel, q + 1.14 * inside, end + 1.14 * inside, .078);
      b.beam(j % 3 ? wood : mill, q + .56 * inside + .091 * Z,
             end + .56 * inside + .091 * Z, 1.06, .091);
      strut(b, i % 2 ? steel : safety, q + .701 * Z, end + .701 * Z, .053);
      if (j == lifts)
        continue;
      strut(b, mill, q + (i % 2 ? 0. : rise) * Z, end + (i % 2 ? rise : 0.) * Z,
            .071);
      if (net) {
        auto cloth = [=](double u, double v) {
          double slack = sin(pi * u) * sin(pi * v);
          return q + axis * (pitch * u) + Z * (rise * v - .089 * slack) +
                 inside * (.118 + slack * (.143 + .034 * sin(21. * u + j)));
        };
        b.patch(
            {{.027, .247f + .013f * ((i + 2 * j) % 4), .276}, Surface::Fabric},
            12, 6, -inside, cloth, {2.43, 1.94});
      }
    }
  }
}

// Parameter u runs aft. The lower stem has a submerged bulb while the
// upper courses flare forward and out to the weather deck.
V plating(double u, double v, double s) {
  double bow = pow(1. - u, 5.), stern = pow(u, 10.);
  double breadth = 11.25 * (1. - .94 * pow(1. - u, 4.4 + 4. * v) - .35 * stern);
  double bilge = 1. - .48 * pow(1. - v, 9.);
  double bulb = exp(-95. * (v - .167) * (v - .167));
  return {s * breadth * bilge,
          2.76 + 70. * u + bow * (4.26 * (1. - v) - 4.74 * bulb) -
              1.9 * stern * (1. - v),
          1.84 + v * (14.5 + 2.72 * bow + .41 * stern)};
}
void vessel(Tooling &b) {
  for (double side : sides) {
    for (int j = 0; j < 9; j++) {
      Finish f = j < 4 ? primer : marine;
      f.c *= .88f + .049f * ((j * 3) % 5);
      double t = j / 9.;
      b.patch(f, 128, 9, side * X,
              [=](double u, double v) { return plating(u, t + v / 9., side); },
              {35, 1});
      for (int i = 0; i < 80; i++) {
        auto a = plating(i / 80., t, side), d = plating((i + 1) / 80., t, side);
        strut(b, j == 4 ? ivory : iron, a, d, j == 4 ? .145 : .048);
      }
      for (int i = 0; i < 13; i++) {
        double u = (i + .22 + .51 * (j % 2)) / 13.;
        for (int k = 0; k < 4; k++)
          strut(b, iron, plating(u, t + k / 36., side),
                plating(u, t + (k + 1) / 36., side), .057);
      }
    }
    for (int i = 0; i < 60; i++) {
      auto a = plating(i / 60., 1., side), d = plating((i + 1) / 60., 1., side);
      strut(b, iron, a, d, .202);
      strut(b, steel, a, a + 1.11 * Z, .072);
      for (double h : {.576, 1.11})
        strut(b, steel, a + h * Z, d + h * Z, .054);
    }
    V q = plating(.063, .844, side), n = normalize(V(side, -.9, -.18));
    b.tube(mill, q - .65 * n, q + .34 * n, .961, 40);
    rim(b, inox, q + .36 * n, n, .859, .135);
    b.tube(black, q + .32 * n, q + .395 * n, .689, 32);
    V arm = q + .62 * n - 2.41 * Z, w = cross(Z, n);
    strut(b, iron, arm, q + .36 * n, .33);
    for (double s : sides) {
      auto a = arm + w * s * 1.17 + .614 * Z;
      b.bend(iron, arm, arm + 1.1 * s * w, a, .189);
      b.beam(steel, a - .283 * Z, a + .368 * Z, .483, .22);
    }
    for (int j = 0; j < 10; j++) {
      auto a = plating(.023, .231 + .031 * j, side);
      strut(b, ivory, a,
            plating(.023 + (j % 2 ? .003 : .006), .231 + .031 * j, side), .078);
    }
  }
  for (double u : {0., 1.}) {
    for (int j = 0; j < 9; j++) {
      b.patch(j < 4 ? primer : marine, 8, 9, u ? Y : -Y,
              [=](double a, double v) {
                return plating(u, (j + v) / 9., 2. * a - 1.);
              },
              {3, 1});
      auto level = j / 9.;
      strut(b, j == 4 ? ivory : iron, plating(u, level, -1.),
            plating(u, level, 1.), j == 4 ? .145 : .048);
    }
  }
  for (double v : {0., 1.})
    b.patch(iron, 128, 8, v ? Z : -Z,
            [=](double u, double a) { return plating(u, v, 2. * a - 1.); },
            {36, 12});
  for (int i = 0; i < 4; i++) {
    double z = 16.35 + i * 2.64;
    double w = i == 3 ? 19. : 14.5;
    b.box(enamel, {0, 57., z + 1.25}, {w, 9., 2.62}, .099);
    b.box(iron, {0, 57., z + 2.61}, {w + 1.41, 10.4, .241});
    for (int j = -6; j <= 6; j++)
      b.box(smoke, {j * w / 14., 52.45, z + 1.46},
            {w / 16., .23, i == 3 ? 1.68 : .876}, .059);
    rail(b, {-w * .5, 51.97, z + 2.7}, {w * .5, 51.97, z + 2.7}, 1.09, steel);
  }
  b.tube(iron, {0, 55, 26.8}, {0, 55, 36}, .16, 16);
  for (int i = 0; i < 4; i++) {
    auto q = V(0, 55, 29.2 + i * 1.65);
    b.tube(enamel, q - (3. - i * .52) * X, q + (3. - i * .52) * X, .13);
  }
  for (int j = 0; j < 3; j++) {
    double y = 21. + 11. * j;
    b.box(mill, {0, y, 16.69}, {16.5, 9.406, 1.01});
    for (int i = -4; i <= 4; i++)
      b.box(iron, {0, y + i, 17.25}, {16.45, .25, .21});
  }
}
void cab(Tooling &b, V p, Finish f) {
  b.box(f, p + 1.38 * Z, {2.42, 2.36, 2.76}, .134);
  b.box(smoke, p + 1.62 * Z, {2.48, 2.43, 1.85}, .137);
  for (double s : sides) {
    for (double d : sides)
      b.box(f, p + V(s * 1.171, d * 1.146, 1.62), {.126, .126, 2.286}, .024);
    b.box(steel, p + V(.582 * s, -1.222, 1.62), {.054, .073, 1.89});
  }
  b.box(f, p + 2.813 * Z, {2.77, 2.68, .19}, .058);
  b.box(lamp, p + V(0, -1.31, 2.724), {1.44, .151, .088});
}
void goliath(Tooling &b) {
  constexpr double y = 21.;
  for (double s : sides) {
    double x = s * 19.;
    b.box(iron, {x, 39, 5.41}, {.514, 78, .22});
    b.box(inox, {x, 39, 5.56}, {.269, 78, .108});
    for (double d : sides) {
      auto a = V(x, y + 6. * d, 5.61), head = V(17.8 * s, y + 1.3 * d, 33.94);
      b.box(lift, a + 1.382 * Z, {2.06, 6.77, 1.61}, .118);
      for (int k = -2; k <= 2; k++) {
        V q = a + V(0, 1.232 * k, .589);
        b.tube(edge, q - .78 * X, q + .78 * X, .589, 20);
        b.tube(steel, q - .813 * X, q + .813 * X, .319, 16);
      }
      V foot = a + 2.08 * Z;
      b.beam(lift, foot, head, 1.79, 2.051);
      for (double k : sides) {
        auto v = k * .904 * X;
        b.beam(lift, foot + v, head + v, .149, 2.29);
      }
      for (int j = 0; j < 7; j++)
        b.box(iron, mix(foot, head, j / 7.), {2.14, 2.39, .218});
    }
    b.box(lift, {x, y, 7.54}, {1.71, 12.26, 1.06});
    b.box(lift, {17.8 * s, y, 33.41}, {3.68, 5.58, 2.37}, .113);
    b.box(lift, {0, y + s * 1.61, 35.96}, {42.45, 1.33, 3.52}, .08);
    for (double z : {34.23, 37.72})
      b.box(lift, {0, y + s * 1.61, z}, {42.86, 2.047, .236});
    for (int j = -10; j <= 10; j++)
      b.box(primer, {2.042 * j, y + s * 2.343, 35.96}, {.141, .26, 3.48});
    rail(b, {-21.3, y + s * 2.49, 37.83}, {21.3, y + s * 2.49, 37.83}, 1.16,
         ochre);
    b.box(steel, {0, y + s * 1.26, 37.91}, {42.65, .254, .219});
  }
  b.box(lift, {-13, y, 39.29}, {6.61, 4.71, 2.73}, .153);
  cab(b, {-8.5, y - 1., 38.}, enamel);
  for (int i = 0; i < 13; i++)
    b.box(edge, {-14.5, y - 2.37, 38.45 + i * .133}, {2.06, .134, .06});
  V block{0, y, 22.61};
  b.box(iron, {0, y, 33.97}, {5.63, 4.41, .731}, .124);
  b.box(lift, {0, y, 38.182}, {5.6, 4.4, .566}, .106);
  b.box(lift, block, {4.4, 1.4, 1.38}, .121);
  for (int i = -2; i <= 2; i++) {
    V p = block + .822 * i * X;
    b.tube(iron, p - .852 * Y, p + .852 * Y, .458, 24);
    b.tube(ochre, p - .9 * Y, p + .9 * Y, .328, 24);
    for (double s : sides)
      b.tube(edge, p + .46 * s * Y, p + .46 * s * Y + 11.2 * Z, .052, 8);
  }
  b.tube(iron, block, block - 1.52 * Z, .244);
  rim(b, iron, block - 2.02 * Z, Y, .663, .172);
}
} // namespace

Model drydock() {
  Tooling b;
  vessel(b);
  goliath(b);
  for (double side : sides) {
    for (double z : {34.33, 37.52})
      b.box(iron, {0, 21 + side * 2.494, z}, {42.14, .116, .138});
    for (int k = 0; k < 18; k++)
      b.box(black, {(k - 8.5) * 2.161, 21. + side * 2.461, 34.71},
            {.517, .059, .528}, 0,
            glm::dmat3(glm::rotate(Matrix(1), pi / 4, Y)));
    b.box(navy, {0, 21. + side * 2.521, 36.195}, {12.62, .18, 1.927});
  }
  for (int i = -2; i <= 2; i++)
    b.box(lamp, {i * 8.018, 18.738, 33.93}, {1.391, .358, .216});
  for (double s : sides) {
    b.box(grout, {s * 19., 39., 2.61}, {10., 78., 5.22});
    for (int i = 0; i < 13; i++) {
      double y = i * 6. + 3.;
      b.box(concrete, {s * 19., y, 5.24}, {10., 5.967, .19});
      b.box(iron, {s * 14., y, 3.23}, {.174, .378, 4.114});
      V p{s * 15.28, y, 5.33};
      b.tube(iron, p, p + .82 * Z, .376, 20);
      b.tube(safety, p + .76 * Z, p + .95 * Z, .482, 20);
      for (int k = 0; k < 4; k++) {
        auto a = p + V(-s * 1.29, -2.24 + k * 1.5, -.21);
        b.box(k % 2 ? black : ochre, a, {.224, 1.491, .43});
      }
    }
    for (double y : {8., 39., 64.})
      lightPole(b, {22.32 * s, y, 5.33}, 18.93);
    rail(b, {s * 14.35, 0, 5.33}, {s * 14.35, 78, 5.33}, 1.08);
    scaffold(b, {s * 12.66, s > 0 ? 13. : 42.16, 0}, s * Y, 12, 9, false);
    scaffold(b, {s * 9.12, s > 0 ? 4.35 : 9.21, 0}, s * Y, 2, 8, false);
  }
  for (int i = 0; i < 19; i++) {
    double y = 8. + 3.41 * i;
    b.box(grout, {0, y, .721}, {2.11, 1.73, 1.442});
    b.box(wood, {0, y, 1.64}, {2.25, 1.83, .4});
    if (i > 2)
      for (double s : sides) {
        b.box(concrete, {s * 3.37, y, .721}, {1.69, 1.73, 1.442});
        b.box(wood, {s * 3.37, y, 1.64}, {1.62, 1.82, .4});
      }
  }
  auto parts = b.finish();
  parts.push_back(
      placard(U"DOCK 04   /   450 T", {0, 18.368, 36.193}, 11.6 * X, 1.404));
  return parts;
}

namespace {
void towerCrane(Tooling &b) {
  V base{-9, 3.93, 0};
  b.box(grout, base + .579 * Z, {4.43, 4.72, 1.158}, .056);
  for (int i = 0; i < 4; i++) {
    V corner = base + 1.63 * radial(Z, (i + .5) * pi * .5);
    V across = base + 1.63 * radial(Z, (i + 1.5) * pi * .5);
    b.box(iron, corner + 1.232 * Z, {.74, .74, .161}, .031);
    strut(b, ochre, corner + 1.31 * Z, corner + 29.4 * Z, .217);
    for (int k = 0; k < 12; k++) {
      V a = corner + (1.36 + 2.31 * k) * Z, d = across + (1.36 + 2.31 * k) * Z;
      strut(b, ochre, a, d, .167);
      strut(b, ochre, a + (k % 2 ? 0. : 2.31) * Z, d + (k % 2 ? 2.31 : 0.) * Z,
            .149);
      b.box(safety, a, {.296, .296, .481});
      if (k % 2 == 0) {
        b.box(steel, a + .35 * Z, {.278, .278, .085});
        b.tube(inox, a - .18 * Y, a + .18 * Y, .076, 6);
      }
    }
  }
  ladder(b, base + V(0, -.51, 1.14), .721, 27.89);
  for (double z : {24.46, 27.47, 29.25}) {
    V q = base + z * Z;
    b.box(ochre, q, {4.17, 4.01, .24});
    for (int j = 0; j < 4; j++) {
      V a = q + 2.812 * radial(Z, (j + .5) * pi * .5);
      V d = q + 2.812 * radial(Z, (j + 1.5) * pi * .5);
      rail(b, a, d, 1.06, steel);
      strut(b, ochre, a, a - .438 * (a - q) - 1.37 * Z, .137);
    }
  }
  b.tube(iron, base + 29.34 * Z, base + 30.11 * Z, 1.862, 48);
  for (double z : {29.46, 29.89})
    rim(b, ochre, base + z * Z, Z, 1.849, .114);
  b.box(ochre, base + V(1.27, -1.623, 29.93), {3.36, 3.62, .332}, .038);
  cab(b, base + V(1.546, -2.19, 30.09), enamel);
  b.box(ochre, base + V(-3.46, 0, 30.34), {9.34, 2.79, .622}, .068);
  b.box(ochre, base + V(-4.138, 0, 31.52), {3.86, 1.87, 1.764}, .104);
  rail(b, base + V(-8., -1.314, 30.61), base + V(-1., -1.314, 30.61), 1.07,
       steel);
  for (int i = 0; i < 5; i++) {
    V q = base + V(-7.76 + i * .376, 0, 29.25);
    b.box(concrete, q, {.367, 2.39, 3.496}, .051);
    b.box(black, q + V(0, -1.207, -.89), {.361, .061, 1.381});
    strut(b, safety, q + V(-.171, -1.26, -1.38), q + V(.171, -1.26, -.65),
          .139);
  }
  V tip = base + 38.23 * Z;
  for (double s : sides) {
    V top = tip + s * .362 * Y;
    V root = base + V(0, s * .819, 30.59);
    for (double d : sides)
      strut(b, ochre, root + d * 1.113 * X, top, .204);
    for (int k = 0; k < 6; k++) {
      auto a = mix(root - 1.113 * X, top, k / 6.);
      auto c = mix(root + 1.113 * X, top, k / 6.);
      strut(b, ochre, a, c, .127);
      strut(b, ochre, c, mix(root - 1.113 * X, top, (k + 1) / 6.), .101);
    }
    for (V a : {base + V(-7.53, s * 1.061, 30.64), base + V(11.7, 0, 32.18),
                base + V(23.76, 0, 32.18)})
      b.tube(steel, top, a, .065, 8);
  }
  b.tube(ochre, tip - .62 * Y, tip + .62 * Y, .319);
  b.tube(red, tip, tip + .569 * Z, .162);
  V boom = base + V(.61, 0, 30.56);
  for (int i = 0; i < 15; i++) {
    V a = boom + 1.72 * i * X, d = a + 1.72 * X;
    V crown = a + .86 * X + 1.61 * Z;
    strut(b, ochre, a + .82 * Y, a - .82 * Y, .146);
    strut(b, ochre, a + 1.61 * Z, d + 1.61 * Z, .176);
    for (double s : sides) {
      V offset = .82 * s * Y;
      strut(b, ochre, a + offset, d + offset, .181);
      strut(b, ochre, a + offset, crown, .13);
      strut(b, ochre, d + offset, crown, .13);
    }
  }
  auto end = boom + 25.8 * X;
  for (double s : sides)
    strut(b, ochre, end + s * .82 * Y, end + 1.61 * Z, .131);
  b.tube(iron, end - .91 * Y, end + .91 * Y, .179, 16);
  b.tube(red, end + 1.63 * Z, end + 1.946 * Z, .116);
  V trolley = boom + 13.11 * X, hook = trolley - 5.06 * Z;
  b.box(iron, trolley, {1.739, 2.006, .377}, .051);
  b.box(ochre, hook, {.947, .548, .612}, .068);
  b.tube(iron, hook - .337 * Y, hook + .337 * Y, .214, 20);
  rim(b, iron, hook - .666 * Z, Y, .342, .079);
  for (double s : sides) {
    for (double d : sides) {
      b.tube(edge, trolley + V(s * .624, d * .377, 0),
             hook + V(s * .31, d * .23, 0), .039, 8);
      b.tube(iron, hook - Z, hook + V(1.67 * s, .887 * d, -5.016), .041, 8);
    }
    b.box(iron, hook + V(s * 1.67, 0, -5.061), {.173, 2.14, .18}, .025);
  }
  for (int i = 0; i < 6; i++) {
    b.box(wood, hook - (4.882 - .146 * i) * Z, {4.59, 1.757, .134}, .018);
    for (double s : sides)
      b.box(iron, hook + V(1.67 * s, 0, -4.882 + .146 * i),
            {.119, 1.816, .148});
  }
}
void reinforcing(Tooling &b, V p, double h) {
  for (int j = 0; j < 12; j++) {
    auto a = p + .326 * radial(Z, j * pi / 6.);
    b.tube(clinker, a, a + (h - .137 * (j % 3)) * Z, .026, 8);
  }
  for (double z = .11; z < h - .31; z += .279) {
    for (int j = 0; j < 4; j++) {
      auto a = p + .492 * radial(Z, (j + .5) * pi * .5) + z * Z;
      auto d = p + .492 * radial(Z, (j + 1.5) * pi * .5) + z * Z;
      strut(b, iron, a, d, .029);
    }
  }
}
void concreteFrame(Tooling &b) {
  constexpr double rise = 3.91;
  b.box(grout, {0, 18, .127}, {32.38, 22.783, .254});
  b.box(grout, {.16, 22., 10.77}, {5.684, 6.41, 21.54}, .041);
  for (int j = 0; j < 5; j++) {
    double z = rise * j, deck = z + rise;
    b.box(j == 4 ? wood : concrete, {0, 18, deck - .121},
          {31.175, 21.122, .242}, .032);
    for (int i = 0; i < 6; i++) {
      double x = -15. + 6 * i;
      b.box(grout, {x, 18, deck - .393}, {.56, 20.61, .322});
      for (int k = 0; k < 4; k++) {
        V q{x, 8. + k * (20. / 3), z};
        b.box(concrete, q + 1.8 * Z, {.769, .769, 3.6}, .025);
        if (j == 4)
          reinforcing(b, q + rise * Z, 2.331 + .215 * ((i + k) % 3));
        if (k == 0) {
          for (double s : sides)
            for (double h : {.612, 1.79, 3.02}) {
              V hole = q + V(s * .244, -.385, h);
              b.tube(grout, hole, hole - .012 * Y, .034, 10);
            }
        }
      }
    }
    for (int k = 0; k < 4; k++)
      b.box(j == 4 ? wood : concrete, {0, 8. + k * (20. / 3), deck - .44},
            {30.845, .662, .398});
    for (double side : sides) {
      rail(b, {-15.4, 18. + 10.45 * side, deck},
           {15.4, 18. + 10.45 * side, deck}, 1.08, ochre);
      rail(b, {15.47 * side, 7.54, deck}, {15.47 * side, 28.46, deck}, 1.08,
           ochre);
    }
    // Shore the live pour from the preceding deck.
    if (j == 4)
      for (int i = 0; i < 20; i++) {
        double x = 1.497 * i - 14.312;
        b.box(wood, {x, 17.976, deck - .437}, {.169, 21.592, .391});
        for (int k = 0; k < 6; k++) {
          auto a = V(x, 8.9 + 3.57 * k, z);
          b.box(iron, a + .071 * Z, {.291, .291, .142});
          b.tube(mill, a, a + 2.32 * Z, .065, 8);
          b.tube(steel, a + 2.32 * Z, a + 3.31 * Z, .047, 8);
          b.tube(lift, a + 2.22 * Z, a + 2.429 * Z, .091, 8);
          b.box(iron, a + 3.218 * Z, {.302, .323, .186});
        }
      }
  }
  scaffold(b, {-15.52, 6.14, 0}, X, 7, 10, true);
  scaffold(b, {-16.931, 28.14, 0}, -Y, 9, 10, true);
  scaffold(b, {3.264, 6.14, 0}, X, 5, 3, false);
}
void hoarding(Tooling &b) {
  for (double s : sides) {
    for (int i = 0; i < 8; i++) {
      auto p = V(s * (3. + 1.96 * i), .529, 0);
      b.box(cobalt, p + 1.231 * Z, {1.954, .095, 1.927});
      b.box(steel, p + 2.22 * Z, {1.96, .174, .073});
      b.box(inox, p + V(-s * .961, -.031, 1.134), {.072, .175, 2.268});
      b.box(grout, p + .192 * Z, {1.948, .619, .384}, .04);
      b.box(black, p + V(0, -.319, .193), {1.94, .034, .328});
      for (int k = -3; k <= 3; k++) {
        auto stripe = p + V(.254 * k, -.343, .192);
        b.beam(ochre, stripe - V(.091, 0, .142), stripe + V(.091, 0, .142),
               .028, .114);
      }
    }
    auto a = V(s * 1.91, .58, 0);
    b.box(steel, a + 1.573 * Z, {.218, .244, 3.146}, .025);
    b.box(iron, a + 3.277 * Z, {.591, .361, .388}, .051);
    b.box(lamp, a + V(0, -.181, 3.276), {.48, .075, .283}, .034);
  }
}
} // namespace

Model constructionSite() {
  Tooling b;
  concreteFrame(b);
  towerCrane(b);
  hoarding(b);
  lightPole(b, {13.67, 3.092, 0}, 7.34);
  for (double s : sides)
    b.box(wood, {9. + 1.93 * s, 4.4, .071}, {.18, 2.06, .142}, .021);
  for (int i = 0; i < 8; i++)
    b.box(wood, {9., 4.4, .218 + i * .152}, {5.27, 1.99, .152}, .021);
  constexpr std::array positions{-10., -3., 3., 10.};
  constexpr std::array titles{U"C01 CHECK REBAR", U"C02 SURVEY ANCHORS",
                              U"C03 SECURE BRACING", U"C04 INSPECT SPAN 04"};
  for (double x : positions) {
    b.box(steel, {x, .434, 1.452}, {1.747, .155, .405}, .023);
    b.box(iron, {x, .46, 1.995}, {.269, .267, .097}, .015);
    b.box(concrete, {x, .371, .845}, {1.792, .291, .631}, .017);
    V p{x, .348, 1.452};
    b.box(edge, p, {1.83, .128, .491}, .036);
    for (double s : sides)
      for (double d : sides) {
        auto q = p + V(.857 * s, -.059, .179 * d);
        b.tube(inox, q, q - .031 * Y, .018, 6);
      }
    b.box(safety, p + .215 * Z, {1.787, .162, .044}, .014);
    b.box(iron, p + V(0, -.054, .547), {.79, .179, .098}, .021);
    b.box(lamp, p + V(0, -.122, .516), {.68, .079, .061}, .019);
  }
  // Mount inspection samples at hand height on the street side.
  for (int i = -3; i <= 3; i++) {
    V a{positions[0] + i * .218, .197, .583};
    b.tube(clinker, a, a + .527 * Z, .027, 12);
    for (int j = 1; j < 12; j++) {
      auto p = a + .043 * j * Z;
      b.tube(iron, p, p + .009 * Z, .032, 8);
    }
  }
  for (double h : {.721, .972})
    b.tube(clinker, {positions[0] - .786, .151, h},
           {positions[0] + .786, .151, h}, .028, 12);
  V center{positions[1], .198, .845};
  b.box(edge, center, {1.484, .061, .438}, .014);
  for (double s : sides) {
    for (double d : sides) {
      auto p = center + V(.598 * s, -.031, .127 * d);
      b.tube(iron, p, p - .021 * Y, .085, 24);
      b.tube(inox, p - .021 * Y, p - .083 * Y, .061, 6);
      b.tube(steel, p - .082 * Y, p - .116 * Y, .032, 16);
    }
    V brace{positions[2] + .734 * s, s * .021 + .163, .845};
    b.box(edge, brace, {.073, .106, .512}, .014);
    strut(b, ochre, brace + .213 * Z, brace - .213 * Z - 1.468 * s * X, .053);
    V beam{positions[3], .141, .845};
    b.box(steel, beam + .166 * s * Z, {1.512, .186, .036}, .009);
    b.box(iron, beam + .637 * s * X, {.051, .145, .31});
  }
  b.box(mill, {positions[3], .15, .845}, {1.51, .043, .316});
  auto result = b.finish();
  for (size_t i = 0; i < positions.size(); i++)
    result.push_back(
        placard(titles[i], {positions[i], .278, 1.452}, 1.646 * X, .362));
  return result;
}
} // namespace omg::industrial
