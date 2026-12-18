#include "game/industrial/fabrication.hpp"
namespace omg::industrial {
namespace {
using namespace shop;
using B = Tooling;
constexpr Finish crimson{{.53, .044, .033}, Surface::Enamel},
    shale{{.231, .212, .183}, Surface::Stone},
    arch{{.748, .749, .752}, Surface::Enamel},
    smoked{{.047, .13, .167}, Surface::Tint};
void bogie(B &b, V o, int n) {
  b.box(charcoal, o + .843 * Z, {4.46, 2.561, .332}, .047);
  for (int i = 0; i < n; i++) {
    V a = o + V{(i - (n - 1) * .5) * (n == 3 ? 1.56 : 2.13), 0, .48};
    b.tube(steel, a - 1.267 * Y, a + 1.267 * Y, .123, 18);
    for (double s : {-1., 1.}) {
      V end = a + s * Y * .753;
      b.tube(inox, end - .119 * s * Y, end + .061 * s * Y, .48, 40);
      b.tube(iron, end - .136 * s * Y, end - .109 * s * Y, .507, 40);
      b.tube(black, end + .061 * s * Y, end + .088 * s * Y, .423, 40);
      b.tube(steel, end + .083 * s * Y, end + .152 * s * Y, .268, 28);
      b.box(charcoal, a + 1.162 * s * Y, {.603, .305, .576}, .061);
      flange(b, a + 1.32 * s * Y, s * Y, .21, 8, iron);
      for (double dx : {-.378, .378}) {
        V spring = a + 1.175 * s * Y + dx * X;
        b.tube(black, spring, spring + .318 * Z, .072);
        for (int k = 0; k < 5; k++)
          rim(b, edge, spring + Z * (.051 + k * .049), Z, .099, .022, 12);
      }
    }
  }
  for (double s : {-1., 1.})
    b.beam(iron, o - 2.056 * X + s * 1.238 * Y + .708 * Z,
           o + 2.056 * X + s * 1.238 * Y + .708 * Z, .31, .277);
}
void chassis(B &b, double l, bool engine) {
  b.box(iron, {0, 0, 1.271}, {2 * l, 3.046, .498}, .078);
  for (double s : {-1., 1.}) {
    bogie(b, {s * (l - 2.873), 0, 0}, engine ? 3 : 2);
    auto p = V{s * l, 0, .893};
    b.box(black, p + Z * .074, {.379, 2.949, .645}, .048);
    b.box(edge, p + X * s * .331, {.866, .506, .416}, .064);
    b.box(iron, p + X * s * .601 + Y * .127, {.321, .505, .439}, .057);
    for (double side : {-1., 1.}) {
      V port = p + s * .211 * X + side * .688 * Y;
      b.tube(crimson, port - .051 * s * X, port + .176 * s * X, .071);
      hose(b, black, port + .159 * s * X, port + .46 * s * X - .881 * Z,
           port + .371 * side * Y - .23 * Z, .047);
    }
  }
}
void diesel(B &b) {
  chassis(b, 9, true);
  b.box(navy, {0, 0, .843}, {5.02, 2.803, 1.036}, .143);
  b.box(crimson, {0, 0, 2.798}, {17.324, 2.241, 2.631}, .153);
  b.box(navy, {0, 0, 4.036}, {17.635, 2.278, .735}, .193);
  for (double s : {-1., 1.}) {
    b.box(crimson, {s * 7.407, 0, 2.264}, {3.167, 3.132, 1.513}, .244);
    b.box(crimson, {s * 7.175, 0, 3.684}, {3.092, 3.069, 1.581}, .32);
    b.box(charcoal, {s * 7.245, 0, 4.291}, {2.989, 3.146, .438}, .194);
    b.box(crimson, {s * 7.335, 0, 4.364}, {3.036, 3.111, .296}, .146);
    V head = V{8.926 * s, 0, 0};
    b.box(iron, head + V(s * .167, 0, .594), {.239, 2.901, .585}, .041);
    for (int j = -8; j <= 8; j++) {
      V bolt = head + V(s * .296, .157 * j, 1.121);
      b.tube(steel, bolt, bolt + s * .045 * X, .036, 6);
    }
    for (double side : {-1., 1.}) {
      auto a = head + V(s * .108, side * 1.16, 2.921);
      b.tube(inox, a, a - side * .752 * Y, .021);
      b.tube(inox, a, a - X * .239 * s, .023);
      for (double dx : {5.753, 6.437}) {
        b.tube(ivory, {s * dx, side * 1.616, 1.434},
               {s * dx, side * 1.616, 3.102}, .032);
        b.tube(inox, {s * dx, side * 1.616, 3.1}, {s * dx, side * 1.422, 3.1},
               .027);
      }
      for (double z : {1.961, 2.607, 3.251}) {
        b.box(edge, {s * 6.381, side * 1.575, z}, {.062, .056, .158});
      }
      b.box(black, {s * 6.106, side * 1.566, 3.572}, {.491, .043, .709}, .021);
      b.box(edge, {s * 8.324, side * 1.672, 3.744}, {.249, .099, .419}, .04);
      b.beam(steel, {s * 8.24, side * 1.507, 4.012},
             {s * 8.343, side * 1.702, 3.868}, .037, .037);
    }
    b.box(crimson, head - .226 * s * X + 4.347 * Z, {.82, .994, .564}, .178);
    for (double side : {-1., 1.}) {
      V pan = head + side * .681 * Y;
      auto face = [&](double y, double z) {
        return pan +
               V(s * (.162 - .267 * (z - 3.) + .039 * (1. - 2.31 * y * y) -
                      .041 * (z - 3.5) * (z - 3.5)),
                 y, z);
      };
      for (int k = 0; k < 2; k++) {
        double w = k ? .581 : .632, h = k ? .472 : .533;
        b.patch(k ? Finish{{.009, .019, .027}, Surface::RailGlass} : black, 32,
                24, X * s, [&](double u, double v) {
                  return face(w * (2 * u - 1), 3.476 + h * (2 * v - 1)) +
                         .026 * s * k * X;
                });
      }
      for (double flank : {-1., 1.}) {
        b.tube(inox, face(flank * .613, 2.967) + s * .019 * X,
               face(flank * .613, 3.988) + s * .019 * X, .019, 12);
        for (int i = 0; i < 6; i++) {
          auto p = face(.613 * flank, 3.03 + i * .177) + .018 * s * X;
          b.tube(steel, p, p + .015 * s * X, .011, 8);
        }
      }
      b.beam(black, face(-.542, 3.04) + .074 * s * X,
             face(.191, 3.479) + .072 * s * X, .039, .038);
      b.beam(black, face(-.206, 3.489) + .063 * s * X,
             face(.489, 3.44) + .066 * s * X, .047, .027);
      b.beam(ivory, head + .076 * s * X + 2.16 * Z,
             head + .076 * s * X + side * 1.329 * Y + 2.82 * Z, .148, .127);
      V lampBase = head + 1.834 * Z + 1.03 * side * Y;
      b.box(black, lampBase, {.245, .689, .371}, .084);
      for (double t : {-.153, .153}) {
        auto a = lampBase + t * Y + .084 * s * X;
        b.tube(inox, a, a + .091 * s * X, .142, 32);
        auto projector = [&](V p, double r) {
          V axis = s * X;
          b.tube(black, p, p + .038 * axis, r, 40);
          rim(b, inox, p + .033 * axis, axis, r * .892, .009, 36);
          rim(b, steel, p + .046 * axis, axis, r * .642, .007, 36);
          b.patch({{.702, .794, .929}, Surface::TunnelLamp}, 32, 10, axis,
                  [&](double u, double v) {
                    double angle = v * 1.538;
                    return p + axis * (.037 + .047 * sin(angle)) +
                           radial(axis, u * 2 * pi) * (.561 * r * cos(angle));
                  });
        };
        projector(a + .091 * s * X, .122);
        auto q = head + t * Y + 4.361 * Z;
        if (side < 0) {
          b.tube(black, q, q + .216 * s * X, .146, 28);
          projector(q + .217 * s * X, .139);
        }
      }
      b.box({{.038, .064, .083}, Surface::RailGlass},
            {7.284 * s, 1.543 * side, 3.565}, {1.764, .049, .876}, .021);
      b.box(ivory, {7.213 * s, 1.57 * side, 2.848}, {2.99, .039, .137});
      for (int k = 0; k < 4; k++)
        b.box(inox, {5.312 * s, 1.428 * side, .493 + .283 * k},
              {.77, .316, .05});
      for (int k = 0; k < 5; k++) {
        auto p = head + V{.31 * s, (.62 + .146 * k) * side, .639};
        b.beam(gold, p, p + side * .192 * Y + .278 * Z, .066, .069);
      }
    }
    b.box(inox, {0, 1.532 * s, 1.367}, {17.596, .092, .092});
    rail(b, {-5.641, 1.479 * s, 1.501}, {5.641, 1.479 * s, 1.501}, 1.129,
         ivory);
    for (int k = 0; k < 10; k++) {
      auto p = V{-4.84 + k * 1.075, s * 1.133, 2.422};
      b.box(crimson, p, {1.04, .102, 1.725}, .042);
      b.box(black, p + .06 * s * Y + .081 * Z, {.078, .038, .292});
      b.box(black, p + .052 * s * Y + 1.202 * Z, {1.039, .062, .609});
      for (int j = 0; j < 9; j++)
        b.box(steel, p + .09 * s * Y + Z * (.96 + j * .059),
              {1.014, .026, .017});
    }
    for (int j = 0; j < 4; j++)
      b.box(edge, {s * (.66 + 1.09 * j), 0, 4.427}, {.881, 1.69, .209}, .055);
  }
}
void wagon(B &b) {
  chassis(b, 6.2, false);
  for (double s : {-1., 1.}) {
    b.beam(rust, {-6., s * 1.407, 3.745}, {6., s * 1.407, 3.745}, .146, .135);
    b.box(iron, {0, s * 1.398, 2.77}, {11.986, .103, 1.989});
    b.box(iron, {s * 5.928, 0, 2.753}, {.127, 2.809, 2.003});
    for (int i = 0; i < 12; i++) {
      auto p = V{-5.76 + i * 1.044, s * 1.48, 1.764};
      b.beam(rust, p, p + Z * 1.912, .123, .113);
      for (double z : {.218, 1.55})
        b.tube(steel, p + Z * z, p + .112 * s * Y + Z * z, .043, 8);
    }
    ladder(b, {5.308 * s, -1.611, 1.192}, .491, 2.741);
  }
}
void terminal(TransitModels &m) {
  B b;
  for (double side : {-1., 1.}) {
    double inner = side > 0 ? 1.944 : 7.144;
    b.box({{.514, .498, .455}, Surface::Tile},
          {0, side * (inner + 18.65) * .5, -.628},
          {218., 18.65 - inner, 1.256});
    for (int j = 0; j < 7; j++)
      b.box(gold, {0, side * (inner + .711 + j * .077), .012},
            {217.84, .044, .023});
    b.box(edge, {0, side * inner, -.52}, {218, .137, 1.039});
    b.box(lamp, {0, side * (inner - .082), -.237}, {217, .039, .046});
  }
  auto archPoint = [](double x, double t) {
    return V{x, 19.68 * t, 8.482 + 6.822 * (1 - t * t)};
  };
  for (int i = -5; i <= 10; i++) {
    double x = 8. * i;
    for (double side : {-1., 1.}) {
      V base{x, side * 12.5, 0};
      b.tube(arch, base, base + Z * 6.52, .434, 36);
      b.tube(edge, base, base + Z * .72, .487, 36);
      for (double v : {.427, .844}) {
        auto end = archPoint(x, v * side);
        b.tube(arch, base + Z * 5.432, end, .261, 24);
        b.tube(steel, end - .991 * Z, end, .336);
      }
      b.box(lamp, {x, side * 9.73, 9.991}, {.178, 6.527, .167});
      for (double d : {7., 12.})
        b.tube(edge, {x, d * side, 10},
               {x, d * side, archPoint(x, d / 19.68).z}, .054);
    }
    for (int k = -18; k < 18; k++) {
      auto p = archPoint(x, k / 18.), q = archPoint(x, (k + 1) / 18.);
      b.tube(arch, p, q, .153, 16);
      b.tube(arch, p - .887 * Z, q - .887 * Z, .107, 12);
      b.tube(arch, p, q - .887 * Z, .064);
      if (i < 10) {
        b.tube(steel, p, p + 8. * X, .057, 10);
        b.panel(k % 6 == 0 || std::abs(k) > 12 ? arch : glass,
                p + .5 * (q - p) + 4. * X + .048 * Z, 8. * X, q - p);
      }
    }
  }
  for (int k = -12; k <= 12; k++) {
    double y = 1.547 * k, h = archPoint(-40, y / 19.68).z;
    b.box(steel, {-40, y, h * .5}, {.193, .131, h});
    b.box(smoked, {-40.22, y, h * .5}, {.21, 1.511, h - .18});
    for (int j = 0; j < 5; j++)
      b.box(arch, {-40, y, h * (j + .1) / 5}, {.28, 1.54, .081});
  }
  b.box(arch, {-39.61, 0, 6.427}, {1.771, 38.21, 1.572});
  b.box(navy, {-39.63, 0, 3.354}, {1.481, 37.85, 5.203});
  for (int j = -7; j <= 7; j++) {
    b.box(glass, {-38.757, j * 2.323, 2.542}, {.099, 2.166, 4.943});
    b.box(inox, {-38.667, j * 2.323 + 1.132, 2.544}, {.161, .129, 5.026});
  }
  for (double x : {6., 34., 60.}) {
    for (double y : {3.5, 10.1})
      b.tube(inox, {x, y, 5.327}, {x, y, archPoint(x, y / 19.68).z}, .046);
    b.box(black, {x, 6.8, 4.848}, {.434, 8.82, 1.157}, .059);
  }
  // Glazed concourse, benches, airside lighting and overhead contact equipment.
  for (double side : {-1., 1.}) {
    for (int j = -5; j < 7; j++) {
      if (side > 0 && j == 2)
        continue; // Plaza access
      V p{8. * j + 4, side * 18.411, 0};
      b.box(edge, p + Z * .29, {7.893, .23, .571});
      b.box(inox, p + Z * 1.113, {7.961, .083, .078});
      b.panel(glass, p + Z * .778, 7.963 * X, .669 * Z);
      for (int k = 0; k <= 3; k++)
        b.tube(inox, p + X * (2. * k - 3.), p + X * (2. * k - 3.) + Z * 1.111,
               .041, 12);
      for (int k = 0; k < 5; k++) {
        V base{p.x + (k - 2.) * .529, side * 14.613, .437};
        b.box(edge, base, {.518, .569, .107}, .041);
        b.box(inox, base + .257 * side * Y + .264 * Z, {.514, .088, .545},
              .041);
        b.tube(steel, base, base - .439 * Z, .036, 10);
      }
      b.beam(steel, p + Z * 8.232, p + 8. * X + Z * 8.232, .186, .286);
    }
  }
  b.box(lamp, {-38.644, 0, 6.907}, {.176, 36.462, .087});
  b.box(steel, {-38.431, 0, 4.78}, {.327, 37.164, .293});
  // Check-in islands under a floating soffit at the terminal end of the stub.
  for (double side : {-1., 1.}) {
    V p{-32.7, side * 8.4, 0};
    b.box(edge, p + Z * 4.231, {11.94, 10.9, .213}, .082);
    for (int i = 0; i < 17; i++)
      b.box(i % 4 == 0 ? lamp : wood, p + V(0., .611 * (i - 8), 4.032),
            {11.91, .24, .214}, .031);
    for (int i = -2; i <= 2; i++) {
      V a = p + V(-3., i * 1.481, 0.);
      b.box(navy, a + Z * 1.001, {1.18, 1.318, 2.02}, .097);
      b.box(teal, a + Z * 1.882, {1.22, 1.271, .217}, .041);
      b.box(lamp, a + Z * 1.79, {1.228, 1.257, .024});
      b.panel(sheet(Surface::RailMap), a + .598 * X + Z * 1.406, .952 * Y,
              .468 * Z);
      b.box(edge, a + .627 * X + Z * .917, {.288, 1.097, .171}, .044);
    }
    for (int i = -3; i <= 3; i++) {
      V q = p + V(5., 1.174 * i, 0);
      b.box(inox, q + Z * .5, {1.81, .277, 1.012}, .117);
      b.box(black, q + Z * 1.006, {1.712, .276, .051}, .025);
      b.box(red, q + .721 * X + Z * .766, {.418, .288, .06});
      b.panel(glass, q + Z * .922, .681 * X, 1.76 * Z);
    }
  }
  m.hsr = b.finish();
  m.hsr.push_back(
      placard(U"HSR GRAND CONCOURSE", {-38.689, 0, 6.152}, 15.986 * Y, 1.131));
  for (double x : {6., 34., 60.})
    for (double s : {-1., 1.})
      m.hsr.push_back(
          placard(std::u32string(U"HSR ") + transport::Network::hsrLabel,
                  {x + .229 * s, 6.8, 4.848}, 8.619 * s * Y, 1.029));
}
} // namespace
void TransitModels::railway(const transport::Network &n) {
  B b;
  diesel(b);
  locomotive = b.finish();
  wagon(b);
  hopper = b.finish();
  chassis(b, 6.2, false);
  emptyFlat = b.finish();
  chassis(b, 6.2, false);
  b.box({{.125, .235, .315}, Surface::Rib}, {0, 0, 2.701},
        {11.85, 2.421, 2.484}, .05);
  for (double s : {-1., 1.})
    for (int i = 0; i <= 39; i++)
      b.box(edge, {-5.83 + .296 * i, s * 1.22, 2.691}, {.046, .088, 2.332});
  flat = b.finish();
  for (int j = 0; j < 545; j++) {
    auto rnd = [&](int k) { return geology::fraction(j * 27 + k); };
    V p{10.82 * rnd(1) - 5.41, 2.11 * rnd(2) - 1.055, 3.571 + .18 * rnd(3)};
    for (int k = 0; k < 5; k++)
      triangle(b, oxide, p + .287 * radial(Z, k * 2 * pi / 5),
               p + .287 * radial(Z, (k + 1) * 2 * pi / 5),
               p + Z * (.127 + .324 * rnd(7)), Z);
  }
  b.box(oxide, {0, 0, 3.44}, {11.564, 2.595, .465});
  ore = b.finish();
  for (double x = n.mineX - 72; x < n.warehouseX + 65; x += 3.) {
    auto p = transport::freightPose(x), q = transport::freightPose(x + 3.);
    b.beam(shale, p.origin - .51 * Z, q.origin - .51 * Z, 5.38, .487);
    for (double s : {-.718, .718}) {
      b.beam(iron, p.world({0, s, -.131}), q.world({0, s, -.131}), .13, .19);
      b.beam(inox, p.world({0, s, -.033}), q.world({0, s, -.033}), .073, .067);
    }
    for (int k = 0; k < 5; k++)
      b.box(edge, p.world({.597 * k, 0, -.213}), {.223, 2.873, .131}, 0,
            p.axes);
    if (p.origin.z > 1.3 && int(x - n.mineX) % 15 == 0)
      b.tube(shale, {x, p.origin.y, -.5}, p.origin - .615 * Z, .477, 18);
  }
  for (double x : {n.mineX - 19, n.warehouseX - 39}) {
    auto f = transport::freightPose(x);
    for (double s : {-1., 1.}) {
      auto foot = f.origin + 4.28 * s * Y;
      b.box(edge, foot + 4.02 * Z, {.5, .51, 8.14});
      shop::rail(b, foot + 6.831 * Z - 3.4 * X, foot + 6.831 * Z + 3.44 * X,
                 1.092);
    }
    b.box(rust, f.origin + 8.22 * Z, {5.521, 9.042, 1.216}, .091);
    b.box(iron, f.origin + 6.597 * Z, {3.61, 3.68, 2.135}, .097);
  }
  for (double x : {n.mineX - 19, n.warehouseX - 39}) {
    auto o = transport::freightPose(x).origin;
    for (double s : {-1., 1.}) {
      auto p = o + 4.28 * s * Y;
      b.box(shale, {p.x, p.y, p.z * .5 - .029}, {1.293, 1.311, p.z + .156});
      b.box(gold, p + V(0, 0, 6.754), {7.431, 1.192, .174});
      for (double a : {-2.64, 2.64}) {
        b.box(edge, p + V(a, 0, (7.346 - p.z) * .5), {.287, .261, 7.458 + p.z});
        b.box(shale, {p.x + a, p.y, .131}, {.964, .942, .383});
        b.beam(steel, p + V(a, 0, 4.26), p + V(0, 0, 6.814), .195, .183);
      }
      ladder(b, {p.x + 2.984, p.y + .317, 0}, .624, 7.663 + p.z);
    }
    for (int k = -4; k <= 4; k++)
      b.box(iron, o + V(2.817, k * .911, 8.222), {.159, .107, 1.442});
  }
  siding = b.finish();
  // Receiving store behind the tippler, with a belt transfer and discrete ore
  // banks.
  b.box({{.5, .54, .577}, Surface::Rib}, {-38, -53, 7.72}, {89, 18.78, 15.445});
  b.box(navy, {-38, -53, 15.29}, {90.6, 20.91, .844});
  for (int i = 0; i <= 11; i++) {
    V p{5.31 - 7.892 * i, -43.531, 0};
    b.box(edge, p + 7.63 * Z, {.447, .56, 15.3});
    if (i < 11) {
      b.box(tint, p + V(-3.94, 0, 11.626), {7.562, .186, 2.481});
      for (int j = 0; j < 5; j++)
        b.box(steel, p + V(-.742 - 1.57 * j, .134, 11.629),
              {.139, .128, 2.565});
      b.box(shale, p + V(-3.94, .069, 1.053), {7.519, .257, 2.115});
    }
  }
  for (int i = 0; i < 3; i++) {
    V p{-16. - i * 9., -39.44, 0};
    b.beam(steel, p, p + Z * 6.632, .287, .261);
    b.beam(edge, p - 2.15 * X + Z * 3.64, p + Z * 5.892, .118, .13);
  }
  V belt{-39, -30, 9.364}, feed{-16, -40, 6.46};
  b.beam(edge, belt, feed, 1.744, .369);
  for (double s : {-1., 1.})
    b.beam(gold, belt + .929 * s * Y, feed + .929 * s * Y, .105, .573);
  for (int i = 0; i < 100; i++) {
    V p = glm::mix(belt, feed, i / 100.);
    b.tube(steel, p - .916 * Y + .23 * Z, p + .916 * Y + .23 * Z, .107, 12);
  }
  for (int j = 0; j < 1800; j++) {
    auto sample = [&](int i) { return geology::fraction(j * 97 + i); };
    double a = 2 * pi * sample(2), r = sqrt(sample(3)), h = 3.61 * (1 - r),
           w = .207 + .416 * sample(19);
    auto p = V{-4. + 7.662 * r * cos(a), -38.413 + 3.994 * r * sin(a), h};
    for (int i = 0; i < 5; i++)
      triangle(b, j % 4 ? oxide : iron, p + w * radial(Z, i * 2 * pi / 5),
               p + w * radial(Z, (i + 1) * 2 * pi / 5), p + Z * w, Z);
  }
  b.box(navy, {-11., -43.068, 13.928}, {13.27, .313, 1.465}, .061);
  b.box(amber, {-11., -42.893, 13.225}, {13.13, .045, .031});
  // Shoulder slopes continuously into the apron. Coarse broken ballast
  // carries the same section along the entire receiving straight.
  for (double side : {-1., 1.}) {
    b.patch(shale, 4, 1, Z, [&](double t, double u) {
      return V(-77. + 138 * t, -30 + side * (2.421 + 1.115 * u),
               .352 - .35 * u);
    });
    for (int i = 0; i < 14200; ++i) {
      auto noise = [&](int k) { return geology::fraction(73 * i + k); };
      double u = noise(1) * 2.16 - 1.16, h = .039 + .081 * noise(2);
      V a{-59. + 105 * noise(3), -30 + side * (2.421 + 1.1 * u),
          .353 - .35 * std::max(u, 0.)};
      for (int k = 0; k < 4; k++)
        triangle(b,
                 i % 5 == 0   ? Finish{{.277, .236, .187}}
                 : i % 3 == 0 ? Finish{{.135, .128, .119}}
                              : shale,
                 a + h * radial(Z, k * pi / 2 + u),
                 a + h * radial(Z, (k + 1) * pi / 2 + u), a + Z * h * .748, Z);
    }
  }
  warehouse = b.finish();
  warehouse.push_back(placard(U"F01 ORE   /   RECEIVING",
                              {-11., -42.901, 13.928}, -12.88 * X, 1.243));
  terminal(*this);
}
} // namespace omg::industrial
