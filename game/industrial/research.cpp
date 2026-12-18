#include "game/industrial/models.hpp"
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
  }
  V p{0, 17., 0};
  b.tube(navy, p, p + .53 * Z, 2.55, 48);
  b.tube(silver, p + .51 * Z, p + 4.9 * Z, 1.734, 64);
  for (int j = 0; j < 10; j++) {
    double z = .644 + .459 * j;
    b.tube(j % 3 ? steel : teal, p + z * Z, p + (z + .181) * Z, 1.94, 48);
    b.tube(cyan, p + (z + .183) * Z, p + (z + .214) * Z, 1.89, 48);
  }
  for (int i = 0; i < 12; i++) {
    double a = i * pi / 6;
    V t = p + 2.06 * V(cos(a), sin(a), 0);
    b.tube(navy, t + .26 * Z, t + 5.1 * Z, .089);
    b.tube(silver, t + 4.82 * Z, t + 5.25 * Z, .151, 6);
  }
  b.tube(steel, p + 4.975 * Z, p + 5.204 * Z, 2.28, 56);
  b.tube(blue, p + 5.206 * Z, p + 6.195 * Z, 1.117, 48);
  for (double s : {-1., 1.}) {
    b.tube(silver, p + V(s * .49, 0, 6.14), p + V(s * .49, 0, 7.8), .143);
    b.bend(orange, p + V(s * 2, 0, 1.53), p + V(s * 3.92, 0, 1.53),
           p + V(s * 3.92, 0, 0), .157);
  }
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
    if (above) {
      for (int j = 0; j < 6; j++) {
        double x = s * (1.614 + .949 + j * 1.884);
        b.panel(glass, {x, 0, h * .5}, 1.884 * X, h * Z);
        b.box(navy, {x - .942 * s, 0, h * .5}, {.083, .22, h});
        b.box(silver, {x - .942 * s, -.119, h * .5}, {.047, .053, h});
      }
      b.box(concrete, {9.923 * s, -.31, h * .5}, {.983, .745, h}, .046);
    }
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
  main.box(navy, {0, 11.5, 13.38}, {26.753, 23.68, .349}, .048);
  for (double x : {-7., 7.}) {
    main.box(steel, {x, 14.5, 14.3}, {5.32, 4.44, 1.486}, .067);
    for (int j = 0; j < 9; j++)
      main.box(black, {x, 12.23, 13.798 + .136 * j}, {4.938, .072, .062});
  }
  institute = main.finish();
  institute.push_back(
      placard(U"R01 MATERIALS RESEARCH", {0, -.495, 8.45}, 9.52 * X, .622));
  for (int i = -2; i <= 5; i++) {
    B b;
    storey(b, i, i == 3 ? 11. : 4.4);
    auto &m = levels[i + 2];
    m = b.finish();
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
