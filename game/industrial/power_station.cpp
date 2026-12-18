#include "game/industrial/fabrication.hpp"
namespace omg::industrial {
namespace {
using namespace shop;
using B = Tooling;
constexpr Finish casing{{.039, .268, .263}, Surface::Coat},
    blueSteel{{.137, .218, .265}, Surface::Enamel},
    ceramic{{.201, .043, .019}, Surface::Coat},
    siding{{.743, .736, .663}, Surface::Rib},
    concrete{{.48, .461, .427}, Surface::Concrete},
    copper{{.905, .514, .292}, Surface::Brushed},
    greenLamp{{.071, .95, .492}, Surface::Green};
void gantry(B &b, V p, double h) {
  for (double s : {-1., 1.}) {
    for (double t : {-1., 1.}) {
      auto a = p + V(.46 * s, .46 * t, 0);
      b.beam(steel, a, a + h * Z, .112, .117);
      for (int i = 0; i < 7; i++) {
        V o = a + Z * (h * i / 7.);
        b.beam(silver, o, o + Z * (h / 7.) - (s == t ? X * s : Y * t) * .92,
               .069, .056);
        b.box(edge, o, {.162, .159, .207}, .008);
      }
    }
  }
  b.box(concrete, p + .257 * Z, {1.48, 1.48, .514}, .05);
  b.box(steel, p + .55 * Z, {1.272, 1.272, .079});
}
void bushing(B &b, V p, double r, int fins) {
  b.tube(ceramic, p, p + Z * r * (.48 * fins + .56), r * .571, 24);
  for (int i = 0; i < fins; i++) {
    V q = p + Z * r * (.49 + i * .48);
    b.patch(ceramic, 32, 5, -X, [&](double u, double v) {
      return q + radial(Z, 2 * pi * u) * r * (.492 + .54 * sin(pi * v)) +
             Z * r * .267 * v;
    });
  }
  flange(b, p + .065 * Z, Z, r * 1.188, 8);
  V head = p + Z * r * (.48 * fins + .53);
  b.tube(inox, head - .03 * Z, head + .094 * Z, r * .609, 18);
}
void coolerFan(B &b, V o, double r) {
  b.tube(black, o, o + .085 * Y, r, 48);
  rim(b, steel, o, Y, r, .036);
  for (int i = 0; i < 7; i++)
    b.patch(silver, 12, 8, -Y, [&](double u, double v) {
      auto dir = radial(Y, pi * 2 * i / 7 + .48 * u + .29 * v);
      return o + .964 * r * dir * (.121 + .879 * v) - Y * (.021 + .067 * u);
    });
  b.tube(edge, o - .109 * Y, o, r * .237, 24);
  for (int i = 1; i <= 8; i++)
    rim(b, steel, o - .12 * Y, Y, r * i / 8, .008, 36);
  for (int i = 0; i < 10; i++)
    b.tube(steel, o - .132 * Y, o - .132 * Y + r * radial(Y, i * pi / 5), .009,
           6);
}
void transformer(B &b, V p) {
  b.box(concrete, p + .223 * Z, {5.19, 3.912, .446}, .048);
  b.box(blueSteel, p + 1.913 * Z, {4.237, 2.593, 2.938}, .078);
  for (double z : {.527, 3.32}) {
    b.box(edge, p + z * Z, {4.44, 2.816, .134}, .021);
    for (int j = -9; j <= 9; j++) {
      V q = p + V(.222 * j, -1.342, z);
      b.tube(inox, q, q + .124 * Z, .049, 6);
    }
  }
  for (double s : {-1., 1.}) {
    for (int j = 0; j < 24; j++)
      b.box(blueSteel, p + V(s * (.31 + .073 * j), -1.536, 1.864),
            {.036, .607, 2.11}, .006);
    for (double z : {.847, 1.86, 2.864})
      b.box(steel, p + V(s * 1.165, -1.845, z), {1.859, .064, .067});
    for (int j = 0; j < 3; j++)
      coolerFan(b, p + V(s * 1.655, -1.944, 1.188 + j * .677), .327);
    for (int j = 0; j < 20; j++)
      b.box(blueSteel, p + V(s * 2.237, -.88 + .099 * j, 1.928),
            {.446, .045, 2.109}, .009);
    V a = p + V(s * 1.386, .783, 3.34);
    b.tube(steel, a, a + Z * 1.287, .121, 18);
    b.box(edge, a + .78 * Z, {.117, .993, .123});
  }
  V tank = p + V(0, .832, 4.82);
  b.tube(steel, tank - 2.03 * X, tank + 2.03 * X, .456, 48);
  for (double x : {-1.97, -1.37, 1.37, 1.97})
    rim(b, inox, tank + x * X, X, .454, .033);
  for (int i = -1; i <= 1; i++) {
    V q = p + V(i * 1.37, -.63, 3.39);
    bushing(b, q, .233, 14);
    auto end = q + 1.767 * Z;
    hose(b, copper, end, end + 1.17 * Z, end + Y * 4.12 + Z * 1.24, .042);
    V terminal = end + Y * 4.12 + Z * 1.24;
    b.tube(copper, terminal, terminal + Z * 3.21, .039);
    for (double sign : {-.123, .123})
      b.tube(inox, q + X * sign, q + X * sign - .67 * Y, .04);
  }
  b.box(steel, p + V(0, -1.477, 1.873), {.544, .411, .826}, .036);
  b.panel(sheet(Surface::Warning), p + V(0, -1.689, 1.974), .519 * X, .117 * Z);
  for (int j = -1; j <= 1; j++) {
    auto a = p + V(.143 * j, -1.537, .412);
    b.tube(steel, a, a + 1.11 * Z, .038);
  }
}
void yard(B &b) {
  for (double x : {4., 16.}) {
    gantry(b, {x, 19.79, 0}, 9.69);
    for (double y : {-.42, .42})
      b.beam(steel, {x, 19.79 + y, 9.61}, {x, 19.79 - y, 10.691}, .096, .086);
  }
  for (double y : {19.37, 20.21})
    for (double z : {9.62, 10.58})
      b.box(steel, {10, y, z}, {13, .119, .112});
  for (int i = 0; i < 13; i++)
    for (double y : {19.37, 20.21})
      b.beam(silver, {3.5 + i, y, 9.63}, {4.5 + i, y, 10.57}, .074, .061);
  for (double x : {7., 13.}) {
    transformer(b, {x, 16.3, 0});
    for (double dx : {-1.37, 0., 1.37}) {
      auto p = V{x + dx, 19.79, 9.61};
      for (int j = 0; j < 7; j++)
        b.tube(teal, p - .082 * j * Z, p - (.082 * j + .034) * Z, .126, 18);
      hose(b, black, p, p + V(0, 7, -1.7), p + V(0, 15.09, 5.7), .027);
    }
  }
  for (double x : {4., 10., 16.})
    gantry(b, {x, 34.88, 0}, 15.31);
  b.box(steel, {10, 34.88, 15.33}, {15.2, .523, .431});
  for (double y : {12.45, 22.31}) {
    for (int i = 0; i < 9; i++)
      b.tube(steel, {2.43 + i * 1.9, y, 0}, {2.43 + i * 1.9, y, 1.316}, .044,
             12);
    for (double z : {.08, 1.217})
      b.tube(steel, {2.43, y, z}, {17.63, y, z}, .033);
    b.patch(sheet(Surface::Wire), 1, 1, -Y,
            [&](double u, double v) {
              return V{2.43 + 15.2 * u, y, .11 + 1.08 * v};
            },
            {95, 7});
  }
  for (int i = 0; i < 3; i++) {
    double x = 4.67 + 2.76 * i;
    b.box(blueSteel, {x, 27, 2.06}, {2.753, 3.877, 4.12}, .064);
    for (int j = 0; j < 15; j++)
      b.box(steel, {x, 25, .177 + .099 * j}, {2.58, .175, .042});
    coolerFan(b, {x, 24.972, 2.9}, 1.088);
    b.tube(edge, {x, 27, 4.08}, {x, 27, 4.82}, 1.209, 48);
    rim(b, silver, {x, 27, 4.8}, Z, 1.214, .064);
  }
  // Cantilevered PV modules over the service bays.
  for (int i = 0; i < 4; i++) {
    V p{13.98, 26.37 + i * 2.26, 0};
    b.box(steel, p + Z * 1.986, {.159, .173, 3.972});
    b.beam(steel, p + 3.113 * Z, p + V(2.3, 0, 3.417), .149, .099);
    auto u = normalize(V{1, 0, -.234}), n = cross(u, Y);
    V roof = p + 4.021 * Z;
    b.box(silver, roof, {6.133, 2.21, .134}, 0, {u, Y, n});
    for (int j = -7; j < 8; j++)
      for (int k = -2; k <= 2; k++)
        b.panel({{.036, .089, .213}, Surface::Coat},
                roof + .071 * n + .404 * j * u + .428 * k * Y, .389 * u,
                .416 * Y);
  }
}
void skyline(B &b) {
  V tower{10, 44, 0};
  auto radius = [](double v) { return 4.46 + 3.96 * pow(v - .76, 2); };
  b.patch(concrete, 112, 48, -X,
          [&](double u, double v) {
            return tower + radial(Z, 2 * pi * u) * radius(v) +
                   Z * (1.9 + 28.6 * v);
          },
          {26, 18});
  for (int i = 0; i < 44; i++) {
    V ray = radial(Z, i * pi / 22);
    V p = tower + ray * radius(0);
    for (double s : {-.5, .5})
      b.beam(concrete, p + s * cross(ray, Z), p + Z * 1.963, .189, .217);
  }
  for (double v : {0., .981, 1.})
    rim(b, concrete, tower + Z * (1.9 + 28.6 * v), Z, radius(v), .148, 96);
  for (int i = 0; i < 2; i++) {
    V stack = i ? V{-4.45, 49.71, 0} : V{2.87, 31.35, 0};
    double h = i ? 36. : 27.;
    b.tube(silver, stack, stack + Z * h, 1.153, 72);
    for (int j = 0; j < 19; j++)
      rim(b, steel, stack + Z * (.53 + j * h / 19), Z, 1.154, .026, 48);
    for (double z : {12., h - 1.75}) {
      b.tube(edge, stack + Z * z, stack + Z * (z + .115), 1.64, 56);
      for (int j = 0; j < 15; j++) {
        V t = stack + Z * z + 1.557 * radial(Z, 2 * pi * j / 15);
        b.tube(safety, t, t + .991 * Z, .024);
      }
      for (double dz : {.54, .98})
        rim(b, safety, stack + Z * (z + dz), Z, 1.557, .035, 56);
    }
    b.tube(black, stack + h * Z, stack + (h + .164) * Z, 1.188, 60);
    for (int j = 0; j < 6; j++)
      b.tube(red, stack + h * Z + 1.155 * radial(Z, j * pi / 3),
             stack + (h + .238) * Z + 1.155 * radial(Z, j * pi / 3), .064);
    for (double z : {6., 8.7, 10.46}) {
      V normal = i ? Y : X;
      V penetration = stack + z * Z - (i ? 2.71 : 1.87) * normal;
      b.tube(inox, stack + z * Z, penetration, .423, 36);
      flange(b, penetration + .169 * normal, normal, .527, 14, edge);
    }
  }
}
void building(B &b) {
  // Paving is measured in metres. Grounding follows the footprint and
  // suspension contacts, leaving painted lane geometry independent.
  Finish paving{{.368, .389, .405}, Surface::Epoxy};
  b.patch(paving, 197, 133, Z,
          [](double u, double v) { return V{79 * (u - .5), 53 * v, -.001}; },
          {21, 14});
  for (auto &vertex : b.layers[Surface::Epoxy].vertices) {
    auto p = Point(vertex.position);
    double x = abs(p.x - 25);
    double ao = .86 * (1. - glm::smoothstep(.69, 1.95, x)) *
                glm::smoothstep(11.9, 14., p.y) *
                (1. - glm::smoothstep(27., 30., p.y));
    for (double axle : {1.4, 4.485, 5.741, 12.54, 13.721, 14.91})
      ao = std::max(
          ao, .997 * (1. - glm::smoothstep(.251, .738,
                                           hypot(x - 1.069, p.y - 13 - axle))));
    for (double pad : {7., 13.}) {
      auto offset = glm::abs(p - Point(pad, 16.3)) - Point(2.59, 1.95);
      ao = std::max(ao,
                    .81 * (1. - glm::smoothstep(-.15, .77,
                                                std::max(offset.x, offset.y))));
    }
    for (double y : {13., 14.981, 16.962}) {
      auto dist = glm::abs(p - Point(31.547, y));
      ao = std::max(ao, .862 * (1 - glm::smoothstep(.93, 1.54, dist.x)) *
                            (1 - glm::smoothstep(.13, .93, dist.y)));
    }
    vertex.albedo *= float(1. - ao);
  }
  for (int j = 0; j < 14; j++) {
    auto pole = V{-36 + 5.5 * j, 52.34, 0};
    b.box(concrete, pole + .19 * Z, {.511, .511, .38}, .043);
    b.tube(steel, pole, pole + Z * 2.842, .066, 16);
    if (j < 13)
      b.panel(sheet(Surface::Wire), pole + 2.75 * X + 1.49 * Z, 5.46 * X,
              2.641 * Z);
  }
  for (double x : {21.68, 28.31})
    b.box(ivory, {x, 18, .008}, {.123, 21, .013});
  for (int i = 0; i < 9; i++)
    b.beam(gold, {18.85, 11.94 + i * .71, .012}, {20.31, 12.65 + i * .71, .012},
           .248, .013);
  for (double x : {-3., .571, 18., 35.}) {
    for (int i = 0; i < 6; i++)
      b.box(gold, {x, i * 3. + 1.55, .004}, {.121, 1.89, .009});
  }
  b.box({{.384, .42, .426}, Surface::Epoxy}, {-11, 33., -.08},
        {24, 28.4, .177});
  for (double x : {-9.61, -4.31})
    b.box(gold, {x, 25.91, .016}, {.094, 13.93, .009});
  b.box({{.081, .248, .212}, Surface::Epoxy}, {-7, 26, .015}, {4.94, 14, .008});
  // Paired chases bring the heat recovery headers through the service bay.
  for (double x : {-2.91, -1.68}) {
    b.tube(inox, {x, 17.82, .217}, {x, 17.82, 8.44}, .298, 36);
    hose(b, inox, {x, 17.82, 8.44}, {x, 17.82, 9.71}, {x, 19.1, 9.71}, .298);
    b.tube(inox, {x, 19.1, 9.71}, {x, 29.6, 9.71}, .298, 36);
    for (double z : {.33, 1.47, 3.144, 6.44, 8.19})
      flange(b, {x, 17.82, z}, Z, .363, 10);
    for (int i = 0; i < 20; i++)
      rim(b, steel, {x, 17.82, .42 + .389 * i}, Z, .3, .016);
  }
  b.box(blueSteel, {-2.32, 17.74, 4.88}, {3.107, 2.094, .184});
  rail(b, {-3.856, 16.775, 4.966}, {-.773, 16.775, 4.966}, 1.031);
  ladder(b, {-.883, 17.017, 0}, .52, 6.073);
  for (double x : {-3.632, -.944}) {
    b.beam(steel, {x, 18.76, 3.135}, {x, 16.742, 4.818}, .134, .142);
    b.tube(gold, {x, 16.226, 0}, {x, 16.226, 1.163}, .105, 20);
  }
  for (auto [x, w] : {std::pair{-16.5, 13.}, {-1.5, 5.}}) {
    b.box(concrete, {x, 19, 1.01}, {w, .33, 2.02});
    b.box(siding, {x, 19, 4.75}, {w, .292, 5.48});
    for (double z : {.41, 1.915, 7.49})
      b.box(steel, {x, 18.79, z}, {w, .167, .088});
    for (double dx : {-.32, .32}) {
      V l{x + dx * w, 18.62, 5.3};
      b.box(navy, l, {.69, .51, .249}, .048);
      b.box(lamp, l - .126 * Z, {.619, .382, .032});
    }
  }
  b.box(siding, {-7, 19, 6.941}, {6, .31, 1.1});
  b.box(blueSteel, {-7, 18.658, 6.885}, {7.39, .419, 1.088}, .035);
  b.box(blueSteel, {-11, 19, 11.43}, {24.4, .486, 1.746});
  b.box(silver, {-11, 18.914, 12.25}, {24.81, .821, .237}, .032);
  for (int i = 0; i < 16; i++) {
    double x = -22.25 + 1.5 * i;
    b.panel(glass, {x, 19, 9.023}, 1.481 * X, 3.043 * Z);
    b.box(blueSteel, {x - .75, 18.926, 9.02}, {.102, .251, 3.05});
  }
  for (double x : {-23., 1.}) {
    b.box(siding, {x, 33, 5.758}, {.244, 28, 11.52});
    for (int i = 0; i <= 7; i++) {
      V p{x, 19 + i * 4., 0};
      b.box(blueSteel, p + 5.8 * Z, {.616, .148, 11.6});
      for (double t : {-.14, .14})
        b.box(steel, p + V(0, t, 5.8), {.723, .074, 11.6});
      b.box(concrete, p + .43 * Z, {.849, .877, .86}, .053);
    }
  }
  for (double x : {-10.115, -3.885}) {
    b.box(navy, {x, 18.908, 3.214}, {.243, .433, 6.428});
    b.tube(inox, {x, 18.551, 0}, {x, 18.551, 6.38}, .063);
    b.tube(gold, {x, 18.261, 0}, {x, 18.261, 1.429}, .107, 20);
  }
  b.box(siding, {-11, 47, 6}, {24, .239, 12});
  b.box(siding, {-11, 33, 11.912}, {24.46, 28.7, .224});
  for (int i = 0; i < 7; i++) {
    double y = 20.98 + i * 4;
    for (double z : {10.6, 11.75})
      b.box(navy, {-11, y, z}, {24, .156, .164});
    for (int j = 0; j < 18; j++)
      b.beam(steel, {-23 + j * 1.332, y, 10.6}, {-21.668 + j * 1.332, y, 11.75},
             .081, .076);
    for (double x : {-20., -11., -5.}) {
      b.box(navy, {x, y, 10.4}, {.421, 3.52, .23}, .039);
      b.box(lamp, {x, y, 10.277}, {.334, 3.462, .046});
    }
  }
  for (double x : {-22.4, .4})
    b.box(blueSteel, {x, 33, 8.559}, {.716, 28, .386});
  for (double y : {30., 31.42}) {
    b.box(gold, {-11, y, 9.13}, {23.73, .844, .797}, .064);
    rail(b, {-22.7, y, 9.54}, {.7, y, 9.54}, .984);
    for (int i = 0; i < 24; i++)
      b.box(safety, {-22.5 + i, y - .433, 9.12}, {.074, .072, .748});
  }
  b.box(edge, {-16.1, 30.72, 8.59}, {2.152, 2.529, .497}, .071);
  for (double x : {-16.25, -15.95})
    b.tube(black, {x, 30.72, 8.54}, {x, 30.72, 6.74}, .029);
  b.box(gold, {-16.1, 30.72, 6.63}, {.59, .31, .41}, .07);
  rim(b, edge, {-16.1, 30.72, 6.29}, Y, .174, .046);
  for (int i = 0; i < 7; i++) {
    double x = -21.92 + i * 1.623;
    b.box(edge, {x, 18.756, 3.096}, {1.53, .074, 2.22});
    for (int j = 0; j < 15; j++)
      b.box(silver, {x, 18.665, 2.063 + j * .145}, {1.458, .135, .056});
  }
}
void turbineUnit(B &b, V o, double r) {
  // Split cast housing swept on the shaft. Recessed stages terminate in
  // bolted rims rather than a capped cylinder.
  V p = o + Z * 2.383;
  b.box(concrete, o + .54 * Z, {5.117, 5.712, 1.07}, .084);
  b.box(blueSteel, o + 1.168 * Z, {4.921, 5.773, .207}, .051);
  auto profile = [&](double t) {
    return r * (.655 + .366 * pow(sin(pi * t), .42) + .068 * sin(2 * pi * t));
  };
  b.patch(casing, 80, 54, -X,
          [&](double u, double v) {
            double a = 2 * pi * u;
            return p +
                   V{cos(a) * profile(v), 5.36 * (v - .5), sin(a) * profile(v)};
          },
          {8, 5});
  for (int j = 1; j < 6; j++) {
    double t = j / 6.;
    rim(b, casing, p + Y * (5.36 * (t - .5)), Y, profile(t), .085, 64);
  }
  b.tube(edge, p - 3.212 * Y, p + 3.212 * Y, .51, 48);
  for (double s : {-1., 1.}) {
    auto q = p + s * Y * 2.648;
    flange(b, q, Y * s, r * .843, 22, blueSteel);
    b.tube(inox, q + s * .06 * Y, q + s * .344 * Y, .639, 48);
    for (int j = 0; j < 28; j++) {
      double t = (j + .5) / 28, rad = profile(t);
      V stud = p + V{s * (rad + .115), 5.36 * (t - .5), 0};
      b.box(casing, stud - .221 * s * X, {.717, .201, .156}, .016);
      b.tube(inox, stud - .197 * Z, stud + .189 * Z, .048, 12);
      for (double z : {-.137, .087})
        b.tube(edge, stud + z * Z, stud + (z + .064) * Z, .084, 6);
    }
  }
  for (int i = 0; i < 2; i++) {
    V a = p + V{.692, -1.432 + i * 2.221, r * .695};
    V bend = a + Z * .978;
    b.tube(inox, a - Z * .49, bend, .283, 40);
    hose(b, inox, bend, bend + Z * .587, bend + Z * .587 + X * .71, .283);
    V turn = bend + Z * .587 + X * 1.713;
    b.tube(inox, bend + Z * .587 + X * .71, turn, .283, 40);
    hose(b, inox, turn, turn + X * .611, turn + X * .611 - Z * .656, .283);
    V end = turn + X * .611 - Z * .656;
    b.tube(inox, end, {end.x, end.y, .524}, .283, 40);
    for (double z : {.723, 1.496, 3.381})
      flange(b, {end.x, end.y, z}, Z, .353, 10);
    for (double z = 1.8; z < end.z; z += .49)
      rim(b, steel, {end.x, end.y, z}, Z, .287, .014, 32);
  }
  V header = p + V{2.544, -2.49, -.489};
  b.tube(inox, header, header + 4.979 * Y, .067, 20);
  for (int i = 0; i < 2; i++) {
    V d = header + i * .446 * Y;
    b.tube(inox, d, d + 1.358 * Z, .039, 16);
    dial(b, d + Z * 1.343 - Y * .084, .197, .48 + i * .264);
    valve(b, d + .414 * Z - .191 * Y, .183);
  }
  b.box(edge, o + V(3.37, 0, .464), {1.062, 5.59, .156});
  for (int j = 0; j < 57; j++)
    b.box(steel, o + V(3.37, -2.71 + .097 * j, .552), {1.052, .046, .041});
  rail(b, o + V(3.83, -2.689, .553), o + V(3.83, 2.689, .553), 1.104);
  for (double t : {-2.21, 0., 2.21})
    b.box(steel, o + V(3.537, t, .231), {.123, .135, .462});
}
void train(B &b) {
  for (int i = 0; i < 3; i++)
    turbineUnit(b, {-14.31, 26.34 + 6.21 * i, .01}, 2.036 - i * .234);
  for (int i = 0; i < 4; i++) {
    auto p = V{-10.94, 23.533 - .34 * i, .415 - .126 * i};
    b.box(steel, p, {1.067, .339, .071}, .011);
    for (double s : {-1., 1.})
      b.tube(gold, p + .484 * s * X, p + .484 * s * X + Z, .026);
  }
  for (double x : {-11.424, -10.456})
    b.beam(gold, {x, 22.51, 1.04}, {x, 23.56, 1.441}, .061, .061);
  auto end = V{-14.31, 23.14, 2.39};
  flange(b, end, -Y, .764, 16);
  b.tube(casing, end, end - .391 * Y, .534, 48);
  rim(b, steel, end - .393 * Y, Y, .428, .058);
  b.box(blueSteel, {-14.31, 22.92, 1.071}, {1.469, .989, 2.112}, .108);
  for (int i = 0; i < 4; i++) {
    double z = 1.411 + i * .939;
    b.tube(inox, {-21.138, 19.31, z}, {-21.138, 46.79, z}, .234, 32);
    for (int j = 0; j < 10; j++)
      rim(b, steel, {-21.138, 20.31 + 2.66 * j, z}, Y, .235, .036, 32);
  }
}
void pumpUnit(B &b) {
  V base{-2.46, 28, .04};
  b.box(concrete, base + .168 * Z, {3.4, 5.02, .387}, .052);
  b.box(edge, base + .412 * Z, {3.19, 4.932, .158}, .036);
  V p = base + 1.374 * Z;
  for (double x : {-.61, .61})
    b.box(blueSteel, p + V(x, 0, -.691), {.238, 4.34, .409}, .029);
  b.tube(blueSteel, p + .226 * Y, p + 2.162 * Y, .721, 56);
  for (int j = 0; j < 42; j++) {
    V d = radial(Y, j * pi / 21);
    b.beam(teal, p + .72 * d + .328 * Y, p + .72 * d + 2.01 * Y, .075, .088);
  }
  b.tube(inox, p - .721 * Y, p + .273 * Y, .254, 32);
  for (double t : {-.614, .25, 2.014})
    flange(b, p + t * Y, Y, .757, 18, casing);
  V q = p - 1.28 * Y;
  b.tube(casing, q - .56 * Y, q + .518 * Y, .896, 64);
  rim(b, casing, q, Y, .839, .164, 64);
  flange(b, q - .55 * Y, -Y, .919, 24, blueSteel);
  b.tube(inox, q - .44 * Y, q - 2.429 * Y, .293, 40);
  V bend = q - 2.429 * Y;
  hose(b, inox, bend, bend - .526 * Y, bend - .526 * Y - Z * .552, .293);
  b.tube(inox, bend - Y * .526 - Z * .552, bend - Y * .526 - Z * 1.43, .293,
         32);
  b.tube(inox, q + .832 * Z, q + 2.108 * Z, .213, 32);
  hose(b, inox, q + 2.108 * Z, q + 2.652 * Z, q + 2.652 * Z + .541 * X, .213);
  b.tube(inox, q + 2.652 * Z + .54 * X, q + 2.652 * Z + 3.58 * X, .213, 32);
  flange(b, q + 1.341 * Z, Z, .314, 12);
  for (double y : {-.51, .186}) {
    auto v = q + V(-1.02, y, 0);
    b.tube(inox, v, v + 1.081 * Z, .051, 16);
    b.tube(inox, v, v + .731 * X, .066, 16);
    // Turn the instrument faces toward the operator in the west aisle.
    B instruments;
    valve(instruments, -.15 * Y + .287 * Z, .218);
    dial(instruments, 1.079 * Z - .124 * Y, .211, .626 + y * .373);
    auto rotate = [](auto d) { return glm::vec3(d.y, -d.x, d.z); };
    for (auto &[kind, m] : instruments.layers) {
      auto &dst = b.layers[kind];
      auto start = unsigned(dst.vertices.size());
      for (auto vertex : m.vertices) {
        vertex.position = glm::vec3(v) + rotate(vertex.position);
        vertex.normal = rotate(vertex.normal);
        vertex.tangent = {rotate(vertex.tangent), vertex.tangent.w};
        dst.vertices.push_back(vertex);
      }
      for (auto i : m.indices)
        dst.indices.push_back(start + i);
    }
  }
  V console = base + V(-1.14, 1.14, 0);
  b.box(edge, console + Z * .843, {.179, .187, 1.39});
  b.box(navy, console + Z * 1.866, {.262, 1.186, 1.083}, .069);
  b.panel(sheet(Surface::Trend), console + Z * 1.989 - .135 * X, -Y * 1.034,
          Z * .593);
  for (int i = -2; i <= 2; i++) {
    V a = console + V(-.116, i * .182, 1.512);
    b.tube(i == 2 ? red : steel, a, a - .091 * X, .067, 24);
  }
  for (double y : {-.51, .186}) {
    V pipe = q + V(-1.02, y, .608);
    b.tube(edge, pipe - .017 * Z, pipe + .064 * Z, .086, 16);
    b.tube(inox, pipe + .066 * Z, pipe + .136 * Z, .101, 6);
  }
  // Terminate both flexible leads in compression glands on the junction box.
  V junction = console + V(.018, .096, .873);
  b.box(edge, junction, {.252, .499, .317}, .031);
  V cover = junction - .129 * X;
  b.box(blueSteel, cover, {.036, .479, .293}, .014);
  for (double dy : {-.192, .192})
    for (double dz : {-.106, .106}) {
      V fastener = cover + V(-.016, dy, dz);
      b.tube(inox, fastener, fastener - .021 * X, .016, 6);
    }
  for (int i = 0; i < 2; ++i) {
    V lug = junction + V(0, .228, .065 - .13 * i);
    b.tube(inox, lug, lug + .084 * Y, .051, 6);
    b.tube(black, lug + .073 * Y, lug + .121 * Y, .038, 16);
    hose(b, black, lug + .103 * Y, lug + .316 * Y,
         p + V(-.592, 1.753, .263 * i), .026, true);
  }
  b.tube(steel, console + Z * 2.384, console + Z * 2.687, .043);
}
void screens(B &b, Surface state) {
  for (double x : {-7.841, -3.011})
    for (int j = -1; j <= 1; j++) {
      V q{x + 1.251 * j, 41.421, 1.553};
      b.panel(sheet(j == 0   ? state
                    : j == 1 ? Surface::Trend
                             : Surface::GeneratorPanel),
              q - .055 * Y, 1.123 * X, .692 * Z);
    }
  for (int i = -1; i <= 1; i++) {
    double a = .266 * i;
    V across{cos(a), -sin(a), 0}, n = cross(across, Z);
    V p{-4.763 + 12.61 * sin(a), 32.84 + 12.61 * cos(a), 2.817};
    b.box(navy, p, {3.344, .182, 2.283}, .021, {across, -n, Z});
    if (i == 0)
      b.panel(sheet(state), p + n * .1, 3.279 * across, 2.204 * Z);
    else
      for (int j = -1; j <= 1; j += 2)
        for (int k = -1; k <= 1; k += 2) {
          Surface kind = k > 0
                             ? (i == j ? Surface::Trend : Surface::DispatchLoad)
                         : j > 0 ? state
                                 : Surface::GeneratorPanel;
          b.panel(sheet(kind),
                  p + across * (.837 * j) + Z * (.555 * k) + n * .099,
                  1.615 * across, 1.07 * Z);
        }
  }
}
void control(B &b) {
  b.box({{.27, .302, .347}, Surface::Tile}, {-4.65, 40.41, .02},
        {10.91, 12.831, .021});
  for (int j = 0; j < 6; j++) {
    V p{.48, 35.082 + 2.074 * j, 2.421};
    b.box({{.284, .337, .373}, Surface::Enamel}, p, {.119, 2.063, 4.787}, .02);
    b.box(edge, p - 2.266 * Z, {.178, 2.067, .132});
    b.box(steel, p + 1.23 * Z, {.173, 2.067, .069});
  }
  b.box(steel, {-4.59, 40.474, 4.978}, {11.12, 12.921, .211});
  for (int i = 0; i < 13; i++) {
    b.box(ivory, {-4.69, 34.57 + .987 * i, 4.773}, {10.63, .812, .192}, .019);
    if (i % 2 == 0)
      for (double x : {-7.36, -2.13})
        b.box(lamp, {x, 34.57 + .987 * i, 4.662}, {3.949, .146, .064});
  }
  for (int i = 0; i < 7; i++) {
    b.panel(glass, {-10, 34.92 + 1.828 * i, 2.421}, 1.812 * Y, 4.799 * Z);
    b.box(steel, {-10, 34.008 + 1.828 * i, 2.421}, {.12, .094, 4.801});
  }
  for (auto [x, w] : {std::pair{-8.83, 2.34}, {-1.62, 5.23}}) {
    b.box(blueSteel, {x, 34, 1.271}, {w, .178, 2.542});
  }
  b.box(blueSteel, {-4.5, 34, 3.719}, {11, .21, 2.493});
  b.box(edge, {-4.571, 46.57, 2.33}, {10.997, .728, 4.652});
  for (int j = 0; j < 49; j++)
    b.box(wood, {-9.91 + .22 * j, 46.122, 2.34}, {.14, .202, 4.611});
  b.box(lamp, {-4.58, 45.912, 4.265}, {10.806, .046, .046});
  for (double x : {-7.841, -3.011}) {
    V p{x, 41.28, .03};
    b.box(navy, p + V(0, .307, .44), {3.926, .349, .815}, .061);
    for (double side : {-1., 1.}) {
      auto foot = p + side * 1.628 * X;
      b.box(edge, foot + .101 * Z, {.626, .879, .177}, .032);
      b.box(ivory, foot + .51 * Z, {.722, 1.042, .781}, .049);
      for (int level = 0; level < 3; level++) {
        auto drawer = foot + V(0, -.526, .284 + .206 * level);
        b.box(steel, drawer, {.601, .032, .191}, .009);
        b.box(inox, drawer - Y * .035, {.236, .037, .032}, .011);
      }
    }
    for (int i = 0; i < 7; i++) {
      auto key = p + V(-1.85 + .096 * i, -.45, 1.013);
      b.tube(i < 3    ? greenLamp
             : i == 6 ? red
                      : gold,
             key, key + .048 * Z, .034, 16);
    }
    b.box(navy, p + .93 * Z, {4.242, 1.256, .141}, .051);
    for (int j = -1; j <= 1; j++) {
      V q = p + V(j * 1.251, .141, 1.523);
      b.box(steel, q + .114 * Y - .252 * Z, {.119, .135, .561});
      b.box(edge, q + V(0, .107, -.504), {.468, .267, .049}, .017);
      b.box(black, q, {1.193, .101, .764}, .033);

      b.box(black, q + V(0, -.532, -.496), {.734, .27, .051}, .014);
      for (int k = -4; k <= 4; k++)
        b.box(steel, q + V(k * .073, -.572, -.469), {.047, .076, .013});
    }
    V seat = p - 1.325 * Y;
    for (int j = 0; j < 5; j++) {
      auto end = seat + .389 * radial(Z, j * 2 * pi / 5);
      b.beam(edge, seat + .21 * Z, end + .123 * Z, .069, .059);
      b.tube(black, end + .089 * Z - .037 * X, end + .089 * Z + .037 * X, .074,
             16);
    }
    b.tube(inox, seat + .173 * Z, seat + .521 * Z, .053);
    b.box(navy, seat + .589 * Z, {.746, .719, .176}, .083);
    // A wrapped textile back with a split lumbar spine and sliding headrest.
    auto back = [&](double u, double v) {
      double side = u * 2 - 1;
      return seat +
             V{side * (.29 + .047 * sin(pi * v)),
               -.352 - .1 * v + .124 * side * side + .069 * sin(2 * pi * v),
               .646 + .76 * v - .041 * side * side};
    };
    b.patch({{.049, .072, .084}, Surface::Fabric}, 26, 18, -Y, back);
    b.patch(charcoal, 26, 18, Y,
            [&](double u, double v) { return back(u, v) + .033 * Y; });
    for (double side : {0., 1.}) {
      for (int j = 0; j < 14; j++) {
        b.tube(navy, back(side, j / 14.), back(side, (j + 1) / 14.), .026);
        b.tube(navy, back(j / 14., side), back((j + 1) / 14., side), .026);
      }
      b.beam(black, seat + V(.068 * (side * 2 - 1), -.32, .55),
             seat + V(.131 * (side * 2 - 1), -.457, 1.413), .044, .053);
    }
    b.box(edge, seat + V(0, -.495, 1.34), {.351, .075, .071}, .022);
    b.box(black, seat + V(0, -.458, 1.474), {.064, .103, .206}, .019);
    b.box(charcoal, seat + V(0, -.43, 1.572), {.445, .131, .189}, .061);
    for (double s : {-.372, .372}) {
      b.box(edge, seat + s * X + .766 * Z, {.063, .073, .339}, .024);
      b.box(black, seat + s * X + .937 * Z, {.082, .416, .056}, .024);
    }
  }
}
} // namespace
void Models::powerStation() {
  B b;
  building(b);
  skyline(b);
  stationShell = b.finish();
  stationShell.push_back(
      placard(U"G01   COMBINED CYCLE", {-7, 18.433, 6.897}, 7.16 * X, .882));
  yard(b);
  switchyard = b.finish();
  train(b);
  turbine = b.finish();
  pumpUnit(b);
  pump = b.finish();
  control(b);
  controlRoom = b.finish();
  controlRoom.push_back(
      placard(U"C01 GRID CONTROL", {-6, 33.873, 3.102}, 4.729 * X, .594));
  for (int i = 0; i < 2; i++) {
    screens(b, i ? Surface::Trip : Surface::Grid);
    scada[i] = b.finish();
    b.tube(i ? red : greenLamp, {-3.60, 29.14, 2.71}, {-3.60, 29.14, 2.94},
           .096, 24);
    beacon[i] = b.finish();
  }
}
} // namespace omg::industrial
