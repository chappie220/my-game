#include "game/industrial/civic_models.hpp"
#include "game/industrial/fabrication.hpp"
#include <stdexcept>

namespace omg::industrial {
namespace {
using namespace shop;
constexpr Finish footing{{.342, .321, .286}, Surface::Concrete},
    zinc{{.443, .483, .494}, Surface::Brushed},
    wine{{.39, .057, .031}, Surface::Weathered},
    marine{{.054, .124, .186}, Surface::Weathered},
    signal{{.695, .081, .026}, Surface::Enamel},
    fog{{.608, .641, .61}, Surface::Weathered};
constexpr double sides[]{-1., 1.};

void lamps(Tooling &b, V p, double height) {
  b.tube(footing, p, p + 1.03 * Z, .417, 16);
  b.tube(edge, p + .94 * Z, p + .45 * height * Z, .177, 12);
  b.tube(zinc, p + .44 * height * Z, p + height * Z, .14, 12);
  p += height * Z;
  b.box(navy, p, {3.76, .25, .19});
  for (double side : sides) {
    b.beam(edge, p - 1.4 * Z, p + side * 1.65 * X, .087, .087);
    for (int i = 0; i < 2; i++) {
      V a = p + V(side * (.45 + i * .83), 0, .34);
      b.box(steel, a, {.744, .39, .632});
      b.box(lamp, a - .202 * Y, {.626, .028, .493});
      for (int j = -2; j <= 2; j++)
        b.box(black, a + V(.115 * j, .237, 0), {.04, .119, .539});
    }
  }
}

void pipeRack(Tooling &b) {
  // The median and all four traffic lanes remain clear under the
  // transverse steam header. Longitudinal return runs above the apron.
  constexpr double x = 219., y = -11.5, z = 7.6;
  for (double v : {y, 10.}) {
    for (double u : {x - 1.07, x + 1.07}) {
      V p{u, v, .035};
      b.box(footing, p + .426 * Z, {.96, .99, .852}, .055);
      b.box(navy, p + .878 * Z, {.67, .73, .08});
      b.box(edge, p + 4.37 * Z, {.271, .346, 7.05});
      for (double s : sides)
        b.box(iron, p + V(.148 * s, 0, 4.37), {.064, .459, 7.05});
      for (int i = 0; i < 6; i++)
        b.box(i % 2 ? safety : black, p + V(-.194, 0, 1.026 + i * .227),
              {.041, .483, .226});
      b.beam(iron, p + 5.08 * Z, p + V(0, v < 0 ? 1.94 : -1.94, 6.96), .21,
             .21);
    }
    b.box(edge, {x, v, 6.954}, {2.61, .411, .25});
    b.box(iron, {x, v, 4.881}, {2.41, .33, .21});
    for (double s : sides)
      b.beam(steel, {x + s, v, 4.9}, {x - s, v, 6.93}, .11, .144);
  }
  for (double s : sides) {
    V p{x + 1.07 * s, y, 7.};
    for (double h : {0., 1.43})
      b.box(iron, p + V(0, 10.75, h), {.19, 21.84, .152});
    for (int i = 0; i < 13; ++i) {
      V q = p + Y * (21.5 * i / 12.);
      b.box(edge, q + .709 * Z, {.157, .14, 1.465});
      if (s > 0)
        b.box(steel, {x, q.y, 7.098}, {2.17, .13, .208});
      if (i < 12)
        b.beam(edge, q + (i % 2 ? 1.43 : 0.) * Z,
               q + (21.5 / 12.) * Y + (i % 2 ? 0. : 1.43) * Z, .127, .127);
    }
  }
  for (double u = 226.; u <= 266.; u += 8.) {
    V p{u, y, .035};
    b.box(footing, p + .41 * Z, {.933, 1.14, .82});
    b.box(steel, p + 3.89 * Z, {.332, .49, 6.22});
    b.box(edge, p + 7.051 * Z, {.355, 2.47, .232});
    for (double s : sides) {
      b.beam(iron, p + 5.89 * Z, p + V(0, s, 6.91), .164, .19);
      b.box(safety, p + V(0, s * .564, .49), {.824, .051, .148});
    }
  }
  for (double s : sides)
    b.box(iron, {242.5, y + s * .89, 6.96}, {47.26, .16, .224});
  for (int i = 0; i < 3; i++) {
    double r = std::array{.398, .247, .149}[i];
    double shift = std::array{-.482, .241, .741}[i];
    Finish jacket = std::array{zinc, iron, teal}[i];
    V elbow{x + shift, y + shift, z - .398 + r};
    auto run = [&](V a, V d) {
      b.tube(jacket, a, d, r, 24);
      V axis = normalize(d - a);
      for (double t = 1.24; t < distance(a, d) - .28; t += 2.84) {
        V p = a + axis * t;
        b.tube(edge, p, p + axis * .088, r + .029, 16);
        b.tube(i == 0 ? safety : zinc, p + .101 * axis, p + .147 * axis,
               r + .027, 16);
      }
    };
    V start{elbow.x, 17., elbow.z}, end{267. + shift, elbow.y, elbow.z};
    b.bend(jacket, start - 1.54 * Y, start, start - 1.54 * Z, r);
    run(start - 1.54 * Z, {start.x, start.y, .14});
    run(elbow + 1.54 * Y, start - 1.54 * Y);
    b.bend(jacket, elbow + 1.54 * Y, elbow, elbow + 1.54 * X, r);
    run(elbow + 1.54 * X, end - 1.54 * X);
    b.bend(jacket, end - 1.54 * X, end, end - 1.54 * Z, r);
    run(end - 1.54 * Z, {end.x, end.y, .12});
    for (auto p : {start, end}) {
      b.tube(footing, {p.x, p.y, .035}, {p.x, p.y, .49}, r + .141);
      b.tube(edge, {p.x, p.y, 2.42}, {p.x, p.y, 2.59}, r + .097);
    }
  }
  b.box(navy, {217.79, -.24, 7.68}, {.192, 5.84, .962});
  for (double v : {-3.65, 3.14}) {
    b.box(steel, {217.82, v, 7.68}, {.199, .375, .92});
    for (int j = 0; j < 3; j++)
      b.box(amber, {217.698, v, 7.41 + j * .273}, {.059, .303, .116});
  }
}

void container(Tooling &b, V p, Finish skin) {
  // Forty foot corrugated shell. Doors and locking gear face the
  // approach from the truck weigh-in, corner posts carry the stack.
  b.box(skin, p + 1.295 * Z, {12.08, 2.31, 2.52});
  for (double side : sides) {
    for (double z : {.078, 2.512})
      b.box(skin, p + V(0, side * 1.162, z), {12.17, .124, .152});
    for (int i = 0; i < 39; i++)
      b.box(skin, p + V(-5.7 + .3 * i, side * 1.168, 1.292),
            {.13, .077, 2.314});
    for (double d : sides)
      b.box(skin, p + V(d * 6.008, side * 1.136, 1.295), {.162, .162, 2.59});
    V door = p + V(-6.048, .54 * side, 1.29);
    b.box(navy, door, {.042, 1.072, 2.448});
    b.box(skin, door - .031 * X, {.053, 1.038, 2.396});
    for (double d : sides) {
      auto lock = door + V(-.086, d * .316, 0);
      b.box(zinc, lock, {.051, .049, 2.318});
      for (double z : {-1., -.48, .48, 1.})
        b.box(edge, lock + z * Z, {.087, .102, .084});
      b.box(inox, lock + V(-.027, -d * .116, -.39), {.042, .268, .051});
    }
  }
  b.box(footing, p + V(-6.116, .552, 1.757), {.03, .415, .41});
  for (int j = 0; j < 3; ++j)
    b.box(black, p + V(-6.134, .552, 1.66 + j * .09), {.014, .293, .035});
}

void shed(Tooling &b) {
  Finish wall{{.381, .467, .488}, Surface::Rib};
  b.box(wall, {245, -33.5, 4.82}, {49, 11, 9.74});
  b.box(edge, {245, -33.5, 9.792}, {50, 11.9, .261});
  b.box(marine, {245, -33.5, 7.92}, {49.16, 11.19, 1.67});
  b.box(footing, {245, -26.87, .549}, {49, 2.34, 1.33});
  for (int j = 0; j < 9; ++j) {
    V p{223.8 + 5.31 * j, -27.95, 1.217};
    b.box(rubber, p + 2.22 * Z, {4.27, .22, 4.44});
    for (int k = 0; k < 13; ++k)
      b.box(k == 6 ? tint : enamel, p + V(0, .149, .18 + k * .326),
            {3.793, .13, .318});
    b.box(iron, p + V(0, 2., -.21), {3.89, .81, .313});
    for (double s : sides) {
      b.box(rubber, p + V(1.927 * s, 2.279, -.427), {.321, .254, .711});
      b.box(safety, p + V(s * 2.17, .289, 1.994), {.157, .594, 3.988});
      b.beam(marine, p + V(s * 2.2, 0, 4.52), p + V(s * 2.2, 2.36, 5.74), .138,
             .17);
    }
    b.box(lamp, p + V(0, .591, 5.29), {1.41, .252, .112});
    b.box(tint, p + V(0, .094, 6.72), {4.89, .14, 1.09});
    for (int k = -2; k <= 2; k++)
      b.box(silver, p + V(k * .887, .186, 6.72), {.049, .088, 1.16});
  }
  b.box(steel, {245, -26.48, 7.04}, {49.8, 3.79, .201});
  for (int k = 0; k < 4; ++k) {
    V q{226. + k * 10, -34., 9.94};
    b.box(zinc, q + .74 * Z, {3.4, 2.5, 1.55});
    for (int i = 0; i < 8; i++)
      b.box(navy, q + V(0, 1.255, .36 + i * .112), {3., .129, .074});
  }
}

void silos(Tooling &b) {
  for (int i = 0; i < 3; i++) {
    V p{286., 23. + 11 * i, 0};
    double h = i == 1 ? 21. : 16.;
    b.tube(footing, p, p + .76 * Z, 4.612, 40);
    b.tube(i == 1 ? zinc : fog, p + .74 * Z, p + h * Z, 4.19, 48);
    for (double z = 1.9; z < h; z += 2.46)
      b.tube(edge, p + z * Z, p + (z + .069) * Z, 4.227, 48);
    b.tube(marine, p + (h - 3.4) * Z, p + (h - 2.16) * Z, 4.21, 48);
    b.tube(steel, p + h * Z, p + (h + .151) * Z, 4.327, 48);
    b.tube(iron, p + (h + .14) * Z, p + (h + 1.01) * Z, .781, 24);
    for (int j = 0; j < 24; ++j) {
      auto at = [&](int k) {
        return p + 4.25 * radial(Z, k * pi / 12.) + h * Z;
      };
      V a = at(j), d = at(j + 1);
      b.box(safety, a + .62 * Z, {.056, .056, 1.24});
      for (double z : {.71, 1.23})
        b.beam(safety, a + z * Z, d + z * Z, .053, .053);
    }
    ladder(b, p - V(0, 4.45, 0), .76, h + 1.24);
    for (int k = 0; k < 3; k++) {
      V a = p + V(4.51, .58 * k, 0);
      b.tube(steel, a, a + (h + 1.21) * Z, .163, 12);
      b.tube(steel, a + (h + 1.21) * Z, a - 4.51 * X + (h + 1.21) * Z, .163,
             12);
      b.tube(edge, a + V(-4.51, 0, h + 1.24), a + V(-4.51, 0, h + .13), .185);
    }
  }
}

// Portal-mounted luffing cranes. The inclined lattice jib and tie rods sit
// above a slewing house, leaving a through track below the travelling legs.
void derrick(Tooling &b, V p, V direction, double lift) {
  V right = cross(Z, direction), pivot = p + 11.84 * Z;
  for (double s : sides) {
    for (double t : sides) {
      V foot = p + V(s * 5.7, t * 5.4, .22),
        head = p + V(s * 3., t * 3., 10.58);
      b.box(marine, foot + .74 * Z, {1.67, 4.22, 1.46});
      for (double offset : {-1.28, 1.28}) {
        V hub = foot + V(0, offset, .42);
        b.tube(rubber, hub - 1. * X, hub + 1. * X, .621, 14);
      }
      b.beam(signal, foot + Z, head, 1.32, 1.08);
      b.beam(signal, foot + V(0, 0, 3), head - 6. * t * Y, .38, .52);
    }
    b.box(wine, p + V(0, s * 3, 10.58), {8., 1.32, 1.24});
  }
  b.tube(steel, p + 10.77 * Z, pivot, 3.71, 28);
  glm::dmat3 axes{direction, right, Z};
  auto body = [&](Finish f, V offset, V size) {
    b.box(f, pivot + axes * offset, size, 0, axes);
  };
  body(signal, {-2.7, 0, .73}, {15.68, 7.4, 1.46});
  body(wine, {-8.43, 0, 2.7}, {4.12, 7., 3.87});
  body(enamel, {-3.8, 0, 3.13}, {5.08, 5.74, 3.72});
  body(steel, {-3.8, 0, 5.07}, {5.4, 6.03, .22});
  body(marine, {2.6, 2.09, 3.2}, {3.3, 2.33, 3.67});
  body(tint, {2.6, 2.09, 3.73}, {3.49, 2.49, 2.1});
  body(enamel, {2.6, 2.09, 5.02}, {3.58, 2.72, .21});
  for (int i = 0; i < 8; i++)
    body(edge, {-3.8, -2.89, 2.32 + i * .263}, {3.68, .18, .12});
  V apex = pivot - 1.72 * direction + 17. * Z;
  V toe = pivot + 3.96 * direction + 2.13 * Z;
  V tip = toe + direction * std::sqrt(44. * 44. - lift * lift) + lift * Z;
  V normal = normalize(cross(tip - toe, right));
  for (double s : sides) {
    V peak = apex + right * s * 1.24;
    for (double x : {-7., 4.})
      b.beam(signal, pivot + direction * x + right * s * 2.8, peak, .674, .65);
    b.tube(steel, peak, tip + right * s, .087, 8);
    b.tube(iron, peak, mix(toe, tip, .71) + right * s + .88 * normal, .099, 8);
    for (int j = 0; j < 18; j++) {
      auto point = [&](int k, double side) {
        return mix(toe, tip, k / 18.) + s * right + .89 * side * normal;
      };
      auto coat = j < 4 || j >= 15 || j == 9 ? signal : fog;
      for (double h : sides)
        b.beam(coat, point(j, h), point(j + 1, h), .213, .231);
      double sign = j % 2 ? 1. : -1.;
      b.beam(coat, point(j, sign), point(j + 1, -sign), .129, .137);
      b.beam(coat, point(j, 1), point(j, -1), .117, .131);
      if (s > 0)
        b.beam(coat, point(j, 1), point(j + 1, 1) - 2. * right, .111, .128);
    }
    b.tube(black, tip + s * .43 * right, tip + s * .43 * right - 16. * Z, .064,
           8);
  }
  b.tube(iron, tip - 1.26 * right, tip + 1.26 * right, 1.06, 16);
  b.box(safety, tip - 16. * Z, {2.8, 1.36, 1.29});
  b.box(steel, tip - 16.94 * Z, {.48, .44, 1.35});
  b.box(red, apex + 1.23 * right + .43 * Z, {.38, .38, .45});
}
} // namespace

Model quayside() {
  Tooling b;
  // Concrete aprons join the raised sidewalk to the lower service ground.
  b.box(footing, {245., -29.425, -.087}, {52., 19.15, .25});
  b.box(footing, {286., 35.925, -.087}, {12., 32.15, .25});
  b.box(footing, {342., 34.5, -.087}, {14., 25., .25});
  b.box(footing, {440.5, 56.425, -.087}, {51., 73.15, .25});
  b.box(footing, {396.5, -28.925, -.087}, {127., 18.15, .25});
  pipeRack(b);
  shed(b);
  silos(b);
  // Open-ended truck aprons. The space between the two marshalling bays
  // stays clear across the street from the construction entrance.
  constexpr Finish freight[]{marine, wine, fog, teal, rust, marine};
  auto load = [&](double x, double y, int layers, int start) {
    for (int i = 0; i < layers; i++) {
      container(b, {x, y, 2.59 * i + .038}, freight[(start + i) % 6]);
    }
  };
  load(232, -17., 2, 0);
  load(245, -17., 1, 3);
  load(258, -17., 3, 2);
  load(343., 24., 2, 1);
  load(343., 26.65, 3, 4);
  load(343., 39., 1, 0);
  load(422., 23., 3, 1);
  load(422., 25.65, 4, 4);
  load(422., 28.3, 2, 0);
  for (int k = 0; k < 6; k++) {
    load(350. + k * 14., -24., 1 + (k * 5) % 3, k);
    load(350. + k * 14., -21.3, 1 + k % 2, k + 2);
    if (k % 3)
      load(350. + k * 14., -17., 1 + k % 3, k + 1);
  }
  for (double x : {443.3, 454.7}) {
    b.box(footing, {x, 53., .067}, {2.4, 79., .31});
    b.box(steel, {x, 53., .278}, {.23, 79., .14});
  }
  derrick(b, {449., 28., 0}, normalize(V(.84, -.54, 0)), 28.);
  derrick(b, {449., 74., 0}, normalize(V(.75, .67, 0)), 36.);
  for (auto p : {V(236, -14, 14.), V(273, -13, 17.), V(339, 45, 16.),
                 V(432, 16, 23.), V(376, -15, 18.)})
    lamps(b, {p.x, p.y, 0}, p.z);
  // Armco on the apron edge with paired rails, expansion joints and
  // retroreflective post caps, stopping before the marked crossings.
  for (double x : {231., 245., 259., 357., 371., 385., 399.}) {
    double y = x < 275. ? -9.39 : -14.41;
    for (double z : {.53, .816})
      b.box(zinc, {x + 6.94, y + .15, z}, {13.948, .105, .234});
    for (int i = 0; i < 7; i++) {
      V p{x + i * 2., y, .034};
      b.box(edge, p + .47 * Z, {.112, .149, .947});
      b.box(safety, p + .983 * Z, {.154, .193, .118});
      for (double z : {.533, .783})
        b.box(iron, p + V(0, .194, z), {.083, .064, .058});
    }
  }
  auto result = b.finish();
  result.push_back(
      placard(U"Q04 6.5 M CLEARANCE", {217.681, -.24, 7.68}, -5.72 * Y, .822));
  return result;
}
} // namespace omg::industrial
