#include "game/industrial/fabrication.hpp"
namespace omg::industrial {
namespace {
using namespace shop;
using B = Tooling;
constexpr Finish paint{{.015, .132, .157}, Surface::Coat},
    freightRed{{.468, .094, .034}, Surface::Enamel};
void tyre(B &b, V hub, double s) {
  auto n = X * s;
  b.patch(sheet(Surface::Tyre), 64, 18, -Y, [&](double u, double v) {
    double a = u * 2 * pi;
    return hub + V{.157 * sin(pi * (v - .5)),
                   .521 * cos(a) * (1. - .172 * pow(2 * v - 1, 8)),
                   .521 * sin(a) * (1. - .172 * pow(2 * v - 1, 8))};
  });
  b.tube(black, hub - .149 * X, hub + .149 * X, .443, 48);
  b.tube(silver, hub + .15 * n, hub + .165 * n, .319, 48);
  rim(b, inox, hub + .16 * n, n, .321, .032, 56);
  for (int j = 0; j < 10; j++) {
    V t = hub + .166 * n + .244 * radial(n, j * pi / 5);
    b.tube(black, t, t + .012 * n, .043, 16);
  }
  flange(b, hub + .167 * n, n, .182, 10);
  b.tube(edge, hub + .176 * n, hub + .223 * n, .113, 24);
}
void container(B &b, V o, double len) {
  b.box(freightRed, o + 1.264 * Z, {2.427, len, 2.528}, .037);
  for (double s : {-1., 1.}) {
    for (double y = .112; y < len; y += .296)
      b.box(freightRed, o + V(s * 1.217, y - len / 2, 1.262),
            {.071, .132, 2.414}, .024);
    for (double z : {.077, 2.47})
      b.box(iron, o + V(1.208 * s, 0, z), {.126, len, .127}, .014);
    for (double t : {-1., 1.}) {
      auto p = o + V(s * 1.16, t * len * .49, 0);
      b.box(rust, p + 1.25 * Z, {.138, .198, 2.528});
      for (double z : {.084, 2.421})
        b.box(iron, p + z * Z, {.165, .262, .165}, .021);
    }
    for (double x : {.297, .895}) {
      V a = o + V(x * s, -len * .5 - .044, .078);
      b.tube(steel, a, a + 2.357 * Z, .031, 12);
      b.box(inox, a + .647 * Z, {.357, .121, .046});
    }
  }
}
void tractor(B &b, V o, bool glazed) {
  b.box(edge, o + V(0, 3.14, .819), {1.787, 6.217, .366}, .066);
  b.box(paint, o + V(0, 1.334, 1.654), {2.478, 2.534, .994}, .137);
  // The roof fairing rises gently to the trailer. A second radius wraps the
  // windshield and grille back around the A pillars.
  b.patch(paint, 58, 22, Z, [&](double u, double v) {
    double t = 2 * u - 1;
    return o + V{1.206 * t, .24 + v * 2.321,
                 3.354 + .569 * sin(v * pi * .5) - .119 * pow(t, 6)};
  });
  for (double s : {-1., 1.}) {
    for (double y : {1.4, 4.485, 5.741, 12.54, 13.721, 14.91})
      tyre(b, o + V(s * 1.069, y, .523), s);
    V p = o + V(s * 1.068, 1.4, .523);
    b.patch(paint, 42, 6, Z, [&](double u, double v) {
      return p + V{.396 * (v - .5), .601 * cos(u * pi), .603 * sin(u * pi)};
    });
    for (double y : {4.485, 5.741})
      b.box(navy, o + V(s * 1.048, y, 1.106), {.389, 1.133, .081}, .03);
    b.box(inox, o + V(.984 * s, 3.211, .762), {.46, 1.124, .725}, .109);
    for (double y : {2.922, 3.533})
      b.box(edge, o + V(.985 * s, y, .76), {.483, .059, .735}, .024);
    for (int j = 0; j < 3; j++)
      b.box(steel, o + V(s * 1.093, .406, .46 + j * .237), {.271, .616, .103},
            .039);
    b.box(paint, o + V(1.162 * s, 2.339, 2.864), {.154, .454, 1.884}, .072);
    // Stepped aero skirts, door reveals, weatherstrips and the sill return.
    if (!glazed)
      b.box(black, o + V(1.162 * s, 1.367, 2.649), {.109, 1.703, 1.273}, .049);
    b.box(paint, o + V(s * 1.219, 1.355, 1.644), {.081, 1.551, .855}, .033);
    for (double z : {1.184, 1.272})
      b.box(edge, o + V(s * 1.245, 1.371, z), {.046, 1.566, .041}, .017);
    b.box(black, o + V(s * 1.264, 1.926, 1.893), {.043, .299, .112}, .019);
    b.box(inox, o + V(s * 1.288, 1.929, 1.915), {.025, .238, .042}, .011);
    for (double y : {.612, 2.127})
      b.box(black, o + V(1.262 * s, y, 1.612), {.011, .019, .751});
    for (double z : {1.611, 1.672, 1.733})
      b.box(black, o + V(s * 1.254, 2.366, z), {.044, .239, .033}, .012);
    b.box(edge, o + V(1.229 * s, 1.379, 2.213), {.071, 1.553, .036}, .011);
    if (glazed) {
      b.panel(glass, o + V(s * 1.204, 1.367, 2.649), s * 1.647 * Y, 1.211 * Z);
      for (double y : {.554, 1.779, 2.169})
        b.box(rubber, o + V(s * 1.197, y, 2.693), {.084, .081, 1.171}, .023);
      auto seat = o + V(s * .631, 1.436, 2.198);
      b.box(charcoal, seat, {.63, .683, .213}, .081);
      b.box(rubber, seat + V(0, .346, .391), {.636, .158, .866}, .074);
      b.box(charcoal, seat + V(0, .345, .901), {.481, .195, .243}, .073);
      b.box(navy, o + V(s * .624, .832, 3.184), {1.128, .055, .271}, .021);
      b.box(steel, o + V(s * .624, .801, 3.06), {1.051, .017, .022});
      for (int i = 0; i < 6; ++i)
        b.tube({{.107, .157, .185}, Surface::Fabric},
               o + V(1.063 * s, 1.768 + i * .057, 2.158),
               o + V(1.052 * s, 1.644 + i * .074, 3.221), .041, 16);
    } else
      b.box(tint, o + V(1.189 * s, 1.367, 2.649), {.062, 1.611, 1.188}, .027);
    b.box(paint, o + V(s * 1.204, 1.402, 3.386), {.091, 2.249, .303}, .031);
    b.patch(paint, 22, 6, X * s, [&](double u, double v) {
      double height = 3.235 + .569 * sin(u * pi * .5);
      return o + V{1.206 * s, .24 + u * 2.321, std::lerp(3.111, height, v)};
    });
    b.box(paint, o + V(s * 1.163, .491, 2.66), {.118, .257, 1.283}, .046);
    b.box(paint, o + V(s * 1.21, 1.371, 2.175), {.062, 1.686, .236}, .029);
    for (double y : {.554, 2.176})
      b.box(navy, o + V(s * 1.241, y, 1.836), {.012, .025, .574});
    b.box(paint, o + V(s * 1.049, .329, 1.581), {.395, .622, 1.029}, .117);
    for (double z : {1.32, 1.442, 1.564})
      b.box(navy, o + V(s * .989, .008, z), {.301, .056, .059}, .017);
    b.beam(paint, o + V(1.167 * s, .18, 2.023), o + V(1.167 * s, .367, 3.336),
           .123, .104);
    b.beam(charcoal, o + V(1.205 * s, .19, 2.132), o + V(1.408 * s, .17, 2.391),
           .053, .064);
    b.box(amber, o + V(1.272 * s, .655, 1.277), {.041, .178, .061}, .017);
    auto mirror = o + V(1.409 * s, .17, 2.731);
    b.bend(black, mirror + .365 * Z, mirror + .532 * Z,
           mirror + .532 * Z - .252 * s * X, .042);
    b.box(navy, mirror, {.266, .218, .759}, .083);
    b.box(black, mirror - .151 * Z, {.271, .223, .049}, .018);
    b.box(inox, mirror + .109 * Y, {.211, .032, .647}, .015);
    b.box(amber, o + V(s * 1.238, .276, 1.331), {.039, .169, .064});
  }
  if (glazed) {
    b.box(charcoal, o + V(0, .527, 2.174), {2.216, .76, .211}, .091);
    b.box(navy, o + V(0, 2.52, 2.724), {2.34, .07, 1.331});
    b.box(steel, o + V(0, 1.34, 3.294), {2.29, 2.172, .041});
    auto hub = o + V(.584, .872, 2.449);
    auto axis = normalize(V(0, .83, .61));
    rim(b, black, hub, axis, .259, .027, 40);
    for (int j = 0; j < 3; j++)
      b.beam(black, hub, hub + .24 * radial(axis, j * 2 * pi / 3), .04, .033);
    b.tube(rubber, hub - .38 * axis, hub, .062, 22);
    b.box(black, o + V(-.487, .391, 2.35), {.354, .059, .226}, .015);
  }
  b.patch(glazed ? glass : tint, 54, 14, -Y, [&](double u, double v) {
    double t = u * 2 - 1;
    return o + V{1.186 * t, .019 + .211 * v + .151 * pow(t, 4),
                 2.059 + 1.277 * v - .063 * t * t};
  });
  // Rain gutter and lower chrome crease follow the raked windshield.
  for (int j = 0; j < 28; j++) {
    auto foot = [&](int k) {
      double u = k / 14. - 1.;
      return o + V{1.185 * u, -.026 + .15 * pow(u, 4), 2.061 - .066 * u * u};
    };
    b.tube(black, foot(j), foot(j + 1), .033);
    b.tube(inox, foot(j) - .056 * Z, foot(j + 1) - .056 * Z, .019);
  }
  b.box(paint, o + V(0, .302, 3.329), {2.47, .526, .23}, .091);
  b.patch(paint, 58, 6, Y, [&](double u, double v) {
    double t = u * 2 - 1;
    return o +
           V{1.206 * t, 2.561, std::lerp(1.151, 3.923 - .119 * pow(t, 6), v)};
  });
  b.box(navy, o + V(0, .097, 3.202), {2.311, .18, .097}, .033);
  for (double x : {-.917, -.419, .419, .917})
    b.box(amber, o + V(x, .078, 3.351), {.186, .047, .04}, .017);
  for (double x : {-.703, .329}) {
    auto p = o + V{x, .012, 2.081};
    b.beam(black, p, p + .417 * X + .263 * Z, .022, .031);
    b.beam(black, p + .061 * X + .244 * Z, p + .697 * X + .266 * Z, .038, .018);
  }
  b.box(paint, o + V(0, .322, .747), {2.487, .659, .911}, .112);
  b.box(black, o + V(0, -.003, .346), {2.36, .196, .142}, .043);
  for (int j = 0; j < 5; j++) {
    double z = .576 + j * .278, w = .571 + .067 * j;
    b.box(navy, o + V(0, .061, z), {w * 1.92, .194, .241}, .052);
    for (int k = -12; k <= 12; k++)
      b.box(charcoal, o + V(k * w * .071, -.045, z), {.029, .037, .18});
    for (double s : {-1., 1.}) {
      auto start = o + V(0, -.084, z + .039);
      b.beam(edge, start, start + V(s * w, .001, .061), .074, .068);
      b.beam(black, start + V(s * w, 0, .071),
             start + V(s * (w - .063), .002, -.151), .076, .06);
      b.beam(inox, o + V(0, -.124, z + .076), o + V(s * w, -.07, z + .139),
             .028, .031);
    }
  }
  b.box(edge, o + V(0, -.061, .419), {.634, .061, .178}, .023);
  b.panel(sheet(Surface::Plate), o + V(0, -.094, .419), X * .562, Z * .139);
  for (double s : {-1., 1.}) {
    auto p = o + V(s * .993, -.036, .769);
    b.box(navy, p, {.47, .17, .536}, .068);
    for (double x : {-.101, .101}) {
      V v = p + X * x;
      b.tube(inox, v, v - .096 * Y, .096, 24);
      b.tube(lamp, v - .098 * Y, v - .11 * Y, .061, 20);
    }
    for (double z : {-.162, .147})
      b.box(z < 0 ? amber : lamp, p + V(0, -.094, z), {.393, .027, .041}, .011);
    b.box(edge, o + V(s * 1.079, 9.258, .779), {.089, 5.131, .423});
    for (int j = 0; j < 13; j++)
      b.box(j % 2 ? ivory : freightRed, o + V(s * 1.13, 6.962 + .386 * j, .834),
            {.052, .37, .117});
  }
  b.box(iron, o + V(0, 9.592, 1.218), {2.511, 12.57, .196});
  container(b, o + V(0, 9.594, 1.319), 12.33);
}
void crane(B &b) {
  for (double x : {19.65, 35.55}) {
    b.box(steel, {x, 24, .051}, {.161, 35, .105});
    for (double s : {-1., 1.}) {
      auto a = V{x, 21 + 2.427 * s, .467};
      b.box(edge, a, {.979, 2.533, .722}, .067);
      b.beam(safety, a, {x, 21, 9.647}, .782, .646);
      b.beam(gold, a + Z * .44, {x, 21, 9.624}, .667, .871);
    }
    b.box(gold, {x, 21, 4.044}, {.771, 3.49, .193});
  }
  b.box(gold, {27.6, 21, 9.8}, {17.23, 1.559, 1.309}, .072);
  for (int j = -9; j <= 9; j++)
    b.box(safety, {27.6 + j * .873, 20.189, 9.778}, {.073, .065, 1.296});
  rail(b, {19, 20.28, 10.47}, {36.18, 20.28, 10.47}, 1.087);
  ladder(b, {19.65, 18.31, .83}, .52, 9.79);
  b.box(edge, {24.1, 21, 8.971}, {2.143, 1.527, .541}, .046);
  for (double x : {23.68, 24.52})
    b.tube(black, {x, 21, 8.92}, {x, 21, 6.99}, .035);
  b.box(gold, {24.1, 21, 6.92}, {1.43, .423, .476}, .032);
  rim(b, edge, {24.1, 21, 6.419}, Y, .319, .064);
}
} // namespace
Model roadHauler() {
  B b;
  tractor(b, {}, true);
  return b.finish();
}
void Models::stockyard() {
  B b;
  tractor(b, {25, 13, -.003}, false);
  crane(b);
  V mast{18.277, 12.73, 0};
  b.tube(steel, mast, mast + 7.95 * Z, .094, 18);
  b.box(edge, mast + .324 * Z, {.431, .459, .648}, .048);
  b.beam(steel, mast + 7.59 * Z, mast + V(.359, -.218, 8.13), .092, .102);
  b.box(navy, mast + V(.346, -.195, 8.13), {.379, .91, .289}, .033);
  b.box(lamp, mast + V(.346, -.195, 7.98), {.332, .841, .036}, .014);
  for (int i = 0; i < 3; i++)
    container(b, {34., 32. + i * .02, 2.536 * i}, 10.2);
  for (int k = 0; k < 3; k++) {
    for (double side : {-.732, .732}) {
      V skid{31.547 + side, 13. + 1.981 * k, .066};
      b.box(wood, skid, {.243, 1.791, .13}, .012);
      for (double end : {-.637, .637})
        b.box(wood, skid + Y * end + Z * .154, {.231, .27, .192}, .017);
    }
    V p{31.547, 13. + 1.981 * k, 1.056};
    b.tube(iron, p - 1.244 * X, p + 1.244 * X, .889, 56);
    for (double s : {-1., 1.}) {
      b.tube(black, p + 1.245 * s * X, p + 1.26 * s * X, .303, 36);
      for (int j = 0; j < 10; j++)
        rim(b, steel, p + 1.248 * s * X, X, .34 + .058 * j, .018, 48);
    }
    for (double x : {-.853, .853})
      rim(b, edge, p + x * X, X, .9, .025, 48);
  }
  b.box({{.59, .634, .669}, Surface::Rib}, {25, 33.14, 4.21},
        {11.29, 8.21, 8.42});
  b.box(black, {25, 29.01, 2.62}, {4.258, .42, 5.243}, .128);
  for (double s : {-1., 1.})
    b.box(edge, {25 + s * 2.27, 28.83, 2.67}, {.389, .63, 5.39}, .068);
  b.box(steel, {25, 27.71, 5.726}, {9.8, 3.18, .234});
  for (int i = 0; i < 5; i++) {
    V lampPost{38., 10.63 + i * 8., 0};
    b.tube(steel, lampPost, lampPost + 9.214 * Z, .084, 18);
    for (double j : {-.352, .352}) {
      auto p = lampPost + V{0, j, 9.166};
      b.box(navy, p, {.179, .672, .483}, .064);
      b.box(lamp, p - X * .094, {.039, .544, .39}, .017);
    }
    b.box({{.48, .461, .427}, Surface::Concrete}, lampPost + .431 * Z,
          {.599, .611, .862}, .045);
  }
  for (int j = 0; j < 3; j++)
    container(b, {37.36, 17.416, 2.533 * j}, 11.12);
  for (int j = 0; j < 370; j++) {
    auto rng = [&](int k) { return geology::fraction(57 * j + k); };
    double a = rng(1) * 2 * pi, r = sqrt(rng(3)), h = 3.41 * (1 - r);
    auto p = V{34. + 3.45 * r * cos(a), 23.5 + 2.791 * r * sin(a), h + .077};
    double size = .124 + .38 * rng(7);
    auto tip = p + V{.07, -.11, size * (.57 + rng(27))};
    for (int k = 0; k < 6; k++) {
      auto q = p + size * radial(Z, k * pi / 3),
           t = p + size * radial(Z, (k + 1) * pi / 3);

      triangle(b, oxide, q, t, tip, Z);
      triangle(b, iron, q, t, p - size * Z, -Z);
    }
  }
  freight = b.finish();
  freight.push_back(
      placard(U"D04  INBOUND STEEL", {25, 28.922, 6.786}, 7.52 * X, .842));
}
} // namespace omg::industrial
