#include "game/industrial/models.hpp"
namespace omg::industrial {
namespace {
void boltRing(Tooling &b, V center, V n, double radius, int count,
              double size) {
  V u = glm::normalize(glm::cross(n, std::abs(n.z) > .9 ? Y : Z)),
    v = glm::cross(u, n);
  for (int i = 0; i < count; i++) {
    double a = i * 2 * pi / count;
    V p = center + radius * (std::cos(a) * u + std::sin(a) * v);
    b.tube(silver, p, p + n * size, size, 6);
  }
}
Model linkMesh(unsigned i) {
  Tooling b;
  auto [axis, end, limit, speed, acceleration] = industry::arm[i];
  double r = i == 0 ? .244 : i < 3 ? .151 : .082;
  if (!i) {
    b.tube(steel, {}, Z * .092, .423, 36);
    boltRing(b, Z * .092, Z, .371, 12, .026);
    b.tube(orange, Z * .091, Z * .207, .325, 32);
    b.tube(black, Z * .205, Z * .254, .301, 32);
  }
  if (i < 3) {
    b.patch(orange, 36, 21, -X, [&](double u, double v) {
      double a = 2 * pi * u,
             k = r * (.73 + .39 * std::pow(std::cos(pi * v), 4));
      return V{.87 * k * std::cos(a), k * std::sin(a), v * end.z};
    });
    for (double s : {-1., 1.}) {
      b.box(orange, end * .485 + X * r * .656 * s,
            {r * .349, r * 1.327, end.z * .781}, r * .147);
      b.box(orange, end * .506 + V{s * r * .564, -r * .69, 0},
            {r * .228, r * .229, end.z * .681}, .013);
    }
    b.box(black, end * .435 - Y * r * .751, {.097, .021, .158}, .007);
    b.panel(sheet(Surface::Warning), end * .435 - Y * (r * .751 + .012),
            .089 * X, .04 * Z);
    // Anchor the corrugated loom in each link's rotating frame.
    auto curve = [&](double t) {
      return end * t + V{.118 * std::sin(t * pi) + r * .646,
                         r + .073 * std::sin(pi * t), 0};
    };
    b.patch(rubber, 88, 12, -X, [&](double u, double v) {
      double radius = .032 + .005 * std::cos(2 * pi * 36 * u);
      return curve(u) +
             radius * (std::cos(2 * pi * v) * X + std::sin(2 * pi * v) * Y);
    });
    for (double t : {.115, .5, .875})
      b.tube(steel, curve(t) - X * .13, curve(t) + .024 * X, .019);
  } else
    b.tube(orange, {}, end, r * .889, 24);
  if (i) {
    b.tube(orange, -axis * r * 1.145, axis * r * 1.145, r * 1.306, 36);
    for (double s : {-1., 1.}) {
      auto n = s * axis;
      b.tube(black, n * r * 1.145, n * r * 1.331, r * 1.067, 32);
      b.tube(steel, n * r * 1.331, n * r * 1.378, r * .895, 32);
      b.tube(rubber, n * r * 1.378, n * r * 1.411, r * .521, 24);
      boltRing(b, n * r * 1.378, n, .719 * r, 10, .079 * r);
    }
  }
  if (i == 5) {
    b.tube(steel, end - .165 * Z, end - .091 * Z, .103, 24);
    b.box(charcoal, end - .087 * Z, {.393, .122, .088}, .021);
    b.box(silver, end - .063 * Z, {.384, .139, .038}, .008);
  }
  return b.finish();
}
Model cargo(int type) {
  Tooling b;
  for (int i = -1; i <= 1; i++) {
    b.box(wood, {.451 * i, 0, -.246}, {.131, .622, .098});
    b.box(wood, {.451 * i, 0, -.301}, {.146, .647, .012});
  }
  for (int i = -2; i <= 2; i++)
    b.box(wood, {0, .129 * i, -.186}, {1.157, .105, .025});
  if (!type) {
    b.box({{.519, .312, .133}, Surface::Fabric}, {0, 0, .073},
          {1.052, .582, .492}, .02);
    for (double x : {-.39, .39})
      b.box(charcoal, {x, 0, .074}, {.022, .592, .503});
    b.box(ivory, {-.528, 0, .079}, {.011, .228, .134});
  } else if (type == 1) {
    for (int i = 0; i < 6; i++)
      for (int j = 0; j < 4; j++) {
        V p{-.536, -.237 + .094 * i, -.123 + .096 * j};
        b.tube(silver, p, p + 1.07 * X, .046, 16);
        b.tube(black, p - .005 * X, p, .034);
      }
  } else {
    b.box(blue, {0, 0, .038}, {1.061, .598, .424}, .029);
    b.box(steel, {0, 0, .253}, {1.098, .641, .046}, .017);
    for (double s : {-1., 1.}) {
      for (int i = -3; i <= 3; i++)
        b.box(blue, {.535 * s, i * .082, .047}, {.019, .024, .374});
      b.box(ivory, {.548 * s, 0, .112}, {.012, .201, .113});
    }
  }
  return b.finish();
}
} // namespace
Model controls(int state, Point center, Surface screen) {
  Tooling b;
  V p{center, 0};
  b.box(steel, p + .062 * Z, {.874, .562, .124}, .032);
  b.box(charcoal, p + .555 * Z, {.713, .467, .929}, .058);
  b.box(steel, p + V{0, -.234, .55}, {.593, .018, .728}, .008);
  for (int i = 0; i < 8; i++)
    b.box(black, p + V{0, -.248, .31 + i * .023}, {.36, .014, .008});
  b.panel(sheet(Surface::Warning), p + V{0, -.25, .73}, .326 * X, .066 * Z);
  double angle = .216;
  V up = std::cos(angle) * Z + std::sin(angle) * Y,
    n = std::cos(angle) * Y - std::sin(angle) * Z;
  glm::dmat3 rot{X, n, up};
  V c = p + V{0, .091, 1.405};
  b.box(charcoal, c, {.984, .189, .642}, .048, rot);
  b.box(steel, c - .099 * n, {.913, .021, .549}, .01, rot);
  b.box(black, c - .113 * n, {.896, .016, .526}, .007, rot);
  b.panel(sheet(screen), c - .122 * n, .836 * X, .468 * up);
  b.box(charcoal, p + Z * 1.036, {1.012, .655, .142}, .056);
  b.box(steel, p + V{0, -.179, 1.103}, {.925, .247, .027}, .013);
  for (int i = 0; i < 5; i++) {
    V q = p + V{-.351 + i * .125, -.184, 1.117};
    b.tube(black, q, q + Z * .024, .042, 24);
    b.tube(i == 0   ? sheet(Surface::Green)
           : i == 1 ? amber
           : i == 2 ? lamp
                    : rubber,
           q + .024 * Z, q + .033 * Z, .031, 20);
  }
  V stop = p + V{.329, -.187, 1.118};
  b.tube(gold, stop, stop + Z * .026, .086, 32);
  b.tube(black, stop + Z * .026, stop + Z * .072, .039, 24);
  b.tube({{.818, .011, .003}}, stop + .069 * Z, stop + .121 * Z, .062, 28);
  V post = p + V{-.456, .146, 1.65};
  b.tube(steel, post, post + .32 * Z, .019);
  b.tube(black, post + .314 * Z, post + .643 * Z, .046, 22);
  for (int j = 0; j < 3; j++) {
    V q = post + Z * (.339 + .099 * j);
    Finish color =
        std::array{Finish{{.026, .521, .146}, Surface::Green}, amber, red}[j];
    if (state != std::array{1, 0, 2}[j])
      color = {.219f * color.c};
    b.tube(color, q, q + .088 * Z, .052, 24);
  }
  V grip = p + V{.604, -.115, 1.254};
  b.box(black, grip + Y * .073, {.291, .142, .16}, .037);
  b.box(gold, grip, {.219, .116, .405}, .052, rot);
  b.box(charcoal, grip - n * .052, {.187, .047, .361}, .022, rot);
  b.panel(sheet(screen), grip - n * .078 + up * .077, .16 * X, .11 * up);
  for (int i = 0; i < 12; i++) {
    V q = grip - n * .077 + (.038 * (i % 4) - .057) * X -
          (.036 * (i / 4) + .019) * up;
    b.tube(i == 1 ? red : silver, q, q - .012 * n, .011);
  }
  b.patch(black, 224, 8, -Z, [&](double u, double v) {
    double a = u * 32 * pi;
    V t = X * std::cos(a) + Y * std::sin(a);
    return grip - .2 * Z - u * .659 * Z +
           t * (.025 + .006 * std::cos(2 * pi * v)) +
           .006 * Z * std::sin(2 * pi * v);
  });
  b.bend(black, grip + X * .025 - Z * .859, grip - Z * 1.071,
         grip - .321 * X - .851 * Z, .012);
  return b.finish();
}
Models::Models(const Commute &game) {
  rooms(game);
  vehicle();
  for (int i = 0; i < 6; i++)
    link[i] = linkMesh(i);
  for (int i = 0; i < 3; i++) {
    load[i] = cargo(i);
    assemblyHmi[i] = controls(i, {}, Surface::Module);
    terminal[i] = controls(
        i, game.site.rooms[1].furniture[5].center,
        std::array{Surface::Ready, Surface::Active, Surface::Alarm}[i]);
  }
  Tooling gauge;
  gauge.panel({{.017, .673, .523}}, X * .5, X, .017 * Z);
  meter = gauge.finish();
  Tooling jaw;
  jaw.box(steel, {0, 0, .004}, {.044, .103, .145}, .008);
  jaw.box(black, {0, 0, .058}, {.046, .111, .059}, .005);
  for (double y : {-.031, .031})
    jaw.tube(silver, {-.025, y, .012}, {.025, y, .012}, .008, 6);
  finger = jaw.finish();
  Tooling billet;
  billet.box(silver, {0, 0, -.06}, {.23, .216, .109}, .018);
  billet.tube(steel, -.019 * Z, .009 * Z, .076, 28);
  billet.tube(black, .009 * Z, .01 * Z, .059, 28);
  for (double x : {-.079, .079})
    for (double y : {-.071, .071}) {
      billet.tube(silver, {x, y, -.025}, {x, y, .006}, .022);
      billet.tube(charcoal, {x, y, .006}, {x, y, .008}, .012);
    }
  // Bearing pocket and cooling ribs on the exposed underside.
  billet.tube(charcoal, -.119 * Z, -.112 * Z, .067, 32);
  billet.tube(silver, -.12 * Z, -.119 * Z, .041, 28);
  billet.tube(black, -.121 * Z, -.12 * Z, .032, 28);
  for (double s : {-1., 1.})
    for (int i = -2; i <= 2; i++)
      billet.box(steel, {.032 * i, .087 * s, -.112}, {.011, .032, .012}, .003);
  part = billet.finish();
  campusModels(game.campus);
}
} // namespace omg::industrial
