#include "game/industrial/models.hpp"
namespace omg::industrial {
namespace {
using B = Tooling;
constexpr Finish paint{{.082, .244, .295}}, mint{{.157, .421, .386}},
    pale{{.614, .653, .635}};
void legs(B &b, V p, double x, double y, double h) {
  for (double s : {-1., 1.})
    for (double t : {-1., 1.}) {
      V a = p + V{s * x, t * y, 0};
      b.box(navy, a + Z * h * .5, {.092, .092, h});
      b.tube(steel, a, a + .062 * Z, .098);
    }
}
void vents(B &b, V p, double w, int count) {
  for (int j = 0; j < count; j++)
    b.box(black, p + Z * (j * .054), {w, .026, .021});
}
void hmi(B &b, V p) {
  b.box(charcoal, p, {.56, .139, .604}, .045);
  b.panel(sheet(Surface::Panel), p - .072 * Y + .08 * Z, .471 * X, .271 * Z);
  for (int i = 0; i < 5; i++) {
    V a = p + V{-.173 + .086 * i, -.067, -.177};
    b.tube(i == 0 ? red : i == 1 ? amber : silver, a, a - .041 * Y, .029);
  }
}
void hydraulic(B &b) {
  b.box(navy, {0, 0, .34}, {5.45, 3.732, .68}, .062);
  for (double s : {-1., 1.}) {
    V p{2.186 * s, 0, 0};
    b.box(paint, p + Z * 3.21, {.97, 3.625, 5.39}, .115);
    for (double y : {-1.274, 1.274}) {
      V q{1.505 * s, y, .668};
      b.tube(silver, q, q + Z * 4.783, .147, 24);
      for (double z : {.68, 2.77, 4.77})
        b.tube(steel, {q.x, y, z}, {q.x, y, z + .314}, .23, 24);
    }
    for (int j = 0; j < 12; j++)
      b.box(steel, p + V{0, -1.819, 1.07 + .357 * j}, {.529, .087, .062});
    V ram{.806 * s, 0, 3.4};
    b.tube(silver, ram, ram + Z * 2.33, .325, 26);
    b.tube(charcoal, ram + 1.04 * Z, ram + 1.87 * Z, .482, 26);
    if (s > 0)
      for (double z : {5.56, 6.12})
        b.tube(steel, {-2.55, -1.838, z}, {2.55, -1.838, z}, .031);
  }
  b.box(mint, {0, 0, 5.734}, {5.57, 3.667, 1.41}, .131);
  b.box(steel, {0, 0, 6.559}, {4.521, 3.387, .312}, .045);
  b.box(gold, {0, 0, 3.433}, {3.34, 3.159, 1.137}, .069);
  for (int j = 0; j < 3; j++)
    b.box(j == 1 ? steel : charcoal, {0, 0, .824 + j * .215},
          {3.236, 2.115, .199}, .022);
  for (int j = 0; j < 9; j++)
    b.box(silver, {0, 0, 1.41 + j * .024}, {2.734, 1.932, .018});
  for (int j = 0; j < 12; j++)
    b.beam(black, {-1.57 + j * .26, -1.587, 2.925},
           {-1.418 + j * .26, -1.587, 3.186}, .016, .117);
  b.panel(sheet(Surface::Warning), {0, -1.593, 3.554}, 1.86 * X, .34 * Z);
  hmi(b, {2.169, -1.906, 1.624});
}
void coil(B &b) {
  legs(b, {}, 1.28, .858, 1.3);
  for (double s : {-1., 1.})
    b.box(navy, {s * 1.324, 0, .879}, {.38, 1.31, 1.66}, .101);
  b.tube(silver, {-1.665, 0, 1.447}, {1.665, 0, 1.447}, .286, 28);
  b.tube(steel, {-1.087, 0, 1.447}, {1.087, 0, 1.447}, 1.109, 52);
  for (double s : {-1., 1.})
    for (int j = 0; j < 14; j++) {
      double r = .397 + .052 * j;
      b.patch(silver, 48, 1, s * X, [&](double u, double v) {
        return V{1.096 * s, 0, 1.447} +
               (r + v * .039) *
                   (std::cos(2 * pi * u) * Y + std::sin(2 * pi * u) * Z);
      });
    }
  for (double y : {-1.1, -1.35})
    b.tube(steel, {-1.51, y, .716}, {1.51, y, .716}, .112, 20);
}
void conveyor(B &b, double length, bool belt) {
  legs(b, {}, length * .43, .757, .812);
  for (double s : {-1., 1.}) {
    b.box(steel, {0, s * .821, .741}, {length, .113, .239}, .019);
    for (int j = -3; j <= 3; j++)
      b.tube(silver, {length * j * .141, s * .876, .716},
             {length * j * .141, s * .876, .992}, .019);
    b.tube(silver, {-.48 * length, s * .876, .992},
           {.48 * length, s * .876, .992}, .024);
  }
  if (belt)
    b.box({{.024, .158, .118}}, {0, 0, .864}, {length, 1.512, .105}, .048);
  else
    for (double x = .11 - length / 2; x < length / 2 - .064; x += .189)
      b.tube(silver, {x, -.787, .818}, {x, .787, .818}, .085, 16);
}
void body(B &b) {
  conveyor(b, 5, false);
  b.box(silver, {0, 0, 1.094}, {3.86, 1.607, .27}, .098);
  for (double s : {-1., 1.}) {
    for (double x : {-1.215, 1.215})
      b.patch(steel, 24, 2, s * Y, [&](double u, double v) {
        return V{x + (.47 + .078 * v) * std::cos(pi * u), .817 * s,
                 1.11 + (.47 + .078 * v) * std::sin(pi * u)};
      });
    b.beam(silver, {-1.667, .77 * s, 1.285}, {-.902, .652 * s, 2.156}, .081,
           .083);
    b.beam(silver, {1.505, .77 * s, 1.31}, {.784, .652 * s, 2.156}, .079, .082);
    b.beam(steel, {-.902, .652 * s, 2.156}, {.784, .652 * s, 2.156}, .107,
           .092);
    b.beam(silver, {-.114, .737 * s, 1.19}, {-.114, .653 * s, 2.167}, .116,
           .075);
    b.box(silver, {-.125, .777 * s, 1.428}, {1.671, .114, .379}, .043);
    b.tube(blue, {-1.85, .967 * s, .3}, {1.85, .967 * s, .3}, .031);
  }
  b.patch(silver, 20, 16, Z, [](double u, double v) {
    return V{1.712 * u - .917, 1.32 * v - .66,
             2.181 - .182 * std::pow(v - .5, 2)};
  });
  for (double y : {-2.79, 2.79}) {
    for (double x : {-3.232, 0., 3.232})
      b.box(gold, {x, y, .807}, {.073, .068, 1.61});
    for (double z : {.144, 1.564})
      b.box(black, {0, y, z}, {6.491, .051, .049});
    b.patch({{.017, .022, .024}, Surface::Wire}, 1, 1, Y,
            [&](double u, double v) {
              return V{6.47 * u - 3.235, y, .144 + 1.42 * v};
            },
            {6.47, 1.42});
  }
}
void mill(B &b) {
  b.box(navy, {0, 0, .228}, {3.93, 2.97, .454}, .083);
  b.box(pale, {0, .682, 1.681}, {3.889, 1.617, 2.54}, .105);
  b.box(steel, {0, -.595, .72}, {3.76, 1.534, .559}, .051);
  for (double s : {-1., 1.}) {
    b.box(ivory, {1.486 * s, -.707, 1.696}, {.913, 1.475, 2.569}, .058);
    b.box(paint, {s * .519, -1.401, 1.172}, {1.019, .114, .484}, .031);
    b.box(paint, {s * .519, -1.401, 2.493}, {1.019, .114, .373}, .031);
    for (double x : {.055, .978})
      b.box(paint, {x * s, -1.401, 1.873}, {.104, .099, .976});
    b.panel(glass, {.517 * s, -1.413, 1.87}, .851 * X, .962 * Z);
    b.tube(steel, {s * .112, -1.492, 1.448}, {s * .112, -1.492, 2.176}, .033);
  }
  b.box(charcoal, {0, -.749, 2.797}, {2.146, 1.37, .363}, .034);
  b.box(lamp, {0, -.791, 2.594}, {1.56, .065, .032});
  b.tube(steel, {0, -.63, 2.667}, {0, -.63, 1.922}, .229, 24);
  b.tube(silver, {0, -.63, 1.925}, {0, -.63, 1.561}, .069, 24);
  b.bend(blue, {.38, -.623, 2.351}, {.41, -.68, 1.618}, {.08, -.696, 1.604},
         .032);
  b.tube(orange, {.083, -.696, 1.604}, {0, -.698, 1.557}, .031);
  for (int i = -4; i <= 4; i++)
    b.box(silver, {.196 * i, -.644, 1.079}, {.167, .92, .153});
  hmi(b, {1.473, -1.473, 1.793});
  vents(b, {-1.476, -1.457, .882}, .587, 8);
  b.box(charcoal, {0, -1.465, .42}, {2.55, .151, .287}, .048);
  for (int j = -9; j <= 9; j++)
    b.box(steel, {.128 * j, -1.544, .421}, {.084, .012, .197});
}
void lathe(B &b) {
  b.box(mint, {0, 0, .521}, {3.926, 1.783, .882}, .089);
  b.box(steel, {0, .661, 1.429}, {3.826, .359, 1.36}, .048);
  b.box(blue, {-1.421, 0, 1.433}, {1.008, 1.856, 1.393}, .067);
  b.tube(silver, {-.937, -.24, 1.485}, {-.41, -.24, 1.485}, .368, 32);
  b.tube(steel, {-.431, -.24, 1.485}, {1.302, -.24, 1.485}, .102, 24);
  for (double y : {-.55, .176})
    b.tube(silver, {-1, y, 1.047}, {1.848, y, 1.047}, .064);
  b.box(mint, {1.526, -.138, 1.288}, {.645, 1.04, .641}, .049);
  b.box(steel, {.303, -.617, 1.174}, {.698, .597, .311}, .029);
  hmi(b, {-1.433, -.927, 1.512});
  b.tube(charcoal, {.27, -.891, 1.208}, {.27, -1.029, 1.208}, .158, 24);
  b.tube(silver, {.27, -1.029, 1.208}, {.27, -1.041, 1.208}, .093, 24);
}
void rack(B &b) {
  for (int i = -3; i <= 3; i++) {
    for (double s : {-.839, .839}) {
      b.box(blue, {s, i * 1.962, 3.74}, {.093, .107, 7.48});
      b.box(orange, {s, i * 1.962, .17}, {.216, .245, .335});
    }
    for (int k = 0; k < 7; k++)
      b.beam(steel, {-.82, i * 1.962, .243 + k}, {.82, i * 1.962, 1.202 + k},
             .043, .047);
  }
  for (int j = 0; j < 6; j++) {
    double z = .246 + j * 1.237;
    for (double x : {-.843, .843})
      b.box(orange, {x, 0, z}, {.108, 11.879, .132});
    for (int k = -3; k < 3; k++) {
      V p{0, 1.962 * (k + .5), z};
      for (double a : {-.611, 0., .611})
        b.box(wood, p + V{0, a, .12}, {1.826, .166, .11});
      for (int i = -3; i <= 3; i++)
        b.box(wood, p + V{.251 * i, 0, .193}, {.188, 1.514, .041});
      Finish pack =
          (j + k) % 3 == 0 ? blue : Finish{{.524, .343, .168}, Surface::Fabric};
      b.box(pack, p + Z * .597, {1.59, 1.456, .763}, .021);
      for (double s : {-1., 1.}) {
        b.box(ivory, p + V{s * .804, 0, .702}, {.025, .38, .236});
        b.box(steel, p + V{0, s * .538, .6}, {1.611, .031, .794});
        b.box(black, p + V{s * .821, 0, .671}, {.011, .235, .028});
      }
    }
  }
}
void forklift(B &b) {
  b.box(charcoal, {0, .717, .498}, {1.623, 2.576, .481}, .126);
  b.box(gold, {0, 1.426, .923}, {1.699, 1.181, .927}, .264);
  b.box(navy, {0, 1.578, 1.364}, {1.611, .784, .158}, .064);
  vents(b, {0, 2.015, .757}, 1.038, 5);
  b.box(charcoal, {0, .862, 1.118}, {.749, .715, .194}, .075);
  b.box(black, {0, 1.166, 1.461}, {.741, .188, .752}, .086);
  b.tube(steel, {0, .061, .759}, {0, .373, 1.414}, .047);
  b.tube(rubber, {0, .371, 1.411}, {0, .37, 1.471}, .187, 20);
  for (double s : {-1., 1.}) {
    for (double y : {-.21, 1.51}) {
      V p{.772 * s, y, .349};
      b.tube(sheet(Surface::Tyre), p - X * .157, p + X * .157, .349, 32);
      b.tube(silver, p + s * .159 * X, p + s * .171 * X, .216, 24);
      b.tube(steel, p + s * .171 * X, p + s * .197 * X, .099, 16);
      for (int i = 0; i < 6; i++) {
        V q = p + .143 * (std::cos(i * pi / 3) * Y + std::sin(i * pi / 3) * Z);
        b.tube(charcoal, q + .171 * s * X, q + .199 * s * X, .022, 6);
      }
    }
    b.box(gold, {s * .7, .584, .734}, {.245, 1.843, .316}, .05);
    for (double y : {-.059, 1.233})
      b.beam(navy, {s * .702, y, .716}, {s * .641, y + .16, 2.234}, .095, .097);
    b.box(steel, {s * .59, -.62, 1.495}, {.149, .153, 2.915});
    b.box(silver, {s * .431, -.616, 1.199}, {.065, .074, 2.186});
    b.box(charcoal, {s * .42, -1.479, .118}, {.131, 1.482, .087}, .017);
    b.box(charcoal, {s * .42, -.804, .591}, {.127, .117, 1.012});
    b.tube(lamp, {s * .548, .035, 2.126}, {s * .548, -.048, 2.126}, .078);
  }
  b.box(gold, {0, .693, 2.316}, {1.561, 1.801, .165}, .077);
  b.tube(amber, {.503, 1.27, 2.4}, {.503, 1.27, 2.571}, .069);
  for (double z : {.424, .951, 2.852})
    b.box(steel, {0, -.681, z}, {1.395, .133, .158});
  b.tube(silver, {0, -.635, .22}, {0, -.635, 2.83}, .074);
  b.panel(sheet(Surface::Warning), {0, -.755, .952}, .718 * X, .134 * Z);
}
void vat(B &b) {
  legs(b, {}, .761, .76, .728);
  b.tube(silver, {0, 0, .671}, {0, 0, 3.701}, 1.166, 48);
  for (double z : {.76, 1.91, 3.628})
    b.tube(steel, {0, 0, z}, {0, 0, z + .075}, 1.19, 48);
  b.patch(silver, 44, 12, Z, [](double u, double v) {
    double a = pi * v * .497;
    return V{1.166 * std::cos(a) * std::cos(u * pi * 2),
             1.166 * std::cos(a) * std::sin(u * pi * 2),
             3.701 + .41 * std::sin(a)};
  });
  b.tube(steel, 4.09 * Z, 4.391 * Z, .284, 24);
  b.tube(blue, 4.385 * Z, 4.824 * Z, .208, 20);
  b.tube(silver, {.675, 0, 3.642}, {.675, 0, 4.693}, .081);
  b.bend(silver, {.675, 0, 4.693}, {.675, 0, 4.979}, {1.357, 0, 4.979}, .081);
  b.tube(silver, {0, -1, 1.28}, {0, -1.474, 1.28}, .071);
  b.tube(red, {0, -1.329, 1.29}, {0, -1.329, 1.639}, .036);
  b.box(blue, {0, -1.181, 2.522}, {.526, .034, .413}, .016);
  b.panel(sheet(Surface::Warning), {0, -1.201, 2.53}, .447 * X, .128 * Z);
}
} // namespace
Model equipment(industry::Machine kind) {
  using enum industry::Machine;
  B b;
  switch (kind) {
  case Press:
    hydraulic(b);
    break;
  case Coil:
    coil(b);
    break;
  case Welding:
    body(b);
    break;
  case Transfer:
    conveyor(b, 4.956, false);
    break;
  case Packing:
    conveyor(b, 5.917, true);
    for (double x : {-1.723, 1.723}) {
      b.box(ivory, {x, 0, 1.617}, {.93, 2.138, 1.294}, .078);
      b.box(glass, {x, -1.081, 1.626}, {.712, .046, .797}, .022);
      hmi(b, {x, -1.09, 2.094});
    }
    for (int i = -2; i <= 2; i++)
      b.box({{.46, .296, .139}}, {i * .487, 0, 1.164}, {.406, .61, .495}, .012);
    break;
  case Lift:
  case Carrier:
    for (double s : {-1., 1.}) {
      b.box(steel, {0, .681 * s, .816}, {3.791, .317, .11}, .012);
      b.box(blue, {0, s * 1.523, 1.974}, {.492, .431, 3.947}, .051);
      b.box(gold, {0, s * 1.525, .812}, {.516, .493, .432});
      for (double x : {-1.218, 1.218})
        b.beam(gold, {0, s * 1.521, .811}, {x, s * .613, .811}, .148, .126);
    }
    if (kind == Carrier) {
      b.box(steel, {0, 0, 4.629}, {5.894, .281, .294});
      for (double s : {-1., 1.})
        b.beam(steel, {0, 1.523 * s, 3.917}, {0, 0, 4.62}, .194, .144);
      for (double s : {-1., 1.}) {
        b.box(orange, {s * 1.342, 0, 4.365}, {.139, 2.514, .15}, .029);
        for (double side : {-1., 1.}) {
          b.box(orange, {s * 1.342, 1.177 * side, 2.553}, {.112, .126, 3.663},
                .024);
          b.box(gold, {s * 1.342, .916 * side, .717}, {.18, .663, .122}, .017);
        }
        b.box(gold, {1.342 * s, 0, 4.784}, {.547, .531, .213}, .031);
      }
    }
    break;
  case Rack:
    rack(b);
    break;
  case Forklift:
    forklift(b);
    break;
  case Mill:
    mill(b);
    break;
  case Lathe:
    lathe(b);
    break;
  case Vessel:
    vat(b);
    break;
  case Refrigeration:
  case Cabinet:
  case Lockers: {
    int n = kind == Refrigeration ? 4 : 5;
    double h = kind == Refrigeration ? 2.3 : 2.083;
    for (int i = 0; i < n; i++) {
      double x = (i - .5 * (n - 1)) * .681;
      b.box(pale, {x, 0, h * .5}, {.672, .816, h}, .025);
      b.box(navy, {x, -.431, h * .65}, {.579, .071, .469}, .018);
      b.panel(sheet(Surface::Warning), {x, -.473, h * .62}, .509 * X, .109 * Z);
      vents(b, {x, -.415, .331}, .522, 8);
      if (kind == Refrigeration) {
        b.tube(black, {x, -.456, 1.339}, {x, -.52, 1.339}, .302, 28);
        for (int k = 0; k < 8; k++) {
          double t = k * pi * .25;
          b.tube(silver, {x, -.53, 1.339},
                 {x + .283 * std::cos(t), -.53, 1.339 + .283 * std::sin(t)},
                 .019);
        }
      }
    }
    break;
  }
  case Compressor:
    b.tube(paint, {-1.24, 0, .765}, {1.24, 0, .765}, .65, 28);
    legs(b, {}, 1., .34, .55);
    b.box(steel, {0, 0, 1.542}, {1.607, .82, .448}, .058);
    vents(b, {0, -.427, 1.428}, 1.332, 5);
    break;
  case Transformer:
    b.box(steel, {0, 0, 1.24}, {3.16, 1.991, 2.37}, .071);
    for (int i = -9; i <= 9; i++)
      b.box(silver, {.18 * i, 0, 1.212}, {.063, 2.802, 1.875});
    for (double x : {-1., 0., 1.}) {
      b.tube(black, {x, 0, 2.41}, {x, 0, 3.765}, .094);
      for (int i = 0; i < 9; i++)
        b.tube(steel, {x, 0, 2.646 + i * .117}, {x, 0, 2.691 + i * .117}, .212,
               18);
    }
    break;
  case Gauge:
  case Desks:
  case Canteen: {
    bool gauge = kind == Gauge;
    legs(b, {}, 1., .544, .78);
    b.box(gauge ? charcoal : wood, {0, 0, .822}, {2.537, 1.376, .145}, .031);
    if (gauge) {
      b.box(ivory, {0, .441, 1.43}, {.271, .227, 1.17});
      b.beam(silver, {0, .441, 1.922}, {0, -.418, 1.922}, .126, .137);
      b.tube(black, {0, -.356, 1.9}, {0, -.356, 1.24}, .052);
    } else if (kind == Desks)
      hmi(b, {0, .31, 1.197});
    else
      for (double y : {-.991, .991}) {
        b.box(wood, {0, y, .45}, {2.448, .41, .093}, .019);
        for (double x : {-.934, .934})
          b.tube(steel, {x, y, 0}, {x, y, .41}, .042);
      }
    break;
  }
  case Container:
    b.box(navy, {0, 0, 1.294}, {6.068, 2.438, 2.588}, .026);
    for (int j = -16; j <= 16; j++)
      b.box(blue, {j * .178, 0, 1.292}, {.124, 2.494, 2.426}, .017);
    break;
  case StockBars:
    for (double x : {-2., 0., 2.})
      b.box(blue, {x, 0, 1.082}, {.117, .131, 2.164});
    for (int i = 0; i < 4; i++)
      for (int j = 1; j <= 5; j++) {
        double z = .314 + i * .46;
        b.tube(silver, {-2.546, -j * .131, z}, {2.546, -j * .131, z}, .064);
        if (j == 1)
          b.box(orange, {0, -.37, z - .109}, {4.61, .801, .092});
      }
    break;
  case Crane:
  case Station:
  case Pallet:
  case Tote:
    throw std::logic_error("use fitted crane or shared workshop asset");
  }
  return b.finish();
}
} // namespace omg::industrial
