#include "game/industrial/fabrication.hpp"
namespace omg::industrial {
namespace {
using B = Tooling;
constexpr Finish concrete{{.612, .61, .57}, Surface::Concrete},
    deck{{.523, .538, .554}, Surface::Epoxy},
    cyan{{.033, .53, .73}, Surface::White},
    signal{{.07, .752, .38}, Surface::Green};
void monitor(B &b, V p) {
  b.box(navy, p, {1.091, .139, .717}, .043);
  b.panel(sheet(Surface::Panel), p - .079 * Y, .968 * X, .566 * Z);
  b.box(steel, p - .087 * Y - .314 * Z, {.494, .043, .035});
  b.box(signal, p + V(.411, -.074, -.317), {.046, .018, .018});
}
void bench(B &b, V p) {
  b.box(enamel, p + .439 * Z, {2.67, 1.121, .841}, .051);
  b.box(navy, p + .916 * Z, {2.794, 1.232, .128}, .043);
  for (int i = -1; i <= 1; i++) {
    auto q = p + .868 * i * X;
    b.box(ivory, q + V(0, -.565, .44), {.807, .057, .679}, .02);
    b.box(steel, q + V(0, -.61, .654), {.35, .049, .034});
  }
  b.box(steel, p + V(-.461, .274, 1.307), {.116, .117, .713});
  monitor(b, p + V(-.461, .158, 1.451));
  b.box(enamel, p + V(.766, .05, 1.29), {.887, .721, .604}, .079);
  b.panel(sheet(Surface::Active), p + V(.655, -.315, 1.298), .539 * X,
          .361 * Z);
  for (int i = 0; i < 3; i++)
    b.tube(i ? steel : orange, p + V(1.053, -.345, 1.118 + .153 * i),
           p + V(1.053, -.285, 1.118 + .153 * i), .048, 16);
  b.box(black, p + V(-.461, -.351, 1.), {.729, .294, .04}, .014);
}
void racks(B &b, double s) {
  for (int i = 0; i < 11; i++) {
    double y = 5.9 + i * 1.406;
    V p{4.986 * s, y, 0};
    b.box(navy, p + 1.432 * Z, {1.32, 1.397, 2.848}, .034);
    for (double d : {-.649, .649})
      b.box(steel, p + V(-.663 * s, d, 1.401), {.056, .054, 2.771});
    for (int j = 0; j < 19; j++) {
      V f = p + V(-.668 * s, 0, .203 + j * .127);
      b.box(charcoal, f, {.056, 1.226, .118});
      b.box(black, f - .034 * s * X, {.027, 1.04, .092});
      for (int k = -2; k <= 2; k++)
        b.box(steel, f + V(-.052 * s, .165 * k, 0), {.027, .042, .08});
      for (int k = 0; k < 3; k++)
        b.box((i * 41 + j * 17 + k) % 19 == 0 ? amber
              : k                             ? signal
                                              : cyan,
              f + V(-.055 * s, -.497 + .037 * k, 0), {.014, .021, .029});
    }
    b.box(cyan, p + V(-.671 * s, 0, 2.718), {.049, 1.312, .035});
    b.box(steel, p + V(0, 0, 2.932), {1.15, 1.18, .121});
    b.tube(black, p + 2.92 * Z, p + 3.704 * Z, .168, 18);
  }
  for (double y = 4.98; y < 22.; y += 2.84) {
    b.box(silver, {s * 3.962, y, 1.637}, {.084, .081, 3.274});
    b.panel(glass, {s * 3.962, y + 1.419, 1.637}, 2.817 * Y, 3.183 * Z);
  }
  for (double z : {.052, 3.207})
    b.box(steel, {s * 3.962, 13.54, z}, {.096, 17.14, .094});
  for (double x : {2.17, 3.677}) {
    b.box(navy, {x * s, 13.388, .008}, {.328, 16.47, .018});
    for (int i = 0; i < 199; i++)
      b.box(steel, {x * s, 5.24 + .082 * i, .02}, {.322, .031, .011});
  }
}
void experiment(B &b) {
  for (double s : {-1., 1.}) {
    for (double y : {13., 19.}) {
      V p{s * 5.6, y, 0};
      b.box(blue, p + 4.03 * Z, {.518, .581, 8.069}, .048);
      for (double x : {-.34, .34})
        b.box(navy, p + x * X + 4.03 * Z, {.198, .815, 8.068});
      b.box(gold, p + .69 * Z, {.984, .986, 1.343}, .048);
      for (int i = 0; i < 8; i++)
        b.box(steel, p + V(.185 * s, -.312, .361 + .924 * i),
              {.716, .118, .089});
      if (s < 0)
        continue;
      b.box(orange, {0, y, 7.873}, {12.74, .863, .813}, .036);
      for (double z : {7.446, 8.288})
        b.box(gold, {0, y, z}, {12.69, 1.011, .109});
      b.box(black, {.863, y, 7.183}, {2.342, 1.1, .437}, .071);
    }
    b.box(steel, {s * 9., 13., 4.389}, {6.47, 18.9, .32});
    for (int i = 0; i < 10; i++)
      b.tube(gold, {s * 5.86, 4. + 2 * i, 4.5}, {s * 5.86, 4. + 2 * i, 5.69},
             .045);
    for (double z : {5., 5.68})
      b.tube(gold, {s * 5.86, 4, z}, {s * 5.86, 22, z}, .047);
    for (int i = 0; i < 5; i++) {
      double y = 5.4 + 3.6 * i;
      b.panel(glass, {s * 7.35, y, 6.6}, 3.56 * Y, 3.8 * Z);
      b.box(steel, {s * 7.35, y - 1.8, 6.6}, {.133, .131, 4.});
      b.box(lamp, {s * 8.8, y, 8.28}, {.45, 2.733, .089});
    }
    bench(b, {s * 4.6, 18., 0});
    for (int j = 0; j < 9; j++)
      b.panel(glass, {s * 5.857, 5. + 2 * j, 5.128}, 1.935 * Y, 1.065 * Z);
    for (int j = 0; j < 105; j++)
      b.box(navy, {s * 6.386, 4. + .173 * j, 4.168}, {1.264, .046, .128});
    for (double y : {5.5, 8.3, 11.1, 13.9, 16.7, 19.5})
      b.box(lamp, {s * 7.136, y, 4.079}, {2.693, .188, .066});
  }
  using namespace shop;
  V p{0, 17, 0};
  b.tube(edge, p, p + .253 * Z, 2.52, 80);
  for (double z : {.339, .631})
    flange(b, p + Z * z, Z, .835, 12);
  dome(b, inox, p + 1.32 * Z, 1.748, -.627);
  b.tube(inox, p + 1.288 * Z, p + 4.807 * Z, 1.748, 96);
  dome(b, inox, p + 4.79 * Z, 1.748, .91);
  for (double z : {1.31, 4.815}) {
    flange(b, p + z * Z, Z, 2.05, 40);
    rim(b, black, p + z * Z, Z, 2.055, .024, 80);
    rim(b, inox, p + (z - .146) * Z, Z, 2.048, .028, 80);
  }
  for (int j = 0; j < 4; j++) {
    V q = p + radial(Z, 1.571 * j + .318) * 2.144;
    b.tube(inox, q + .235 * Z, q + 5.168 * Z, .132, 40);
    for (double z : {.295, 1.06, 1.578, 4.52, 5.084}) {
      b.tube(edge, q + Z * (z - .083), q + Z * (z + .083), .231, 32);
      rim(b, inox, q + Z * (z + .081), Z, .211, .019);
    }
    b.tube(inox, q + 5.121 * Z, q + 5.348 * Z, .197, 8);
  }
  for (int j = -1; j <= 1; j++) {
    V n = radial(Z, -2.036 + j * .819);
    double r = j ? .299 : .659;
    V c = p + n * 2.025 + Z * (j ? 2.502 : 3.067);
    b.tube(inox, c - .493 * n, c, r * .8, 56);
    flange(b, c, n, r, j ? 10 : 16);
    b.tube({{.014, .062, .074}, Surface::Coat}, c + n * (r * .101),
           c + n * (r * .128), r * .686, 64);
    rim(b, edge, c + .136 * r * n, n, .442 * r, .027 * r, 48);
    b.tube(inox, c + .125 * r * n, c + .146 * r * n, .235 * r, 48);
    for (double x : {-.296, .296})
      b.tube(inox, c + .153 * r * n + x * r * cross(Z, n) - .49 * r * Z,
             c + .153 * r * n + x * r * cross(Z, n) + .49 * r * Z, .027 * r,
             16);

    rim(b, inox, c + .124 * r * n, n, r * .657, .039 * r, 56);
    auto across = cross(Z, n);
    b.patch({{.086, .262, .285}, Surface::Glass}, 48, 12, n,
            [&](double u, double v) {
              double a = 2 * pi * u;
              return c +
                     (cos(a) * across + sin(a) * Z) *
                         (.613 * r * (.001 + .999 * v)) +
                     n * r * (.241 - .037 * v * v);
            });
    rim(b, inox, c + .194 * r * n, n, .624 * r, .03 * r, 56);
  }
  flange(b, p + 5.66 * Z, Z, .654, 12);
  motor(b, p + 5.731 * Z, .423, .82);
  for (double side : {-1., 1.}) {
    V skid = p + V(2.73 * side, -.764, 0);
    b.box(edge, skid + .169 * Z, {.721, .991, .288}, .039);
    for (double y : {-.39, .39}) {
      auto a = skid + y * Y;
      b.tube(inox, a + .26 * Z, a + 3.653 * Z, .079, 24);
      for (double z : {.32, .744, 1.19, 2.85, 3.56})
        flange(b, a + z * Z, Z, .139, 6);
    }
    for (double z : {1.128, 1.806, 2.726}) {
      V end = skid - .36 * Y + Z * z;
      b.tube(inox, end, end - 1.62 * side * X, .087, 24);
      b.tube(edge, end, end - .24 * Y, .119, 20);
      valve(b, end - .272 * Y, .184);
    }
    for (int j = 0; j < 2; j++) {
      V a = skid + V(0, .39, 3.65 - .648 * j),
        end = p + V(1.661 * side, -.417, 3.32 + .846 * j);
      hose(b, inox, a, a + V(-.071 * side, -.24, 1.24 - .27 * j), end, .084,
           true);
    }
    V q = skid + V(0, -.34, 3.53);
    b.tube(inox, q - .527 * X, q + .527 * X, .057);
    for (int i = -1; i <= 1; i++) {
      V face = q + V(.457 * i, -.062, .267);
      b.tube(steel, face + .062 * Y - .268 * Z, face + .062 * Y, .041);
      dial(b, face, .191, .5 + .23 * side * i);
    }
    for (int i = 0; i < 2; i++) {
      V rack{side * (6.238 + i * 1.284), 16.2, 0};
      b.box(edge, rack + 1.405 * Z, {1.228, 1.072, 2.808}, .056);
      for (int j = 0; j < 7; j++) {
        V a = rack + V(0, -.55, .267 + j * .379);
        b.box(j % 2 ? navy : steel, a, {1.137, .166, .36}, .017);
        b.panel(sheet(j % 2 ? Surface::Active : Surface::Report), a - Y * .088,
                .583 * X, .29 * Z);
        for (double x : {-.45, .45})
          b.tube(inox, a + x * X, a + x * X - Y * .147, .069, 18);
      }
    }
  }
}
void arcade(B &b, int level, double face, double h) {
  using namespace shop;
  Finish sheetMetal{{.061, .085, .11}, Surface::Enamel};
  for (int j = 0; j < 6; j++) {
    double x = face * (2.562 + j * 1.884);
    b.panel({{.082, .172, .214}, Surface::Glass}, {x, .11, h * .5}, 1.879 * X,
            h * Z);
    b.box(edge, {x - .942 * face, -.055, h * .5}, {.117, .337, h}, .011);
    b.box(sheetMetal, {x, -.144, h - .346}, {1.871, .687, .829}, .017);
    b.box(navy, {x, -.335, .167}, {1.875, .427, .336});
    b.box(inox, {x, -.205, 2.863}, {1.886, .142, .077});
    b.box(steel, {x, -.187, .438}, {1.881, .339, .074});
    if (level != 0 || j > 1) {
      for (int k = 0; k < 4; k++) {
        double z = 3.034 + .175 * k;
        b.box(steel, {x, -.524, z}, {1.868, .637, .057}, .009);
        b.box(inox, {x, -.835, z}, {1.878, .039, .062});
      }
      for (double side : {-.77, .77})
        b.box(navy, {x + side, -.61, 3.293}, {.048, .114, .76});
    }
    if (level && face < 0 && j < 3) {
      // Wall-mounted specimen cases leave the stair approach clear.
      b.box(navy, {x, 3.716, 2.045}, {1.857, .413, 3.433}, .032);
      for (int tier = 0; tier < 4; tier++) {
        double z = .922 + tier * .72;
        b.box(wood, {x, 3.391, z}, {1.783, .42, .062});
        b.box({{.977, .604, .272}, Surface::White}, {x, 3.204, z - .047},
              {1.713, .041, .03});
        for (int i = -2; i <= 2; i++) {
          V base{x + .313 * i, 3.37, z + .031};
          double sampleHeight = .28 + .19 * cos(i * 3.6 + tier + x);
          b.tube(steel, base, base + sampleHeight * Z, .096, 20);
          b.tube(inox, base + (sampleHeight - .056) * Z,
                 base + sampleHeight * Z, .112, 20);
        }
      }
    }
    if (level && face > 0 && j % 2 == 1) {
      b.box(navy, {x, 3.22, 1.744}, {1.876, .142, 3.488});
      for (int n = 0; n < 10; n++)
        b.box(wood, {x - .85 + .188 * n, 3.13, 1.743}, {.121, .071, 3.468});
      b.box({{.97, .615, .288}, Surface::White}, {x, 3.055, 2.53},
            {1.782, .064, .044});
      b.box(wood, {x, 1.826, .83}, {1.569, .844, .079}, .019);
      for (double t : {-.675, .675})
        b.box(navy, {x + t, 1.826, .411}, {.053, .729, .822});
      b.box(edge, {x, 1.72, 1.074}, {.123, .156, .468});
      b.box(black, {x, 1.716, 1.38}, {.906, .114, .571}, .042);
      b.box(navy, {x, 2.49, .474}, {.62, .56, .128}, .046);
      b.box(navy, {x, 2.767, .825}, {.62, .128, .764}, .054);
      b.tube(steel, {x, 2.5, 0}, {x, 2.5, .459}, .064);
      b.box({{.922, .646, .334}, Surface::White}, {x, 2., 3.542},
            {1.6, .111, .065});
    }
  }
  for (double x : {1.665, 2.045, 2.415})
    b.box(edge, {face * x, -.488, (h - .8) * .5}, {.083, .646, h - .8}, .012);
  b.box(concrete, {12.367 * face, -.371, h * .5}, {1.532, .689, h}, .038);
  b.box(navy, {face * 7., -.523, h - .76}, {11.71, .061, .098});
  if (face > 0)
    b.box(edge, {0, -.382, h - .342}, {3.292, .337, .821}, .018);
  b.box(concrete, {face * 7., .693, h - .526}, {11.78, 1.487, .308});
}
void plaza(B &b) {
  using namespace shop;
  for (double side : {-1., 1.}) {
    V c{8.28 * side, -3.825, 0};
    b.box(concrete, c + .324 * Z, {7.249, 2.203, .64}, .045);
    b.box({{.045, .031, .02}, Surface::Stone}, c + .649 * Z,
          {6.926, 1.878, .039});
    for (int i = 0; i < 84; i++) {
      double x = 6.38 * (geology::fraction(i * 7) - .5),
             y = 1.618 * (geology::fraction(31 + i * 13) - .5);
      V p = c + V(x, y, .644);
      for (int j = 0; j < 9; j++) {
        double a = 2 * pi * geology::fraction(i * 7 + j * 81);
        V n = radial(Z, a), across = cross(n, Z);
        double l = (.32 + .86 * geology::fraction(i * 12 + j + 52)) *
                   (1.22 + .58 * cos(1.38 * x + side));
        Finish leaf{{.047 + .054 * sin(a) * sin(a), .121 + .106 * l, .043}};
        b.patch(leaf, 2, 4, Z, [&](double u, double v) {
          return p + n * v * v * .45 + Z * (l * v * (1.54 - v)) +
                 across * (u - .5) * (.012 + .123 * sin(pi * v));
        });
      }
    }
    b.box(wood, c + V(0, -1.241, .506), {4.18, .492, .126}, .027);
    for (double x : {-1.7, 1.7})
      b.box(navy, c + V(x, -1.26, .25), {.112, .367, .5});
    for (double x : {2.04, 3.693}) {
      V p{x * side, -5.87, 0};
      b.tube(inox, p, p + .994 * Z, .082, 24);
      b.tube(lamp, p + .88 * Z, p + .949 * Z, .084, 24);
      flange(b, p + .019 * Z, Z, .154, 6);
    }
  }
  b.box(edge, {0, 4.235, 14.521}, {16.31, 6.11, 2.294}, .074);
  for (int j = 0; j < 14; j++)
    b.box(steel, {0, 1.092, 13.677 + .136 * j}, {16.37, .216, .079});
  for (int j = -4; j <= 4; j++)
    b.box(navy, {j * 2., 1.013, 14.543}, {.088, .266, 2.151});
  b.box(inox, {0, 4.23, 15.732}, {16.61, 6.44, .162}, .037);
  b.box(edge, {0, -.384, 13.586}, {26.77, .772, .507}, .041);
  b.box(inox, {0, -.412, 13.856}, {26.847, .883, .061});
}
void storey(B &b, int level, double h) {
  bool above = level <= 0;
  for (double s : {-1., 1.}) {
    b.box(concrete, {s * 12.85, 11.5, h * .5}, {.351, 23, h});
    for (double y : {1.48, 7.61, 14.37, 21.21}) {
      V p{s * 10.97, y, 0};
      b.tube(concrete, p, p + h * Z, .359, 24);
      b.tube(steel, p, p + .323 * Z, .39, 24);
    }
    if (s < 0 && level < 0) {
      double x = level == -1 ? -10.5 : -8.5;
      b.box(deck, {(x - 14.) * .5, 11.5, -.153}, {x + 12., 23, .306});
      b.box(deck, {(x - .5) * .5, 11.5, -.153}, {-x - 2.5, 23, .306});
      for (double y : {2., 19.})
        b.box(deck, {x, y, -.153}, {2., y == 2. ? 4. : 8., .306});
    } else
      b.box(deck, {s * 7.25, 11.5, -.153}, {11.5, 23, .306});
    b.box(steel, {s * 1.56, 9.42, h * .5}, {.173, 3.06, h});
    for (double y : {7.89, 10.88})
      b.box(navy, {s * 1.56, y, h * .5}, {.278, .18, h});
    b.tube(silver, {s * 1.143, 10.895, 0}, {s * 1.143, 10.895, h}, .047);
    if (above)
      arcade(b, level, s, h);
    for (double y : {3., 7., 11., 15., 19., 21.56}) {
      b.box(navy, {s * 3.32, y, h - .34}, {4.986, .346, .15});
      b.box(lamp, {s * 3.32, y, h - .432}, {4.726, .285, .051});
    }
    for (int j = 0; j < 4; j++) {
      double x = s * (5.59 + j * .213);
      b.tube(j == 2 ? orange : steel, {x, .28, h - .612}, {x, 22.76, h - .612},
             .087);
    }
    for (double y = 1.; y < 23; y += 1.37)
      b.box(steel, {s * 5.936, y, h - .729}, {1.003, .067, .091});
  }
  b.box(deck, {0, 3.949, -.153}, {3, 7.898, .306});
  b.box(deck, {0, 16.975, -.153}, {3, 12.05, .306});
  b.box(concrete, {0, 22.94, h * .5}, {26, .19, h});
  b.box(navy, {0, 11.02, h * .5}, {3.19, .117, h});
  b.box(steel, {0, 7.932, (h + 2.75) * .5}, {3.184, .228, h - 2.75});
  b.box(cyan, {0, 7.759, 2.846}, {2.86, .086, .063});
  if (!above)
    b.box(concrete, {0, -.107, h - .361}, {26.4, .701, .719}, .046);
  if (!above)
    b.box(concrete, {0, 0, h * .5}, {26., .275, h});
  else if (level < 0)
    b.panel(glass, {0, 0, 1.82}, 3.23 * X, 3.64 * Z);
  if (level == 0 || level == -1) {
    double x = level == 0 ? -10.5 : -8.5;
    for (int j = 1; j <= 28; j++)
      b.box(steel, {x, 4. + (j - .5) * 11. / 28, h * j / 28. - .047},
            {1.912, 11. / 28., .094});
    for (double a : {-.938, .938}) {
      b.tube(silver, {x + a, 4., 1.}, {x + a, 15., h + 1.}, .047);
      for (int j = 0; j <= 7; j++)
        b.tube(silver, {x + a, 4. + 11 * j / 7., h * j / 7.},
               {x + a, 4. + 11 * j / 7., h * j / 7. + 1.}, .026);
    }
  }
  if (level == 0 || level == -2) {
    // Conference table, chairs and presentation display.
    b.box(wood, {9.23, 13, .793}, {2.1, 5.97, .132}, .065);
    for (double y : {11., 15.})
      b.box(navy, {9.23, y, .373}, {1.25, .283, .757}, .041);
    for (double side : {-1., 1.})
      for (double y : {10.87, 12.23, 13.59, 14.95}) {
        V seat{9.23 + 1.512 * side, y, .469};
        b.tube(steel, seat - .469 * Z, seat, .054);
        b.box(teal, seat, {.61, .592, .102}, .05);
        b.box(navy, seat + .299 * side * X + .287 * Z, {.094, .57, .569}, .046);
      }
    b.box(navy, {9.23, 22.734, 2.13}, {4.232, .093, 2.253}, .043);
    b.panel(sheet(Surface::Report), {9.23, 22.67, 2.13}, 3.92 * X, 2.11 * Z);
  }
  if (level == 0) {
    // Reception return wall screens the far side of the open stair.
    b.box(navy, {-6.21, 5.91, 1.933}, {4.78, .22, 3.866});
    for (int i = 0; i < 26; i++)
      b.box(wood, {-8.457 + i * .178, 5.765, 1.936}, {.124, .098, 3.868});
    b.box(lamp, {-6.21, 5.699, 3.15}, {4.613, .091, .032});
    b.panel(sheet(Surface::Report), {-6.21, 5.676, 1.842}, 3.4 * X, 1.914 * Z);
    b.box(navy, {5.102, 7.213, 1.872}, {6.11, .263, 3.744}, .032);
    for (int i = 0; i < 45; i++)
      b.box(wood, {2.251 + i * .128, 7.036, 1.879}, {.093, .117, 3.747});
    for (int i = 0; i < 7; i++)
      b.tube(lamp, {-4.1 + i * 1.342, -1.987, 3.269},
             {-4.1 + i * 1.342, -1.987, 3.319}, .112, 20);
    b.box(steel, {6, 4.471, .21}, {3.614, .123, .191}, .023);
    b.box(lamp, {6, 4.421, 1.087}, {3.627, .09, .041});
    b.box(enamel, {6, 5.13, .59}, {3.73, 1.263, 1.18}, .113);
    b.box(wood, {6, 5.13, 1.211}, {3.811, 1.271, .085}, .039);
    monitor(b, {6, 5.238, 1.708});
    b.box(steel, {6, 5.28, 1.334}, {.119, .122, .214});
    for (double s : {-1., 1.})
      b.box(steel, {s * 1.57, 0, 1.855}, {.134, .328, 3.71});
    b.box(navy, {0, -1.45, 3.418}, {10.82, 3.67, .237}, .059);
    b.box(lamp, {0, -3.183, 3.33}, {10.38, .094, .09});
    for (double x : {-4.633, 4.633})
      b.tube(steel, {x, -.198, 5.631}, {x, -3.102, 3.54}, .043);
  }
  if (level <= 0)
    for (double s : {-1., 1.})
      for (int i = 0; i < 8; i++) {
        if (s < 0 && (i == 0 || i == 7))
          continue;
        double y = 2. + i * 2.65;
        b.panel(glass, {s * 6.511, y, 1.825}, 2.637 * Y, 3.65 * Z);
        b.box(navy, {s * 6.511, y - 1.326, 1.832}, {.069, .084, 3.664});
      }
  if (level == 1 || level == 2) {
    for (double s : {-1., 1.}) {
      for (double y : {11.82, 14.44}) {
        b.panel(glass, {s * 6.553, y, 1.75}, 10.7 * X, 3.5 * Z);
        b.box(steel, {s * 1.213, y, 1.77}, {.146, .221, 3.54});
        b.box(navy, {s * 6.55, y, 3.52}, {11.56, .215, .116});
        b.box(cyan, {s * 1.212, y - .132, 1.51}, {.091, .061, .37});
      }
    }
  }
  if (level == 1)
    for (double x : {-7., 7.})
      for (double y : {4., 9., 14., 19.}) {
        b.box(ivory, {x, y, .014}, {5.48, .115, .026});
        b.box(gold, {x + 2.636, y + 1.5, .103}, {.24, 1.975, .206}, .049);
      }
  if (level == 2 || level < 0)
    for (double s : {-1., 1.})
      for (double y : {6., 12., 18.})
        bench(b, {s * 5., y, 0});
  if (level == 3)
    experiment(b);
  if (level == 4) {
    racks(b, 1);
    racks(b, -1);
    bench(b, {-3., 5.8, 0});
    b.box(navy, {3.58, 5.85, 1.46}, {1.091, .139, .717}, .043);
    b.box(steel, {3.58, 5.9, .58}, {.44, .44, 1.156}, .042);
  }
  if (level == 5)
    for (double s : {-1., 1.})
      for (int i = 0; i < 4; i++) {
        V p{6.63 * s, 4. + 5 * i, 0};
        b.box(navy, p + Z * .191, {3.386, 3.61, .356}, .044);
        b.tube(steel, p + .29 * Z, p + 2.66 * Z, 1.193, 28);
        b.tube(teal, p + 2.644 * Z, p + 2.98 * Z, 1.274, 28);
        b.bend(silver, p + 2.88 * Z, p + 3.43 * Z, p + V(s * 2, 0, 3.43), .244);
        b.tube(blue, p + V(s * 2, 0, .032), p + V(s * 2, 0, 3.6), .198);
      }
}
} // namespace
void Models::laboratory(const underground::Laboratory &lab) {
  B main;
  plaza(main);
  main.box(navy, {0, 11.5, 13.38}, {26.753, 23.68, .349}, .048);
  for (double x : {-7., 7.}) {
    main.box(steel, {x, 14.5, 14.3}, {5.32, 4.44, 1.486}, .067);
    for (int j = 0; j < 9; j++)
      main.box(black, {x, 12.23, 13.798 + .136 * j}, {4.938, .072, .062});
  }
  main.box(navy, {0, -.696, 8.45}, {9.73, .451, .755}, .026);
  institute = main.finish();
  institute.push_back(
      placard(U"R01 MATERIALS RESEARCH", {0, -.929, 8.45}, 9.52 * X, .622));
  for (int i = -2; i <= 5; i++) {
    B b;
    storey(b, i, i == 3 ? 11. : 4.4);
    auto &m = levels[i + 2];
    m = b.finish();
    if (i == 0)
      m.push_back(
          placard(U"R01 RECEPTION", {5.14, 6.959, 2.378}, 3.363 * X, .471));
    auto title = lab.labels[i + 2];
    std::string line = std::string(title).substr(0, 2) + "  " + (title + 3);
    m.push_back(placard(std::u32string(line.begin(), line.end()),
                        {0, 7.788, 3.336}, 3.01 * X, .418));
    if (i == 3)
      m.push_back(
          placard(U"B03 EXPERIMENT  /  03", {0, 12.529, 7.9}, 6.877 * X, .703));
    if (i == 4)
      m.push_back(
          placard(U"B04 COMPUTE  /  04", {0, 22.798, 2.835}, 6.87 * X, .72));
  }
  B liftPanels;
  for (double s : {-1., 1.}) {
    liftPanels.box(steel, {.721 * s, 7.919, 1.36}, {1.439, .085, 2.72});
    liftPanels.box(navy, {.051 * s, 7.87, 1.36}, {.063, .029, 2.72});
  }
  liftDoor = liftPanels.finish();
  int r = 0;
  for (auto id : {Surface::Report, Surface::Reject, Surface::Verified}) {
    B monitor;
    monitor.panel(sheet(id), {3.58, 5.77, 1.46}, .998 * X, .599 * Z);
    report[r++] = monitor.finish();
  }
  B liftBody;
  liftBody.box(steel, {0, 9.432, -.112}, {2.926, 3.04, .224});
  liftBody.box(silver, {0, 9.432, 2.605}, {2.913, 3.044, .145});
  liftBody.box(lamp, {0, 9.432, 2.513}, {1.994, 2.135, .054});
  liftBody.box(navy, {0, 10.809, 1.256}, {2.91, .132, 2.533});
  for (double s : {-1., 1.}) {
    liftBody.box(steel, {s * 1.452, 9.426, 1.253}, {.072, 2.94, 2.516});
    liftBody.tube(silver, {s * 1.32, 8.2, 1.08}, {s * 1.32, 10.78, 1.08}, .032);
  }
  monitor(liftBody, {0, 10.658, 1.55});
  liftCar = liftBody.finish();
}
} // namespace omg::industrial
