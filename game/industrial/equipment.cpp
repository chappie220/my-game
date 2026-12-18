#include "game/industrial/fabrication.hpp"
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
constexpr Finish signalGreen{{.035, .581, .091}, Surface::Green};
void pendant(B &b, V c, Surface display) {
  using namespace shop;
  b.box(enamel, c, {.724, .192, 1.042}, .043);
  b.box(charcoal, c - .106 * Y, {.678, .058, .944}, .023);
  b.panel(sheet(display), c + V(0, -.139, .185), .589 * X, .451 * Z);
  for (int i = -4; i <= 4; i++)
    for (int j = 0; j < 3; j++)
      b.box(j       ? steel
            : i < 0 ? blue
                    : safety,
            c + V(.068 * i, -.145, -.097 - .065 * j), {.057, .029, .045});
  for (int i = 0; i < 4; i++) {
    V q = c + V(.133 * i - .091, -.126, -.367);
    b.tube(i == 0   ? lamp
           : i == 1 ? signalGreen
           : i == 2 ? red
                    : edge,
           q, q - .049 * Y, .042, 16);
  }
  V p = c + V(-.234, -.139, -.368);
  b.tube(safety, p, p - .021 * Y, .086, 24);
  b.tube(red, p - .022 * Y, p - .091 * Y, .058, 24);
  b.tube(inox, c + .516 * Z, c + .664 * Z, .027);
  for (int i = 0; i < 3; i++) {
    V a = c + (.66 + i * .099) * Z;
    b.tube(i == 0   ? signalGreen
           : i == 1 ? gold
                    : Finish{{.382, .011, .008}},
           a, a + .091 * Z, .057, 20);
  }
}
void hydraulic(B &b) {
  using namespace shop;
  Finish enamelGreen{{.129, .316, .276}, Surface::Enamel};
  b.box(edge, {0, 0, .19}, {5.194, 3.721, .38}, .026);
  b.box(enamelGreen, {0, 0, .58}, {5.038, 3.644, .672}, .039);
  b.box(enamelGreen, {0, 0, 4.794}, {5.065, 3.475, 1.187}, .092);
  b.box(mint, {0, 0, 4.251}, {5.323, 3.55, .214}, .038);
  b.box(edge, {0, 0, 5.407}, {5.48, 3.749, .156}, .031);
  for (int j = -3; j <= 3; j++) {
    b.box(mint, {j * .718, -1.766, 4.781}, {.157, .173, .878}, .026);
    b.box(mint, {j * .718, -1.8, .641}, {.096, .104, .542});
  }
  for (double s : {-1., 1.}) {
    b.box(enamelGreen, {s * 2.296, .166, 2.677}, {.446, 1.751, 3.69}, .085);
    for (double y : {-1.235, 1.235}) {
      V q{s * 1.93, y, 0};
      b.tube(inox, q + .782 * Z, q + 4.285 * Z, .185, 48);
      for (double z : {.9, 2.953, 3.445, 4.053}) {
        b.tube(edge, q + (z - .112) * Z, q + (z + .121) * Z, .283, 28);
        flange(b, q + z * Z, Z, .368, 8);
      }
      b.tube(edge, q + 5.403 * Z, q + 5.874 * Z, .289, 6);
      b.tube(inox, q + 5.746 * Z, q + 5.966 * Z, .185, 32);
    }
    V p{.876 * s, 0, 0};
    b.tube(inox, p + 3.447 * Z, p + 4.234 * Z, .348, 40);
    b.tube(enamelGreen, p + 5.393 * Z, p + 6.499 * Z, .499, 48);
    for (double h : {5.61, 6.374})
      flange(b, p + h * Z, Z, .588, 12);
    for (double x : {-.22, .022, .261}) {
      V a = p + V(x, -.347, 6.192), d = p + V(x, -1.471, 5.718);
      hose(b, inox, a, p + V(x, -1.471, 6.823), d, .047);
      b.tube(edge, d, d - .288 * Z, .056);
    }
    V post{s * 1.89, -1.712, .931};
    b.box(safety, post + 1.381 * Z, {.145, .137, 2.76}, .015);
    b.box(black, post + V(-.063 * s, -.066, 1.388), {.045, .033, 2.581});
    for (int j = 0; j < 26; j++)
      b.box(red, post + V(-.068 * s, -.087, .154 + .097 * j),
            {.031, .013, .023});
    for (double y : {-.88, -.59, -.3, .012}) {
      V a{2.61 * s, y, .892};
      b.tube(iron, a, a + 4.475 * Z, .059, 16);
      for (double h : {.32, 1.831, 3.717})
        b.box(steel, a + h * Z, {.185, .165, .081});
    }
    rail(b, {-2.61, s * 1.784, 5.457}, {2.61, s * 1.784, 5.457}, .957);
    rail(b, {s * 2.61, -1.784, 5.457}, {s * 2.61, 1.784, 5.457}, .957);
  }
  ladder(b, {-2.376, -1.891, 0}, .557, 6.469);
  b.box(enamelGreen, {0, 0, 3.214}, {4.44, 3.176, .631}, .047);
  for (double z : {2.718, .99}) {
    b.box(edge, {0, 0, z}, {3.225, 3.167, .297}, .037);
    for (int j = -4; j <= 4; j++) {
      auto p = V(.331 * j, -1.592, z);
      b.tube(black, p, p - .054 * Y, .067, 6);
      b.tube(inox, p - .049 * Y, p - .069 * Y, .037, 6);
    }
  }
  for (double z : {1.298, 2.402}) {
    b.box(inox, {0, 0, z}, {2.845, 2.672, .299}, .023);
    for (double x : {-1.093, 1.093})
      b.box(iron, {x, -1.348, z}, {.267, .132, .35}, .024);
  }
  b.box(edge, {0, 0, 1.469}, {2.523, 1.974, .096}, .027);
  b.patch(inox, 38, 12, Z, [](double u, double v) {
    return V{2.39 * u - 1.195, 2 * v - 1.,
             1.511 + .184 * sin(pi * u) * sin(pi * v) +
                 .068 * pow(sin(4 * pi * u), 4)};
  });
  for (int j = -5; j <= 5; j++)
    b.beam(black, {j * .252, -1.595, 3.01}, {.128 + j * .252, -1.595, 3.39},
           .046, .123);
  b.box(safety, {0, -1.59, 3.2}, {2.93, .008, .388});
  b.box(steel, {2.346, -1.611, .876}, {.156, .142, 1.68}, .019);
  // Manifold block and service drops on the accessible side of the press.
  b.box(edge, {2.617, -.872, 2.831}, {.198, 1.237, .389}, .028);
  for (int j = 0; j < 4; j++) {
    V tap{2.731, -1.304 + j * .289, 2.831};
    b.tube(inox, tap - .137 * X, tap + .044 * X, .084, 6);
    V end{2.61, -.88 + j * .29, 2.196};
    hose(b, black, tap + .044 * X, tap + V(.028, 0, -.459), end, .038);
    b.tube(inox, end - .065 * Z, end + .069 * Z, .073, 8);
  }
  for (int j = -6; j <= 6; j++)
    for (double z : {4.375, 5.196}) {
      V stud{j * .359, -1.752, z};
      b.tube(edge, stud + .021 * Y, stud - .163 * Y, .042, 6);
    }
  b.panel(sheet(Surface::Warning), {1.627, -1.605, 3.206}, .422 * X, .102 * Z);
  pendant(b, {2.329, -1.749, 1.931}, Surface::Panel);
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
  using namespace shop;
  Finish white{{.697, .721, .698}, Surface::Enamel},
      panel{{.033, .188, .236}, Surface::Enamel};
  b.box(navy, {.249, 0, .194}, {3.49, 2.873, .388}, .042);
  b.box(white, {.249, .84, 1.497}, {3.41, 1.191, 2.429}, .049);
  b.box(white, {.249, -.598, .599}, {3.417, 1.703, .454}, .039);
  b.box(steel, {.229, .223, 1.589}, {2.139, .089, 1.795});
  for (double s : {-1., 1.}) {
    double x = .23 + 1.415 * s;
    b.box(white, {x, -.493, 1.643}, {.574, 1.674, 2.086}, .057);
    for (int i = 0; i < 2; i++) {
      b.box(white, {x, -1.325, 1.203 + i * .962}, {.543, .091, .943}, .026);
      for (int j = 0; j < 4; j++)
        b.tube(steel, {x - .198 + .133 * j, -1.377, .849 + i * .961},
               {x - .198 + .133 * j, -1.389, .849 + i * .961}, .015, 6);
    }
    b.box(steel, {x - .306 * s, -.613, 1.54}, {.046, 1.581, 1.843});
    V door{.23 + s * .912, -1.337, 0};
    for (double z : {.894, 2.344})
      b.box(panel, door + z * Z, {.579, .124, .437}, .021);
    for (double k : {-.25, .25})
      b.box(panel, door + V(k, 0, 1.626), {.081, .117, 1.062}, .014);
    b.panel(glass, door + 1.626 * Z, .42 * X, 1.096 * Z);
    V p = door + V(-.184 * s, -.166, 1.19);
    b.tube(inox, p, p + .75 * Z, .027, 20);
    for (double z : {.021, .719})
      b.tube(edge, p + z * Z, p + z * Z + .123 * Y, .031);
  }
  b.box(edge, {.23, -.605, 2.624}, {2.214, 1.664, .174}, .022);
  b.box(lamp, {.23, -.992, 2.511}, {1.756, .129, .047}, .017);
  b.box(steel, {.23, -.194, 2.695}, {1.021, 1.08, .513}, .039);
  V tool{.23, -.729, 0};
  b.box(navy, tool + 2.226 * Z, {.477, .498, .541}, .041);
  for (int i = 0; i < 5; i++)
    b.tube(inox, tool + Z * (2. - .066 * i), tool + Z * (2.081 - .066 * i),
           .226 - .028 * i, 32);
  b.tube(edge, tool + Z * 1.471, tool + Z * 1.782, .044, 20);
  for (double s : {-1., 1.})
    for (int i = 0; i < 11; i++) {
      V p = tool +
            V(s * (.341 + .089 * sin(i * .38)), -.011 * i, 2.066 - .049 * i);
      b.tube(blue, p, p - .057 * Z, .041, 14);
      if (i == 10)
        b.tube(orange, p, p + V(-.138 * s, 0, -.067), .027);
    }
  V axis{-.618, -.509, 1.839};
  b.tube(steel, axis - .074 * X, axis + .074 * X, .481, 40);
  for (int j = 0; j < 14; j++) {
    V n = radial(X, j * pi / 7), a = axis + n * .421;
    b.tube(edge, a, a + n * .092, .059);
    b.tube(inox, a + n * .093, a + n * .186, .023);
  }
  flange(b, tool + .94 * Z, Z, .514, 16);
  b.tube(edge, tool + .819 * Z, tool + 1.016 * Z, .394, 48);
  for (int j = -3; j <= 3; j++) {
    double x = .103 * j;
    b.box(inox, tool + V(x, 0, 1.043), {.084, 2 * sqrt(.155 - x * x), .062});
  }
  b.box(navy, tool + Z * 1.107, {.606, .436, .086}, .019);
  for (double s : {-1., 1.})
    b.box(steel, tool + V(.206 * s, 0, 1.207), {.124, .392, .131}, .013);
  b.box(inox, tool + 1.26 * Z, {.291, .281, .257}, .03);
  flange(b, tool + V(0, -.148, 1.288), -Y, .112, 6);
  b.box(edge, {1.62, -1.237, 2.354}, {.531, .417, .149}, .024);
  b.tube(steel, {1.65, -1.297, 1.648}, {1.65, -1.297, 2.389}, .074);
  pendant(b, {1.574, -1.394, 1.721}, Surface::Axes);
  b.panel(sheet(Surface::Warning), {-1.189, -1.378, 1.865}, .43 * X, .113 * Z);
  b.box(black, {1.675, -1.422, .849}, {.151, .081, .392}, .029);
  b.tube(inox, {1.675, -1.456, .948}, {1.675, -1.501, .948}, .054, 24);
  for (int j = 0; j < 19; j++)
    rim(b, black, {1.675, -1.446, .649 - .022 * j}, Z, .046, .012, 16);
  hose(b, black, {1.675, -1.446, .244}, {1.675, -1.486, .091},
       {1.482, -1.339, .19}, .017);
  vents(b, {1.65, -1.393, .48}, .393, 5);
  b.box(steel, {-.821, -1.457, .535}, {1.082, .163, .214}, .017);
  V start{-1.192, -.32, .37}, end{-1.815, -.32, 1.228};
  b.beam(navy, start, end, .668, .37);
  b.tube(edge, start, end, .117, 28);
  b.box(iron, {-1.788, -.32, 1.218}, {.396, .719, .319}, .022);
  b.box(steel, {-1.688, -.32, .314}, {.563, 1.102, .56}, .048);
  for (double y : {-.676, .029})
    b.beam(steel, start + Y * y * .68, end + Y * y * .68, .041, .407);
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
  using namespace shop;
  Finish yellow{{.984, .537, .014}, Surface::Enamel};
  b.box(navy, {0, .566, .402}, {1.18, 2.15, .323}, .072);
  b.box(yellow, {0, 1.343, .854}, {1.398, 1.174, .79}, .14);
  // Wrap the iron counterweight around the rear steering axle.
  b.patch(yellow, 52, 21, Y, [&](double u, double v) {
    double a = pi * u;
    return V{(.827 + .051 * sin(pi * v)) * cos(a),
             1.318 + .815 * sin(a) + .053 * sin(pi * v), .467 + .862 * v};
  });
  b.box(charcoal, {0, 1.553, 1.293}, {1.467, .806, .159}, .074);
  b.box(black, {0, .692, .756}, {1.13, 1.742, .368}, .054);
  b.patch(rubber, 24, 24, Z, [](double u, double v) {
    return V{.739 * (u - .5), .447 + .716 * v,
             1.016 + .093 * pow(2 * u - 1, 4) + .058 * cos(2 * pi * v)};
  });
  b.box(black, {0, .816, .956}, {.746, .728, .12}, .047);
  b.box(rubber, {0, 1.122, 1.371}, {.716, .147, .823}, .063);
  b.patch(charcoal, 28, 18, -Y, [](double u, double v) {
    return V{.758 * (u - .5) * (.915 + .15 * sin(pi * v)),
             1.036 - .105 * pow(2 * u - 1, 4) + .041 * v, 1.061 + .661 * v};
  });
  b.tube(navy, {-.214, -.28, .756}, {-.214, .078, 1.39}, .068, 20);
  V wheel{-.214, .078, 1.389}, axis = normalize(V(0, .48, .87));
  rim(b, black, wheel, axis, .231, .022);
  for (int i = 0; i < 3; i++)
    b.tube(edge, wheel, wheel + .22 * radial(axis, i * 2 * pi / 3), .015);
  for (int j = 0; j < 3; j++) {
    V p{.319 + j * .09, .302, .907}, d = p + V(0, -.037 * j, .39 + .061 * j);
    b.tube(inox, p, d, .015);
    b.tube(black, d, d + .082 * Z, .033);
  }
  for (double s : {-1., 1.}) {
    for (double y : {-.172, 1.589}) {
      V p{.786 * s, y, .356}, n = X * s;
      b.patch(sheet(Surface::Tyre), 64, 18, -Y, [&](double u, double v) {
        double a = 2 * pi * u;
        return p + V((v - .5) * .314,
                     cos(a) * (.344 - .029 * pow(2 * v - 1, 6)),
                     sin(a) * (.344 - .029 * pow(2 * v - 1, 6)));
      });
      b.tube(rubber, p - .153 * X, p + .153 * X, .327, 48);
      for (int j = 0; j < 32; j++) {
        V a = radial(X, j * pi / 16);
        for (double sign : {-1., 1.})
          b.beam(rubber, p + .341 * a,
                 p + .341 * a + .139 * X * sign + .033 * cross(X, a), .043,
                 .033);
      }
      rim(b, rubber, p + .119 * n, n, .286, .047);
      b.tube(edge, p + .155 * n, p + .179 * n, .226, 40);
      rim(b, inox, p + .182 * n, n, .212, .013);
      flange(b, p + .174 * n, n, .152, 8, steel);
      b.tube(navy, p + .189 * n, p + .211 * n, .077, 20);
      b.patch(yellow, 35, 3, Z, [&](double u, double v) {
        double a = pi * (.061 + .875 * u);
        return p + V((v - .5) * .392, .402 * cos(a), .404 * sin(a));
      });
    }
    b.box(yellow, {s * .71, .735, .583}, {.252, .946, .581}, .055);
    b.box(edge, {s * .794, .719, .789}, {.336, .812, .072}, .017);
    for (int i = 0; i < 6; i++)
      b.box(black, {s * .911, .407 + i * .113, .829}, {.076, .066, .017});
    V a{s * .652, -.151, .789}, t{s * .652, .155, 2.298},
        d{s * .652, 1.55, 2.298};
    b.tube(edge, a, t, .064, 20);
    hose(b, edge, t, t + .153 * Z, t + .19 * Y + .153 * Z, .064);
    b.tube(edge, t + .19 * Y + .153 * Z, d - .165 * Y + .153 * Z, .064);
    hose(b, edge, d - .165 * Y + .153 * Z, d + .153 * Z, d, .064);
    b.tube(edge, d, d - 1.102 * Z, .064, 20);
    b.box(red, {s * .556, 1.947, 1.213}, {.216, .052, .118}, .018);
    b.box(navy, {s * .638, .053, 2.217}, {.244, .237, .182}, .042);
    b.box(lamp, {s * .638, -.067, 2.217}, {.191, .021, .113}, .009);
    for (double x : {.488, .612}) {
      V c{s * x, -.651, 1.498};
      b.box(edge, c, {.071, .163, 2.849});
      for (double y : {-.087, .087})
        b.box(steel, c + y * Y, {.127, .034, 2.856});
    }
    V jack{.386 * s, -.674, .266};
    b.tube(charcoal, jack, jack + 1.62 * Z, .067, 22);
    b.tube(inox, jack + 1.611 * Z, jack + 2.493 * Z, .041, 18);
    b.tube(edge, {.552 * s, .473, .74}, {.571 * s, -.366, 1.121}, .075);
    b.tube(inox, {.571 * s, -.366, 1.121}, {.601 * s, -.613, 1.23}, .046);
    b.tube(navy, {s * .211, -.71, 2.701}, {s * .397, -.71, 2.701}, .126, 24);
    for (int j = 0; j < 39; j++) {
      V r{s * .292, -.833, .537 + j * .055};
      for (double side : {-1., 1.})
        b.box(j % 2 ? edge : steel, r + side * .018 * X, {.012, .031, .067});
      b.tube(iron, r - .032 * X, r + .032 * X, .014, 8);
    }
    b.box(navy, {s * .447, -.94, .611}, {.119, .118, 1.069}, .018);
    b.box(iron, {s * .447, -1.632, .126}, {.126, 1.226, .081}, .012);
    b.box(edge, {s * .686, -.888, .846}, {.062, .085, 1.313});
  }
  for (int i = -3; i <= 3; i++)
    b.box(edge, {i * .192, .852, 2.442}, {.075, 1.161, .081}, .019);
  for (double y : {.317, 1.393})
    b.box(edge, {0, y, 2.44}, {1.334, .099, .103}, .019);
  b.tube(navy, {.531, 1.409, 2.47}, {.531, 1.409, 2.551}, .097);
  b.tube(amber, {.531, 1.409, 2.551}, {.531, 1.409, 2.696}, .071, 20);
  for (double z : {.364, .884, 1.463})
    b.box(edge, {0, -.89, z}, {1.439, .096, .096}, .017);
  for (int i = -4; i <= 4; i++)
    b.box(steel, {i * .138, -.883, 1.168}, {.027, .046, .585});
  for (double s : {-1., 1.}) {
    b.panel(sheet(Surface::Warning), {.554 * s, -.76, 2.223}, .15 * X,
            .092 * Z);
    b.box(navy, {.558 * s, .84, 1.322}, {.113, .406, .095}, .037);
    b.tube(edge, {.558 * s, .85, 1.336}, {.558 * s, .85, .744}, .033, 16);
    b.tube(charcoal, {.682 * s, -.247, 1.577}, {.682 * s, -.247, 1.851}, .022);
    b.tube(charcoal, {.682 * s, -.247, 1.786}, {.682 * s, -.568, 1.786}, .023);
    b.box(black, {.682 * s, -.24, 1.68}, {.18, .066, .266}, .031);
    b.box(inox, {.682 * s, -.206, 1.68}, {.153, .016, .227}, .007);
  }
  b.box(navy, {0, -.673, 2.891}, {1.351, .238, .123}, .024);
}
void vat(B &b) {
  using namespace shop;
  for (double x : {-.68, .68})
    for (double y : {-.66, .66}) {
      V p{x, y, 0};
      b.tube(inox, p, p + .994 * Z, .087, 20);
      flange(b, p + .026 * Z, Z, .152, 6);
    }
  b.tube(inox, Z * .945, Z * 3.584, 1.101, 80);
  dome(b, inox, Z * .964, 1.101, -.532);
  dome(b, inox, Z * 3.566, 1.101, .49);
  for (double z : {.981, 1.034, 3.49, 3.577})
    rim(b, inox, z * Z, Z, 1.101, .021, 64);
  b.tube(edge, .129 * Z, .47 * Z, .117, 24);
  V n = normalize(V(.39, -.92, 0)), right = cross(Z, n);
  V c = n * 1.173 + 2.01 * Z;
  b.tube(inox, c - .249 * n, c, .437, 48);
  flange(b, c, n, .506, 16);
  b.tube(steel, c + .053 * n, c + .083 * n, .343, 48);
  rim(b, inox, c + .088 * n, n, .339, .021);
  b.tube(inox, c - .394 * right + .108 * n, c + .394 * right + .108 * n, .025);
  for (double s : {-1., 1.}) {
    V p = c + s * .402 * right + .103 * n;
    b.tube(edge, p - .117 * Z, p + .117 * Z, .039);
    b.tube(inox, {s * .458, 0, 3.966}, {s * .458, 0, 4.292}, .078, 20);
  }
  b.box(inox, {0, 0, 4.283}, {1.227, .479, .125}, .029);
  flange(b, 4.19 * Z, Z, .219, 8);
  b.tube(edge, 4.263 * Z, 4.512 * Z, .191, 28);
  motor(b, {0, 0, 4.51}, .179, .447);
  for (double z : {1.288, 3.287}) {
    V q{1.08, -.774, z};
    b.tube(inox, q - X * .476, q, .05);
    flange(b, q, -Y, .091, 6);
  }
  b.tube(edge, {1.08, -.774, 1.278}, {1.08, -.774, 3.296}, .054, 20);
  b.tube({{.188, .578, .58}, Surface::Glass}, {1.08, -.774, 1.34},
         {1.08, -.774, 3.22}, .069, 20);
  for (int j = 0; j < 20; j++)
    b.box(ivory, {1.079, -.839, 1.421 + .091 * j},
          {j % 5 ? .028 : .069, .019, .013});
  ladder(b, {-1.059, -.727, 0}, .523, 4.38);
  for (double y : {-.27, .02, .31}) {
    b.box(steel, {-1.099, y, 3.672}, {.658, .239, .079});
  }
  rail(b, {-1.389, -.43, 3.72}, {-1.389, .49, 3.72}, .721, inox);
  b.tube(inox, {.647, 0, 3.611}, {.647, 0, 4.708}, .069, 28);
  hose(b, inox, {.647, 0, 4.708}, {.647, 0, 4.979}, {.984, 0, 4.979}, .069);
  b.tube(inox, {.984, 0, 4.979}, {1.357, 0, 4.979}, .069);
  for (double z : {3.957, 4.244, 4.607})
    rim(b, edge, {.647, 0, z}, Z, .078, .014);
  for (double s : {-1., 1.}) {
    V p{.373 * s, -1.227, .669};
    b.tube(inox, p, p + .684 * Y, .066, 24);
    b.bend(inox, p, p - .117 * Y, p - .117 * Y - .123 * Z, .066);
    b.tube(inox, p - .117 * Y - .122 * Z, p - .117 * Y - .537 * Z, .066, 24);
    for (double k : {.152, .389})
      flange(b, p - .117 * Y - k * Z, Z, .109, 6);
    b.tube(edge, p - .117 * Y - .271 * Z, p - .226 * Y - .271 * Z, .036);
    b.box(blue, p - .226 * Y - .271 * Z + .092 * s * X, {.236, .046, .049},
          .01);
  }
  // Sanitary return with a low point drain and paired clamp ferrules.
  V riser{-.69, -1.057, .888};
  b.tube(inox, riser, riser + 1.68 * Z, .048, 24);
  for (double z : {.14, 1.51}) {
    V elbow = riser + z * Z;
    b.tube(inox, elbow, elbow + .347 * Y, .046, 24);
    b.tube(edge, elbow, elbow - .106 * Y, .076, 20);
    for (double d : {-.042, .041})
      rim(b, inox, elbow + d * Z, Z, .071, .013, 24);
    b.box(blue, elbow - .131 * Y - .086 * X, {.232, .04, .042}, .009);
  }
  for (int i = 0; i < 5; i++)
    rim(b, inox, riser + Z * (.36 + i * .222), Z, .053, .012, 24);
  b.tube(inox, {-.409, -1.084, 2.99}, {-.409, -.925, 2.99}, .039, 18);
  dial(b, {-.409, -1.094, 2.99}, .16, .58);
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
