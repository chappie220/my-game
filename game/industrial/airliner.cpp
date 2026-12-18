#include "game/industrial/fabrication.hpp"
#include "game/industrial/global_models.hpp"
namespace omg::industrial {
namespace {
using namespace shop;
constexpr Finish porcelain{{.836, .861, .898}, Surface::Coat},
    lagoon{{.006, .213, .274}, Surface::Coat},
    shell{{.754, .683, .58}, Surface::Enamel},
    fascia{{.026, .041, .063}, Surface::Enamel},
    tyre{{.082, .082, .085}, Surface::Tyre},
    warm{{.997, .833, .516}, Surface::TunnelLamp};
V barrel(double x, double angle, double side, double r = 2.06) {
  return {x, side * r * cos(angle), .692 + r * sin(angle)};
}
// Analytic skin stations are shared by the cutouts, lining and seals.
void windows(Tooling &b, double side) {
  for (int i = 0; i < 28; ++i) {
    auto center = -12.18 + .84 * i;
    for (int j = 0; j < 14; j++) {
      double a = .046 + .51 * j / 14.;
      b.tube(shell, barrel(center - .42, a, side, 1.919),
             barrel(center - .42, a + .51 / 14, side, 1.919), .013, 10);
    }
    auto contour = [&](double t, double scale, double radius, bool square) {
      double a = 2 * pi * t, dx = cos(a), dz = sin(a);
      double q = square ? 1 / std::max(std::abs(dx), std::abs(dz))
                        : pow(pow(std::abs(dx), 2.65) + pow(std::abs(dz), 2.65),
                              -1. / 2.65);
      return barrel(center + (square ? .42 : .183) * dx * q * scale,
                    .304 + (square ? .234 : .129) * dz * q * scale, side,
                    radius);
    };
    for (bool outer : {true, false}) {
      double r = outer ? 2.06 : 1.933;
      b.patch(outer ? porcelain
                    : Finish{{.799, .735, .632}, Surface::Headliner},
              48, 5, (outer ? side : -side) * Y, [&](double t, double v) {
                return glm::mix(contour(t, outer ? 1. : 1.13, r, false),
                                contour(t, 1., r, true), v);
              });
      b.patch(outer ? edge : shell, 48, 6, -X, [&](double t, double v) {
        return contour(t, (outer ? 1. : 1.13) - v * (outer ? .091 : .221),
                       std::lerp(r, 2.024, v) +
                           (outer ? .008 : -.016) * sin(pi * v),
                       false);
      });
    }
    b.patch(shell, 48, 6, side * Y, [&](double t, double v) {
      return contour(t, 1.097 + .12 * v, 1.925 - .024 * sin(v * pi), false);
    });
    b.patch(rubber, 48, 1, side * Y, [&](double t, double v) {
      return contour(t, .907 + .025 * v, 2.025, false);
    });
    b.patch(glass, 48, 2, side * Y, [&](double t, double v) {
      return contour(t, .011 + .91 * v, 2.022, false);
    });
  }
}
void fuselage(Tooling &b) {
  for (double s : {-1., 1.}) {
    auto skin = [&](Finish f, double a, double z, double from, double to,
                    double radius = 2.06) {
      b.patch(f, 8, 20, barrel(0, (from + to) / 2, s) - .692 * Z,
              [&](double u, double v) {
                return barrel(std::lerp(a, z, u), std::lerp(from, to, v), s,
                              radius);
              },
              {float(z - a), float(to - from)});
    };
    skin(lagoon, -12.6, 13.6, -pi / 2, -.39);
    skin(safety, -12.6, 13.6, -.39, -.356);
    skin(porcelain, -12.6, 13.6, -.356, -.337);
    skin(porcelain, -12.6, 11.28, -.337, .07);
    skin(porcelain, -12.6, 11.28, .538, pi / 2);
    skin(porcelain, 11.28, 13.6, .817, pi / 2);
    skin(porcelain, 11.28, 11.38, -.337, .817);
    skin(porcelain, 12.62, 13.6, -.337, .817);
    if (s > 0)
      skin(porcelain, 11.38, 12.62, -.337, .817);
    skin(porcelain, 10.92, 11.28, .07, .538);
    windows(b, s);
    for (double x : {-2.976, -1.296}) {
      for (double a : {-.273, .709})
        b.tube(edge, barrel(x - .34, a, s, 2.063), barrel(x + .34, a, s, 2.063),
               .012);
      for (double dx : {-.34, .34})
        for (int j = 0; j < 14; j++)
          b.tube(edge, barrel(x + dx, -.273 + .982 * j / 14., s, 2.063),
                 barrel(x + dx, -.273 + .982 * (j + 1) / 14., s, 2.063), .014,
                 8);
      b.tube(steel, barrel(x - .1, -.133, s, 2.071),
             barrel(x + .1, -.133, s, 2.071), .019);
    }
    // Painted perimeter seal and flush door handle in the cabin barrel.
    for (double x : {11.38, 12.62})
      for (int i = 0; i < 24; i++)
        b.tube(edge, barrel(x, -.337 + 1.154 * i / 24., s, 2.064),
               barrel(x, -.337 + 1.154 * (i + 1) / 24., s, 2.064), .014, 8);
    for (double a : {-.337, .817})
      b.tube(edge, barrel(11.38, a, s, 2.064), barrel(12.62, a, s, 2.064), .014,
             8);
    b.tube(steel, barrel(11.84, .116, s, 2.066), barrel(12.12, .116, s, 2.066),
           .025, 12);
    if (s > 0) {
      b.tube(fascia, barrel(12., .354, s, 2.032), barrel(12., .354, s, 2.078),
             .136, 24);
      b.tube(black, barrel(12., .354, s, 2.067), barrel(12., .354, s, 2.081),
             .107, 24);
    }
    b.patch(lagoon, 44, 56, V(-.46, s, 0), [&](double u, double v) {
      auto r = 2.06 * (1. - .97 * pow(u, 1.55));
      return barrel(-12.6 - 8.8 * u, pi * (v - .5), s, r) + Z * (1.31 * u * u);
    });
    auto front = [&](double t, double a) {
      double r = 2.06 * sqrt(1. - pow(t, 2.58));
      return barrel(13.6 + t * 5.58, a, s, r) - Z * (.608 * t * t);
    };
    for (int band = 0; band < 4; ++band) {
      auto a = std::array{-pi / 2, -.39, -.356, .291, pi / 2};
      auto paint = std::array{lagoon, safety, porcelain, porcelain};
      b.patch(paint[band], 46, 24, V(.35, s, band == 3 ? .67 : -.37),
              [&](double u, double v) {
                double t = band == 3 ? .313 * u : .999999 * (2 * u - u * u);
                return front(t, std::lerp(a[band], a[band + 1], v));
              });
    }
    // A raked windshield wrapping over the radome. Use the same two
    // boundaries for both skins and glazing so the central post meets.
    auto top = [&](double u) { return std::lerp(1.035, pi / 2 - .009, u * u); };
    auto lower = [&](double u) {
      return .311 + .192 * u + (pi / 2 - .512) * pow(u, 4);
    };
    auto lowerX = [&](double u) {
      return .313 + .616 * (1 - pow(1 - u, 1.74));
    };
    auto upperX = [&](double u) { return .313 + .329 * u; };
    auto shield = [&](double u, double v) {
      return front(std::lerp(lowerX(u), upperX(u), v),
                   std::lerp(lower(u), top(u), v));
    };
    b.patch(porcelain, 48, 24, V(1, s, 1), [&](double u, double v) {
      return front(upperX(u), std::lerp(top(u), pi / 2, v));
    });
    b.patch(porcelain, 48, 24, V(1, s, 1), [&](double u, double v) {
      return front(lowerX(u), std::lerp(.291, lower(u), v));
    });
    b.patch(porcelain, 24, 24, V(1, s, 1), [&](double u, double v) {
      return front(std::lerp(.929, .999999, 2 * u - u * u),
                   std::lerp(.291, pi / 2, v));
    });
    for (double u : {0., 1.})
      for (int k = 0; k < 16; k++)
        b.tube(fascia, shield(u, k / 16.), shield(u, (k + 1) / 16.), .034, 12);
    for (double v : {0., 1.})
      for (int k = 0; k < 28; k++)
        b.tube(fascia, shield(k / 28., v), shield((k + 1) / 28., v), .042, 12);
    b.patch(glass, 48, 24, V(1, s, 1), shield);
    for (double pillar : {.41, .691})
      for (int i = 0; i < 16; i++)
        b.tube(fascia, shield(pillar, i / 16.), shield(pillar, (i + 1.) / 16.),
               .025, 12);
    b.tube(black, shield(.161, .022), shield(.673, .116), .017, 12);
    b.tube(black, shield(.49, .081), shield(.811, .139), .013, 12);
    for (int i = -8; i < 8; i++) {
      auto mark = barrel(1.309 * i, -.198, s, 2.062);
      b.tube(edge, mark, mark + .014 * s * Y, .025, 10);
    }
    b.tube(inox, {11.36, 1.94 * s, .024}, {11.36, 1.57 * s, 2.11}, .041);
  }
  b.tube(inox, {-21.42, 0, 2}, {-21.21, 0, 2}, .136, 24);
  b.box(porcelain, {12, 0, -.097}, {2.99, 3.952, .194}, .038);
}
void aerofoil(Tooling &b, double s, bool rudder, bool horizontal) {
  auto point = [&](double u, double v) {
    double chord = horizontal ? 3.48 - 2.148 * u
                   : rudder   ? 5.998 - 4.71 * u
                              : 6.62 - 5.279 * u;
    double x = (horizontal ? -14.
                : rudder   ? -12.7
                           : 3.55) -
               (horizontal ? 3.7
                : rudder   ? 6.3
                           : 8.47) *
                   u;
    double width = chord * .062 * (1. + .47 * cos(v)) * sin(v);
    if (rudder)
      return V{x - chord * .5 * (1 - cos(v)), width, 1.595 + 7.78 * u};
    return V{x - chord * .5 * (1 - cos(v)), s * (horizontal ? 7.46 : 17.91) * u,
             (horizontal ? 1.793 : -.83) + u * (horizontal ? 1.36 : 1.672) +
                 width};
  };
  b.patch(rudder ? lagoon : porcelain, 36, 52, rudder ? Y : Z,
          [&](double a, double t) { return point(a, 2 * pi * t - .5 * pi); });
  if (rudder) {
    for (double side : {-1., 1.})
      for (double h : {.28, .43, .58})
        b.patch(h == .43 ? safety : porcelain, 24, 8, side * Y,
                [&](double u, double v) {
                  double station = h + .33 * u + .114 * (1. - .78 * u) * v;
                  return point(station, side * (2.66 - 2.37 * u)) +
                         .009 * side * Y;
                });
  }
  if (rudder || horizontal)
    return;
  for (double u : {.325, .47, .638, .791, .93}) {
    V base = point(u, pi);
    b.patch(silver, 24, 20, -Z, [&](double a, double t) {
      auto r = .21 * (.058 + sin(pi * a));
      return base + V(1.51 - 2.58 * a, r * cos(t * 2 * pi),
                      -.18 + r * sin(t * 2 * pi));
    });
  }
  for (double a : {.657, 2.19, 2.369})
    for (int k = 3; k < 22; k++)
      b.tube(edge, point(k / 22., a), point((k + 1) / 22., a), .012, 6);
  auto tip = point(1, 0);
  b.patch(lagoon, 16, 32, Y * s, [&](double u, double t) {
    return tip + V(-u * 1.288 - (1 - .592 * u) * .67 * (1 - cos(2 * pi * t)),
                   s * (.742 * sqrt(u) + .065 * sin(t * 2 * pi)), 2.39 * u);
  });
  b.tube(s > 0 ? red : Finish{{.018, .928, .132}, Surface::Green},
         tip - .183 * X, tip - .063 * X, .054, 12);
}
void nacelle(Tooling &b) {
  auto ring = [&](Finish f, double x0, double x1, double r0, double r1,
                  double curve) {
    b.patch(f, 72, 18, Y, [&](double a, double t) {
      double r = std::lerp(r0, r1, t) + curve * sin(pi * t);
      return V{std::lerp(x0, x1, t), r * cos(2 * pi * a), r * sin(2 * pi * a)};
    });
  };
  ring(lagoon, -1.694, .976, .979, 1.278, .105);
  ring(safety, .976, 1.024, 1.278, 1.277, .002);
  ring(porcelain, 1.024, 1.82, 1.277, 1.212, .021);
  ring(inox, 1.82, 2.051, 1.212, 1.103, .031);
  ring(edge, 2.051, 1.931, 1.103, .986, -.029);
  ring(fascia, 1.931, 1.331, .986, .998, 0.);
  ring(edge, -1.694, -2.097, .979, .888, 0.);
  b.tube(black, {-2.098, 0, 0}, {1.332, 0, 0}, .891, 48);
  ring(iron, -2.651, -2.082, .097, .557, 0.);
  rim(b, inox, {1.368, 0, 0}, X, .98, .024, 64);
  ring(inox, 1.406, 1.747, .251, .018, .033);
  b.beam(porcelain, {-1.34, 0, 1.08}, {1.686, 0, 1.045}, .577, .392);
  b.beam(porcelain, {.956, 0, 1.241}, {-2.147, 0, 1.741}, .421, .463);
}
void bogieSet(Tooling &b, double spread, double r) {
  b.tube(steel, {0, 0, -.91}, {0, 0, -3.58 + r}, .113, 20);
  b.tube(inox, {0, 0, -1.44}, {0, 0, -2.79}, .159, 24);
  b.tube(steel, {0, -spread, -3.58 + r}, {0, spread, -3.58 + r}, .139, 18);
  for (double s : {-1., 1.}) {
    b.tube(steel, {.12, .15 * s, -2.61}, {.747, .61 * s, -.995}, .067, 12);
    V p{0, s * spread, -3.58 + r};
    b.patch(tyre, 54, 28, Y * s, [&](double u, double v) {
      double rad = r * (.762 + .238 * cos(2 * pi * v));
      return p + V(rad * cos(2 * pi * u), .169 * sin(2 * pi * v),
                   rad * sin(2 * pi * u));
    });
    b.tube(inox, p - .062 * Y, p + .062 * Y, r * .56, 36);
    flange(b, p + .116 * s * Y, Y * s, r * .477, 9, edge);
    rim(b, inox, p + .111 * s * Y, Y, r * .524, .019, 36);
  }
}
void liner(Tooling &b) {
  b.box({{.056, .079, .137}, Surface::Fabric}, {0, 0, -.084},
        {25.91, 3.794, .168}, .039);
  for (double s : {-1., 1.}) {
    b.box(shell, {-.64, 1.86 * s, .457}, {23.91, .142, .928}, .067);
    b.box(steel, {-.62, s * .317, .003}, {23.83, .023, .005});
    b.box(shell, {-.62, s * 1.79, 1.751}, {23.84, .218, .148}, .058);
    for (int i = -2; i <= 2; i++) {
      auto c = V(15.729, i * .498, 1.129);
      b.box(black, c, {.041, .263, .135}, .012);
      for (double dy : {-.106, .106})
        for (double z : {-.047, .047})
          b.tube(edge, c + dy * Y + z * Z, c + dy * Y + z * Z - .024 * X, .006,
                 10);
    }
    for (int i = 0; i <= 5; i++) {
      auto p = V(15.893, (i - 2.5) * .465, .841);
      b.box(black, p, {.076, .021, .459}, .009);
      for (double z : {-.199, .199})
        b.tube(edge, p + z * Z, p + z * Z - .041 * X, .006, 8);
    }
    for (int i = -14; i < 13; i++) {
      auto x = (i + .5) * .886;
      b.patch(shell, 4, 30, -Z, [&](double u, double t) {
        return V{x + (u - .5) * .879, s * (.614 + 1.296 * t),
                 2.462 - .635 * sin(1.767 * t)};
      });
      b.box(steel, {x, s * .952, 2.165}, {.818, .022, .028}, .009);
      b.box(shell, {x, s * 1.307, 1.823}, {.878, .552, .043}, .015);
      for (double j : {-.167, .167}) {
        auto base = V(x + j, s * 1.16, 1.805);
        b.tube(edge, base, base - .016 * Z, .043, 12);
        b.tube(warm, base - .016 * Z, base - .021 * Z, .027, 12);
      }
      b.box(shell, {x, s * .36, 2.369}, {.88, .723, .178}, .046);
    }
    b.box(warm, {-.72, s * .706, 2.264}, {23.728, .063, .069}, .017);
    b.box(warm, {-.71, s * 1.748, 1.793}, {23.724, .043, .041});
    b.box(shell, {10.83, s * 1.111, 1.095}, {.156, 1.341, 2.208}, .04);
    b.box(shell, {13.19, s * 1.086, 1.052}, {.099, 1.292, 2.1}, .039);
  }
  for (double sign : {-1., 1.})
    for (int i = 0; i < 9; ++i) {
      V p{10.739 + .042 * cos(i * 2.903), sign * (.374 + .048 * i), 1.12};
      b.tube({{.058, .082, .14}, Surface::Fabric}, p - 1.084 * Z, p + 1.079 * Z,
             .047, 14);
    }
  b.box(shell, {-12.51, 0, 1.101}, {.182, 3.578, 2.229}, .039);
  b.box(fascia, {-12.39, 0, 1.006}, {.076, .872, 1.987}, .032);
  b.box(warm, {-12.325, 0, 2.122}, {.512, .335, .131}, .027);
}
void cockpit(Tooling &b) {
  for (double side : {-1., 1.}) {
    b.box(fascia, {15.322, 1.512 * side, .53}, {2.322, .48, 1.029}, .131);
    b.box(rubber, {15.217, 1.452 * side, 1.063}, {1.741, .341, .061}, .027);
    for (int k = 0; k < 11; k++) {
      auto p = V(14.63 + .117 * k, 1.396 * side, 1.1);
      b.tube(steel, p, p + .034 * Z, .025, 12);
      b.box(k % 3 ? edge : amber, p + .108 * side * Y, {.062, .053, .033},
            .008);
    }
    b.box(fascia, {15.63, side * .801, .359}, {.36, .987, .531}, .062);
    for (int i = 0; i < 6; i++)
      b.box(black, {15.409, side * .801, .215 + .061 * i}, {.086, .89, .029},
            .008);
    for (int i = 0; i < 11; i++)
      b.tube(inox, {15.863, side * (.051 + i * .104), .611},
             {15.835, side * (.051 + i * .104), .611}, .014, 12);
  }
  b.box(fascia, {15.24, 0, -.037}, {3.862, 3.363, .153}, .063);
  b.box(fascia, {16.48, 0, .562}, {1.127, 3.011, 1.123}, .235);
  b.box(rubber, {16.35, 0, 1.182}, {.925, 3.046, .148}, .066);
  b.box(fascia, {15.813, 0, 1.12}, {.142, 2.658, .178}, .025);
  for (int i = -2; i <= 2; i++) {
    auto c = V(15.729, i * .498, 1.129);
    b.box(black, c, {.041, .263, .135}, .012);
    for (double dy : {-.106, .106})
      for (double z : {-.047, .047})
        b.tube(edge, c + dy * Y + z * Z, c + dy * Y + z * Z - .024 * X, .006,
               10);
  }
  for (int i = 0; i <= 5; i++) {
    auto p = V(15.893, (i - 2.5) * .465, .841);
    b.box(black, p, {.076, .021, .459}, .009);
    for (double z : {-.199, .199})
      b.tube(edge, p + z * Z, p + z * Z - .041 * X, .006, 8);
  }
  for (int i = -14; i <= 14; i++) {
    if (std::abs(i % 6) == 0 || std::abs(i % 6) == 1 || std::abs(i % 6) == 5)
      continue;
    auto p = V(15.729, i * .083, 1.134);
    b.tube(black, p + .018 * X, p - .005 * X, .036, 20);
    b.tube(edge, p, p - .041 * X, i % 4 ? .021 : .029, 16);
    b.tube(i % 3 ? inox : amber, p - .042 * X, p - .048 * X, .014, 14);
    b.box(i % 5 ? black : warm, p - .007 * X - .059 * Z, {.047, .042, .023},
          .006);
  }
  for (double side : {-1., 1.}) {
    for (int j = 0; j < 6; ++j) {
      auto p = V(15.848, side * 1.241, .704 + j * .052);
      b.tube(rubber, p, p - .092 * X, .022, 16);
      b.box(j == 2 ? red : edge, p - .088 * X, {.036, .039, .039}, .009);
    }
    auto stem = V(15.509, .726 * side, .649);
    b.tube(fascia, stem - .57 * Z, stem, .046, 20);
    for (double s : {-1., 1.}) {
      auto p = stem + .147 * s * Y;
      b.bend(black, stem, p, p + .113 * Z, .032);
      b.tube(rubber, p + .107 * Z, p + .233 * Z, .04);
      b.tube(red, p + .231 * Z, p + .237 * Z, .021);
    }
    b.box(fascia, stem, {.097, .125, .112}, .018);
    b.box(steel, {15.329, side * .091, .431}, {.851, .153, .129}, .029);
    b.beam(inox, {15.293, .087 * side, .482}, {15.443, .087 * side, .685}, .04,
           .036);
    b.tube(black, {15.443, .027 * side, .685}, {15.443, .149 * side, .685},
           .049, 20);
    b.box(fascia, {15.39, side * .271, .48}, {.756, .172, .114}, .021);
    for (int i = 0; i < 7; ++i)
      for (int j = 0; j < 3; j++)
        b.box((i + j) % 8 ? edge : amber,
              {15.267 + .061 * i, side * (.219 + .047 * j), .553},
              {.048, .037, .031}, .007);
  }
}
} // namespace
void GlobalModels::aircraft() {
  Tooling b;
  fuselage(b);
  for (double s : {-1., 1.}) {
    aerofoil(b, s, false, false);
    aerofoil(b, s, false, true);
  }
  aerofoil(b, 1, true, false);
  // The swept window cutouts share the cylinder normal at the reveal.
  // Keep the liner in its own lighting group under the bin cove.
  for (auto &v : b.layers.at(Surface::Headliner).vertices) {
    v.metalRough = {0, 33};
    v.normal = -glm::normalize(Color(0, v.position.y, v.position.z - .692f));
    v.tangent = {1, 0, 0, 1};
    v.uv = {v.position.x, v.position.z};
  }
  jet = b.finish();
  for (auto &part : jet)
    if (part.material.blended()) {
      auto mesh = std::make_shared<Mesh>(*part.mesh);
      for (auto &v : mesh->vertices) {
        v.albedo = {.009, .024, .038};
        v.metalRough = {0, 10};
      }
      Material mat;
      mat.roughness = .14;
      mat.metallic = .217;
      visor.push_back({mesh, mat});
      windshield.push_back(part);
    }
  std::erase_if(jet, [](auto &p) { return p.material.blended(); });
  b.patch(porcelain, 6, 24, -Y, [&](double u, double v) {
    return barrel(11.38 + 1.24 * u, -.337 + 1.154 * v, -1);
  });
  door = b.finish();
  nacelle(b);
  fan = b.finish();
  for (int i = 0; i < 30; i++) {
    b.patch(edge, 17, 6, X, [&](double u, double v) {
      double angle = (i + .928 * v) * pi / 15 + u * u * .36,
             r = .163 + .806 * u;
      return V(1.451 + .118 * v - .139 * u, r * cos(angle), r * sin(angle));
    });
  }
  rotor = b.finish();
  for (double side : {-1., 1.}) {
    V p{-6.03, side * 17.932, .831};
    b.tube(lamp, p - .105 * X, p + .106 * X, .086, 16);
  }
  b.tube(red, {-.5, 0, 2.731}, {-.5, 0, 2.858}, .102, 16);
  strobe = b.finish();
  bogieSet(b, .261, .488);
  gear = b.finish();
  bogieSet(b, .211, .369);
  noseGear = b.finish();
  liner(b);
  cabin = b.finish();
  chair = coachSeat();
  b.box({{.019, .032, .057}, Surface::Fabric}, {-.411, 0, .549},
        {.082, .381, .178}, .034);
  b.box(safety, {-.432, .026, .612}, {.018, .194, .106}, .006);
  b.box(ivory, {-.448, .017, .586}, {.021, .169, .118}, .006);
  for (int k = 0; k < 9; ++k) {
    auto a = V(-.465, -.172 + k * .031, .491);
    b.tube(rubber, a, a + V(0, .071, .118), .003, 6);
    b.tube(rubber, a + .071 * Y, a + .118 * Z, .003, 6);
  }
  for (double y : {-.179, .179}) {
    b.tube(inox, {-.464, y, .506}, {-.464, y, .606}, .007);
    b.tube(steel, {-.465, y, .681}, {-.465, y, .709}, .011);
  }
  b.tube(black, {-.465, -.18, .602}, {-.465, .18, .602}, .012);
  for (auto &part : b.finish())
    chair.push_back(std::move(part));
  cockpit(b);
  flightDeck = b.finish();
}
} // namespace omg::industrial
