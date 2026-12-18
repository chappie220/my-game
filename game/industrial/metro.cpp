#include "game/industrial/fabrication.hpp"
namespace omg::industrial {
namespace {
using namespace shop;
using B = Tooling;
constexpr Finish jade{{.015, .224, .215}, Surface::Coat},
    granite{{.48, .445, .41}, Surface::Stone},
    wall{{.545, .578, .593}, Surface::Enamel},
    shell{{.733, .764, .735}, Surface::Coat},
    seat{{.048, .443, .417}, Surface::Enamel},
    mint{{.22, .97, .52}, Surface::Green};
void stairs(B &b, double y, double z) {
  for (int i = 0; i < 36; i++) {
    auto p = V{0, y + (i + .5) / 3, z - (i + 1) / 6.};
    b.box(granite, p - .145 * Z, {4.32, .334, .29});
    b.box(inox, p + .14 * Y + .003 * Z, {4.29, .026, .011});
    for (double s : {-1., 1.}) {
      auto q = p + s * X * 3.16;
      b.box(charcoal, q - .129 * Z, {1.56, .333, .258});
      b.box(gold, q + .15 * Y, {1.55, .026, .016});
      for (int k = -8; k <= 8; k++)
        b.box(steel, q + .084 * k * X, {.023, .309, .013});
    }
  }
  for (double side : {-1., 1.}) {
    for (double x : {2.14, 4.}) {
      V p{x * side, y, z}, q = p + 12. * Y - 6. * Z;
      b.beam(inox, p - .17 * Z, q - .17 * Z, .169, .341);
      b.panel(glass, (p + q) * .5 + .445 * Z, q - p, .928 * Z);
      b.tube(black, p + 1.01 * Z, q + 1.01 * Z, .073, 24);
      b.tube(inox, p + .901 * Z, q + .901 * Z, .034, 20);
      for (V a : {p, q}) {
        b.tube(steel, a, a + .94 * Z, .073);
        b.box(steel, a + .32 * Z, {.234, .608, .766}, .085);
        b.box(mint, a - .302 * Y + .55 * Z, {.129, .025, .058});
      }
    }
    b.box(wall, {4.362 * side, y + 6, z - 1.61}, {.18, 12.06, 9.28});
  }
}
void turnstile(B &b, V p) {
  b.box(edge, p + .099 * Z, {.36, 1.67, .195}, .048);
  b.box(inox, p + .492 * Z, {.346, 1.632, .887}, .071);
  b.box(black, p + .96 * Z, {.352, 1.594, .134}, .062);
  b.box(inox, p + V(0, .15, 1.04), {.35, 1.217, .127}, .059);
  V top = p + V(0, -.558, 1.026);
  b.box(navy, top, {.267, .314, .032}, .015);
  for (int i = 0; i < 3; i++)
    rim(b, mint, top + .021 * Z, Z, .031 + .014 * i, .003, 20);
  V face = p + V(0, -.824, .698);
  b.box(black, face, {.242, .037, .25}, .016);
  for (double s : {-1., 1.})
    b.beam(mint, face - .021 * Y - .055 * Z, face + V(s * .073, -.021, .021),
           .026, .029);
  b.tube(mint, face - .023 * Y - .041 * Z, face - .023 * Y + .091 * Z, .017);
  for (double s : {-1., 1.})
    b.tube(edge, p + .176 * s * X + .174 * Z, p + .176 * s * X + .9 * Z, .038,
           16);
}
void station(TransitModels &m) {
  B b;
  stairs(b, 15, 0);
  stairs(b, 45, -6);
  // Soffit follows the descending flight and seals the platform throat.
  V flight{0, 12, -6};
  b.panel(charcoal, {0, 51, -4.713}, flight, 8.94 * X);
  for (int i = -23; i <= 23; i++) {
    V root{.182 * i, 45, -1.848};
    b.beam(wood, root, root + flight, .096, .244);
    if (i % 11 == 0) {
      auto start = root + V(.089, 0, -.115);
      b.beam(lamp, start, start + flight, .041, .047);
    }
  }
  b.box(wall, {0, 57.42, -5.12}, {8.781, .359, 5.143});
  b.box(jade, {0, 57.207, -6.412}, {8.691, .091, .969});
  for (int i = 0; i < 8; i++)
    b.box(steel, {0, 56.767, -1.78 - i * .522}, {8.674, .137, .112});
  b.box(navy, {0, 45.192, -2.398}, {8.811, .367, 1.522});
  for (double x : {-3.018, 3.018})
    b.box(lamp, {x, 44.991, -2.549}, {1.447, .066, .119});
  m.stairs = b.finish();
  m.stairs.push_back(placard(U"M1  WORKS   /   HSR HUB", {0, 44.998, -2.482},
                             4.186 * X, .567));
  for (double s : {-1., 1.}) {
    for (double y : {15.4, 20.88, 26.38}) {
      V q{4.353 * s, y, 0};
      b.box(granite, q + 1.861 * Z, {.536, .539, 3.75}, .035);
      b.box(edge, q + .206 * Z, {.591, .584, .409}, .034);
      b.beam(inox, q + 3.112 * Z, q - .954 * s * X + 3.753 * Z, .101, .122);
    }
    b.panel(glass, {4.34 * s, 20.93, 1.85}, 11.13 * Y, 3.491 * Z);
    for (int j = 0; j < 8; j++) {
      V a{4.341 * s, 15.841 + 1.453 * j, 0};
      b.tube(steel, a, a + 3.771 * Z, .044);
      b.box(granite, a + Z * .368, {.29, 1.449, .741}, .027);
      b.box(inox, a + .766 * Z, {.324, 1.447, .061});
    }
    b.box(jade, {4.671 * s, 20, 3.848}, {.391, 14.624, .532}, .084);
  }
  b.box(navy, {0, 27.02, 1.819}, {8.721, .177, 3.752});
  for (int i = -19; i <= 19; i++)
    b.box(wood, {i * .214, 26.883, 1.824}, {.103, .119, 3.684});
  b.box(lamp, {0, 26.791, 2.983}, {8.028, .075, .039});
  b.box(jade, {0, 12.81, 3.86}, {9.72, .396, .69}, .063);
  b.panel(glass, {0, 20, 4.009}, 9.31 * X, 14.14 * Y);
  for (int i = 0; i <= 12; i++) {
    b.box(steel, {0, 13.29 + 1.11 * i, 3.81}, {9.358, .124, .262});
    b.box(lamp, {0, 13.29 + 1.11 * i, 3.676}, {6.7, .048, .018});
  }
  for (double side : {-1., 1.}) {
    auto base = V{5.74 * side, 14.24, 0};
    b.box(navy, base + 1.89 * Z, {1.075, .32, 3.78}, .094);
    b.box(inox, base + .172 * Z, {1.149, .414, .338}, .066);
    b.box(mint, base + V(.484 * side, -.171, 1.942), {.024, .019, 3.164});
    b.panel(sheet(Surface::RailMap), base + V(0, -.169, 1.538), .852 * X,
            1.242 * Z);
    // Backlit train pictogram below the station identifier.
    V face = base + V(0, -.18, 2.59);
    b.box(lamp, face, {.45, .023, .428}, .011);
    b.box(navy, face + V(0, -.017, .046), {.373, .012, .205});
    for (double s : {-1., 1.}) {
      b.tube(navy, face + .126 * s * X - .136 * Z,
             face + V(.126 * s, -.028, -.136), .034);
      b.beam(lamp, face + V(.099 * s, 0, -.21), face + V(.206 * s, 0, -.319),
             .036, .023);
    }
  }
  for (int i = 0; i < 7; i++)
    b.box(gold, {0, 14.24 + .075 * i, .019}, {8.16, .032, .024});
  m.entrance = b.finish();
  m.entrance.push_back(
      placard(U"M1  METRO  /  ENTRANCE A", {0, 12.602, 3.857}, 6.17 * X, .532));
  for (double x : {-5.74, 5.74})
    m.entrance.push_back(
        placard(U"A   M1", {x, 14.065, 3.263}, .907 * X, .607));
  b.box({{.54, .521, .47}, Surface::Tile}, {0, 36, -6.123},
        {9.06, 18.04, .246});
  b.box(charcoal, {0, 36, -1.46}, {9.3, 18.14, .25});
  for (int i = -24; i <= 24; i++) {
    b.box(wood, {.182 * i, 36, -1.76}, {.082, 18, .336});
    if (i % 8 == 0)
      b.box(lamp, {.182 * i + .091, 36, -1.922}, {.072, 16, .042});
  }
  for (double s : {-1., 1.}) {
    b.box(jade, {4.535 * s, 36, -3.757}, {.218, 18.14, 4.51});
    for (int i = 0; i < 12; i++)
      for (int j = 0; j < 4; j++)
        b.box(granite, {4.396 * s, 27.75 + 1.5 * i, -5.45 + 1.09 * j},
              {.141, 1.491, 1.079}, .012);
    b.box(inox, {4.31 * s, 36, -5.88}, {.126, 17.993, .23});
    b.box(black, {4.238 * s, 38.18, -4.063}, {.214, 3.187, 2.253}, .05);
    b.panel(sheet(Surface::RailMap), {4.124 * s, 38.18, -4.063}, -3.07 * s * Y,
            2.151 * Z);
    for (double y : {29.6, 34., 41.7}) {
      b.box(granite, {4.09 * s, y, -3.868}, {.54, .609, 4.26}, .055);
      b.box(inox, {4.09 * s, y, -5.864}, {.58, .64, .268}, .03);
    }
    V k{3.441 * s, 32.55, -6};
    b.box(jade, k + .981 * Z, {1.2, .84, 1.96}, .105);
    b.box(edge, k + V(0, -.443, 1.24), {1.102, .123, 1.122}, .053);
    b.panel(sheet(Surface::Kiosk), k + V(0, -.516, 1.397), .86 * X, .722 * Z);
    b.box(black, k + V(0, -.514, .791), {.617, .031, .099});
    b.box(lamp, k + V(0, -.425, 1.857), {.928, .015, .039});
    for (int i = 0; i < 5; i++)
      b.box(gold, {s * (1.47 + i * .064), 36, -5.989}, {.035, 17.98, .015});
  }
  for (int i = -2; i <= 1; i++)
    turnstile(b, {(i + .5) * 1.58, 35.19, -6});
  for (double s : {-1., 1.}) {
    b.tube(steel, {1.956 * s, 35, -1.667}, {1.956 * s, 35, -2.617}, .044);
    b.box(steel, {3.395 * s, 35.19, -5.454}, {2., .14, 1.082});
  }
  b.box(navy, {0, 35, -2.913}, {4.866, .31, .749}, .032);
  m.concourse = b.finish();
  m.concourse.push_back(
      placard(U"M1  PLATFORM   /   DOWN", {0, 34.837, -2.901}, 4.63 * X, .606));
  b.box({{.137, .49, .473}, Surface::SolarGlass}, {0, 0, .587},
        {.588, .041, .696}, .016);
  b.box(mint, {0, -.025, .876}, {.577, .012, .008});
  b.box(jade, {0, 0, .944}, {.586, .046, .023});
  for (double side : {-1., 1.})
    b.tube(inox, {side * .292, 0, .238}, {side * .292, 0, .948}, .013);
  b.box(inox, {0, 0, .235}, {.599, .028, .026});
  m.gates = b.finish();
}
void platformHall(TransitModels &m) {
  B b;
  b.box({{.436, .439, .447}, Surface::Tile}, {0, 61.659, -12.589},
        {54, 9.318, 1.178});
  b.box(navy, {0, 64, -7.446}, {54, 15, .211});
  for (int i = 0; i < 53; i++) {
    double y = 57.164 + i * .174;
    b.box(steel, {0, y, -7.773}, {53.89, .076, .419});
  }
  for (double y : {58.54, 61.281, 64.494}) {
    for (int j = -5; j <= 5; j++)
      b.box(lamp, {4.872 * j, y, -7.994}, {4.631, .143, .044});
  }
  for (double s : {-1., 1.}) {
    b.box(wall, {27 * s, 61.655, -9.702}, {.242, 9.279, 4.63});
    b.box(wall, {15.609 * s, 57, -9.717}, {22.78, .241, 4.623});
    b.box(jade, {15.609 * s, 57.144, -10.328}, {22.778, .074, .57});
    for (int j = 0; j < 3; j++) {
      double x = s * (6.75 + j * 7.2);
      b.box(granite, {x, 58.432, -9.984}, {.822, .822, 4.032}, .038);
      b.box(inox, {x, 58.432, -11.796}, {.876, .868, .406}, .029);
      for (int i = -2; i <= 2; i++) {
        V p{x + .498 * i, 59.36, -11.536};
        b.box(edge, p, {.484, .49, .088}, .036);
        b.box(inox, p - .231 * Y + .235 * Z, {.484, .077, .497}, .032);
        b.tube(steel, p, p - .476 * Z, .038);
      }
    }
  }
  b.box({{.938, .56, .035}, Surface::Enamel}, {0, 65.323, -11.987},
        {53.66, .454, .024});
  for (int j = 0; j < 6; j++)
    b.box(gold, {0, 65.148 + .07 * j, -11.967}, {53.634, .039, .021});
  for (double z : {-11.861, -8.694})
    b.box(edge, {0, 66.335, z}, {53.984, .192, .248});
  b.box(jade, {0, 66.35, -8.232}, {54, .281, .778});
  double begin = -27;
  auto glazing = [&](double end) {
    int n = int(ceil((end - begin) / (begin > 13. ? 3.46 : 2.22)));
    for (int j = 0; j < n; j++) {
      double lo = std::lerp(begin, end, double(j) / n), w = (end - begin) / n;
      b.box(navy, {lo, 66.317, -10.226}, {.081, .167, 3.348});
      b.patch(sheet(Surface::ScreenGlass), 1, 1, -Y,
              [&](double u, double v) {
                return V{lo + u * w, 66.305, -11.889 + 3.28 * v};
              },
              {1, 3.28});
      // Broken manifestation stripe, clear of the cab sightline.
      for (int k = 0; k < 9; k++)
        b.box(ivory, {lo + w * (k + .5) / 9., 66.279, -10.855},
              {.043, .011, .043});
      b.box(jade, {lo + w * .5, 66.288, -10.854}, {w, .023, .115});
    }
  };
  for (double x : transport::doorways) {
    glazing(x - .874);
    b.box(black, {x - .873, 66.317, -10.226}, {.099, .186, 3.485});
    b.box(navy, {x, 66.244, -9.05}, {1.796, .145, .88});
    b.box(mint, {x, 66.142, -9.402}, {1.573, .036, .043});
    begin = x + .874;
  }
  glazing(27);
  for (double x : {-15., 0., 15.}) {
    for (double s : {-1., 1.})
      b.tube(edge, {x, 62.931 + .948 * s, -7.81}, {x, 62.931 + .948 * s, -8.29},
             .037);
    b.box(black, {x, 62.931, -8.508}, {.178, 3.569, .699}, .041);
  }
  for (double x : {-21., -7., 7., 21.}) {
    b.box(steel, {x, 57.165, -10.126}, {3.192, .139, 1.828}, .028);
    b.panel(sheet(Surface::RailMap), {x, 57.249, -10.116}, -3. * X, 1.726 * Z);
  }
  m.platform = b.finish();
  b.box(navy, {0, 70.75, -10.077}, {55.16, .259, 7.009});
  b.box(charcoal, {0, 68, -13.44}, {55., 5.041, .316});
  for (double s : {-1., 1.}) {
    b.box(inox, {0, 68 + .718 * s, -13.068}, {55., .119, .149});
    b.box(navy, {27.45 * s, 64.18, -7.729}, {.512, 14.128, .575});
  }
  for (int i = -45; i <= 45; i++)
    b.box(edge, {i * .599, 68, -13.212}, {.23, 2.321, .127});
  for (int i = -9; i <= 9; i++) {
    b.box(steel, {2.972 * i, 70.413, -10.3}, {.152, .391, 5.725});
    b.box(lamp, {2.972 * i, 70.107, -9.363}, {1.773, .071, .099});
  }
  for (double z : {-12.19, -11.92, -11.61, -8.491, -8.24})
    b.tube(edge, {-27., 70.105, z}, {27., 70.105, z}, .076, 16);
  b.box(jade, {0, 70.281, -10.89}, {54., .164, .381});
  m.backdrop = b.finish();
  for (int i = 0; i < 3; i++)
    for (double x : {-19., -6., 6.})
      m.stationSigns[i].push_back(
          placard(std::array{U"M1  WORKS", U"M1  CENTRAL", U"M1  HSR HUB"}[i],
                  {x, 70.12, -10.26}, 4.889 * X, .647));
  for (double x : transport::doorways)
    m.platform.push_back(
        placard(U"M1  STAND CLEAR", {x, 66.158, -9.024}, 1.706 * X, .295));
  for (int j = 0; j < 12; j++) {
    std::u32string name = U"M1  NEXT TRAIN   ";
    name += j ? std::u32string(1, char32_t(U'0' + j / 10)) +
                    char32_t(U'0' + j % 10) + U" MIN"
              : U"BOARDING";
    for (double side : {-1., 1.})
      m.boards[j].push_back(
          placard(name, {.103 * side, 0, 0}, 3.37 * side * Y, .522));
  }
  b.patch(sheet(Surface::ScreenGlass), 1, 1, -Y,
          [](double a, double z) {
            return V{(a - .5) * .828, 0, .021 + z * 2.398};
          },
          {1, 2.398});
  for (int k = -2; k <= 2; k++)
    b.box(ivory, {.149 * k, -.056, 1.143}, {.043, .011, .043});
  for (double dx : {-.382, .382})
    b.box(edge, {dx, 0, 1.218}, {.061, .078, 2.428});
  b.box(jade, {0, -.041, 1.143}, {.797, .019, .101});
  m.psd = b.finish();
}
void train(TransitModels &m) {
  B b;
  b.box({{.292, .315, .346}, Surface::Vinyl}, {0, 0, -.09}, {16.387, 2.92, .18},
        .045);
  b.box(navy, {0, 0, -.351}, {16.236, 2.755, .367}, .062);
  for (int i = -7; i <= 7; i++) {
    b.box({{.423, .412, .393}, Surface::Headliner}, {1.063 * i, 0, 2.384},
          {1.052, .903, .096}, .016);
    for (double side : {-1., 1.})
      b.box(black, {1.063 * i, side * .412, 2.335}, {.882, .029, .015});
  }
  b.box(shell, {0, 0, 2.629}, {16.38, 2.981, .412}, .151);
  for (double s : {-1., 1.}) {
    b.box(jade, {0, 1.441 * s, -.198}, {16.24, .145, .232}, .045);
    b.box(inox, {0, 1.426 * s, 2.289}, {16.305, .111, .348}, .017);
    b.box(ivory, {0, .861 * s, 2.382}, {16.264, .744, .171}, .069);
    b.box(lamp, {0, s * .663, 2.289}, {16.254, .113, .049}, .018);
    for (int j = 0; j < 6; j++)
      b.box(black, {0, (.93 + .038 * j) * s, 2.293}, {16.199, .018, .009});
    b.tube(inox, {-7.7, .672 * s, 2.069}, {7.7, .672 * s, 2.069}, .034, 24);
    for (double x : {-6.12, -2.87, 0., 2.87, 6.12}) {
      V q{x, .702 * s, .021};
      b.tube(inox, q, q + 2.366 * Z, .032, 24);
      for (double z : {.031, 2.273})
        b.tube(edge, q + z * Z, q + (z + .064) * Z, .073, 18);
      hose(b, inox, q + 1.51 * Z, q + V(0, .001, 2.), q + V(0, .674 * s, 2.163),
           .036);
    }
    for (int j = -13; j <= 13; j++) {
      if (std::abs(std::abs(j * .544) - 4.) < .876)
        continue;
      V pivot{.544 * j, .672 * s, 2.066};
      b.box(navy, pivot - .077 * Z, {.059, .073, .194}, .022);
      V top = pivot - .161 * Z;
      b.tube(ivory, top + V(-.101, 0, -.169), top + V(.101, 0, -.169), .017,
             16);
      for (double side : {-1., 1.})
        b.tube(ivory, top, top + V(.101 * side, 0, -.169), .017, 16);
    }
    for (double x : {-4., 4.}) {
      V p{x, 1.345 * s, 2.238};
      b.box(navy, p, {2.04, .125, .281}, .028);
      b.panel(sheet(Surface::RouteStrip), p - Y * (.069 * s), X * (1.973 * s),
              .234 * Z);
      b.box(gold, {x, 1.298 * s, .009}, {1.71, .103, .014});
      for (double sign : {-1., 1.}) {
        b.box(black, {x + .859 * sign, 1.412 * s, 1.058}, {.129, .164, 2.111});
        for (int k = 0; k < 9; k++)
          b.box(gold, {x + .859 * sign, 1.32 * s, .162 + k * .221},
                {.078, .021, .128});
      }
    }
    for (auto [x, w] : {std::pair{0., 6.24}, {-6.477, 3.167}, {6.477, 3.167}}) {
      b.box(shell, {x, 1.422 * s, .474}, {w, .139, .948}, .058);
      b.box(jade, {x, 1.49 * s, .672}, {w, .038, .22}, .015);
      b.box(black, {x, 1.416 * s, 2.061}, {w, .144, .127});
      b.box(inox, {x, 1.41 * s, .952}, {w, .147, .074});
      int n = x == 0 ? 4 : 2;
      for (int i = 0; i < n; i++) {
        double xx = x + ((i + .5) / n - .5) * w;
        b.panel(glass, {xx, 1.431 * s, 1.488}, (w / n) * s * X, 1.061 * Z);
        b.box(black, {xx - w / n * .5, 1.409 * s, 1.502}, {.079, .179, 1.144},
              .025);
      }
      b.box(edge, {x, 1.162 * s, .281}, {w - .302, .388, .237}, .051);
      for (int j = 0; j < 3 * n; j++) {
        V root{x + (j + .5 - 1.5 * n) * .484, 1.06 * s, .447};
        b.patch(seat, 16, 16, Z, [&](double u, double v) {
          double t = 2 * u - 1;
          return root + V{.238 * t, s * (.476 * v - .208),
                          .044 * t * t + .063 * pow(2 * v - 1, 2)};
        });
        b.patch(seat, 16, 18, -s * Y, [&](double u, double v) {
          double t = 2 * u - 1;
          return root +
                 V{.238 * t,
                   s * (.204 + .071 * v - .041 * t * t - .027 * sin(v * pi)),
                   .042 + v * (.443 - .021 * t * t)};
        });
        // Return lips meet the swept upholstery along its actual edge.
        b.patch(seat, 16, 8, -s * Y, [&](double u, double v) {
          double t = 2 * u - 1;
          return root + V{.238 * t, -s * (.208 + .026 * sin(pi * v)),
                          std::lerp(.044 * t * t + .063, -.051, v)};
        });
        b.patch(seat, 16, 8, Z, [&](double u, double v) {
          double t = 2 * u - 1;
          return root + V{.238 * t, s * std::lerp(.275 - .041 * t * t, .337, v),
                          .485 - .021 * t * t + .011 * sin(pi * v)};
        });
        for (double side : {-1., 1.}) {
          b.patch(seat, 16, 2, side * X, [&](double u, double v) {
            return root +
                   V{.238 * side, s * (.476 * u - .208),
                     std::lerp(-.051, .044 + .063 * pow(2 * u - 1, 2), v)};
          });
          b.patch(seat, 18, 2, side * X, [&](double u, double v) {
            return root + V{.238 * side,
                            s * std::lerp(.163 + .071 * u - .027 * sin(pi * u),
                                          .337, v),
                            .042 + .422 * u};
          });
        }
      }
    }
  }
  for (double x : {-5.71, 5.71})
    for (double i : {-.918, .918}) {
      V p{x + i, 0, -.681};
      b.tube(steel, p - Y, p + Y, .109);
      for (double side : {-1., 1.})
        b.tube(edge, p + .65 * side * Y, p + .82 * side * Y, .341, 32);
    }
  m.car = b.finish();
  for (double dx : {-.378, .378})
    b.box(black, {dx, 0, 1.048}, {.064, .071, 2.095});
  b.box(shell, {0, 0, .385}, {.77, .058, .766}, .024);
  b.box(jade, {0, 0, .669}, {.738, .069, .133});
  b.box(shell, {0, 0, 1.992}, {.777, .061, .196}, .021);
  b.panel(glass, {0, 0, 1.335}, .721 * X, 1.153 * Z);
  m.trainDoor = b.finish();
  for (int j = -6; j <= 6; j++) {
    double r = .87 + .043 * (j % 2);
    for (double s : {-1., 1.}) {
      b.box(charcoal, {j * .057, s * r, 1.146}, {.051, .15, 2.284}, .022);
      b.box(steel, {j * .057, s * 1.171, 1.124}, {.05, .517, 2.244});
    }
    b.box(charcoal, {j * .057, 0, 2.2}, {.05, 1.851, .33});
  }
  b.box(edge, {0, 0, -.04}, {.82, 2.81, .077});
  for (double side : {-1., 1.}) {
    b.box(inox, {side * .396, 0, 2.117}, {.136, 1.837, .146}, .063);
    for (double flank : {-1., 1.})
      b.box(inox, {side * .396, flank * .879, 1.072}, {.127, .137, 2.133},
            .052);
  }
  m.gangway = b.finish();
  // A shared cross section controls the raked windshield, gasket, shoulders and
  // nose mask.
  auto hull = [](double t, double z) {
    double curve = std::sqrt(1 - .988 * t * t);
    return V{7.921 + curve * (1.62 - .231 * pow(z - .68, 2)), 1.493 * t, z};
  };
  b.patch(shell, 72, 36, X,
          [&](double u, double v) { return hull(2 * u - 1, 3.04 * v - .346); });
  b.patch({{.029, .08, .106}, Surface::Tint}, 64, 25, X,
          [&](double u, double v) {
            double t = 2 * u - 1;
            return hull(t * (.822 - .046 * v),
                        .633 + .189 * t * t + v * (1.797 - .273 * t * t)) +
                   .033 * X;
          });
  for (double sign : {-1., 1.}) {
    for (int j = 0; j < 18; j++) {
      auto rimPoint = [&](int k) {
        double v = k / 18.;
        return hull(sign * (.827 - .046 * v), .818 + 1.537 * v) + .042 * X;
      };
      b.tube(inox, rimPoint(j), rimPoint(j + 1), .023);
    }
  }
  for (double z : {-.347, 2.693})
    b.patch(shell, 64, 4, z > 0 ? Z : -Z, [&](double u, double v) {
      auto a = hull(2 * u - 1, z);
      return V(std::lerp(7.821, a.x, v), a.y, z);
    });
  b.box(navy, {7.52, 0, 1.201}, {.149, 2.817, 2.395}, .067);
  b.panel(tint, {7.437, 0, 1.578}, -1.963 * Y, 1.069 * Z);
  for (double s : {-1., 1.}) {
    b.patch(jade, 22, 18, X, [&](double u, double v) {
      double t = .793 + .201 * u;
      return hull(t * s, .412 + .414 * u + v * (1.843 - .44 * u)) + .042 * X;
    });
    V p = hull(.68 * s, .426);
    b.box(black, p, {.386, .508, .294}, .111);
    for (double side : {-1., 1.}) {
      auto anchor = p + .117 * side * Y + .138 * X;
      b.tube(inox, anchor, anchor + .086 * X, .099, 28);
      b.tube(lamp, anchor + .09 * X, anchor + .107 * X, .077, 32);
    }
    auto base = hull(.437 * s, .861);
    b.beam(black, base + .064 * X, hull(.19 * s, 1.429) + .082 * X, .028, .038);
  }
  b.box(edge, {9.38, 0, -.271}, {.767, .536, .357}, .061);
  b.box(black, {9.175, 0, 2.106}, {.144, 1.244, .29}, .057);
  for (double side : {-1., 1.}) {
    auto root = hull(side * .678, .39);
    b.beam(lamp, root + .218 * X - .182 * Y, root + .211 * X + .181 * Y, .038,
           .041);
    b.beam(edge, hull(side * .529, .755) + .077 * X,
           hull(side * .75, 1.62) + .077 * X, .037, .038);
  }
  m.nose = b.finish();
  for (int i = 0; i < 2; i++)
    m.trainSigns[i].push_back(placard(i ? U"M1  HSR HUB" : U"M1  WORKS",
                                      {9.256, 0, 2.108}, 1.172 * Y, .216));
}
void bore(TransitModels &m) {
  B b;
  // Short rings remain independent of car yaw and are instanced along the
  // alignment.
  b.patch({{.188, .182, .17}, Surface::Concrete}, 48, 2, -Z,
          [](double u, double v) {
            double a = pi * (u - .5);
            return V{3.06 * (v - .5), 3.29 * sin(a), 1. + 3.46 * cos(a)};
          },
          {7, 2});
  for (double side : {-1., 1.}) {
    b.box(granite, {0, side * 3.29, -.27}, {3.06, .155, 2.65});
    b.box(inox, {0, .718 * side, -1.052}, {3.039, .081, .152});
    b.box(steel, {0, 1.415 * side, -.752}, {3.041, .103, .157});
    b.box(steel, {0, side * 3.23, .411}, {3.033, .16, .454});
    b.box({{.208, .268, .318}, Surface::TunnelLamp}, {0, side * 3.154, 1.377},
          {1.116, .145, .088}, .039);
    b.box(jade, {0, side * 3.121, .89}, {3.046, .099, .131});
  }
  b.box(granite, {0, 0, -1.451}, {3.089, 6.7, .39});
  for (int j = -2; j <= 2; j++)
    b.box(edge, {.598 * j, 0, -1.17}, {.268, 2.37, .124});
  for (int j = 0; j < 24; j++) {
    auto p = [](int i) {
      return V{0, 3.254 * cos(i * pi / 24), 1 + 3.42 * sin(i * pi / 24)};
    };
    b.beam(edge, p(j), p(j + 1), .134, .123);
  }
  b.box(black, {0, 3.11, 2.116}, {.284, .332, .579}, .061);
  b.tube(mint, {-.141, 3., 2.179}, {-.188, 3., 2.179}, .064, 18);
  m.tunnel = b.finish();
}
} // namespace
void TransitModels::subway() {
  station(*this);
  platformHall(*this);
  train(*this);
  bore(*this);
}
} // namespace omg::industrial
