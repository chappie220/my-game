#include "game/industrial/models.hpp"
namespace omg::industrial {
namespace {
using namespace transport;
constexpr double w = halfWidth, l = halfLength, shoulder = l - .49,
                 r = tyreRadius, arch = r + .065;
constexpr Finish window{{.14, .29, .33}, Surface::SolarGlass},
    skirt{{.091, .114, .13}, Surface::Weathered},
    fabric{{.095, .284, .285}, Surface::Fabric};
void tyre(Tooling &b) {
  auto radial = [](double u) {
    return X * std::cos(2 * pi * u) + Z * std::sin(2 * pi * u);
  };
  b.patch(sheet(Surface::Tyre), 72, 28, -X, [&](double u, double v) {
    double t = v * 2 - 1;
    return r * (1 - .397 * std::pow(t, 8)) * radial(u) +
           .135 * std::sin(pi * t * .5) * Y;
  });
  b.tube(steel, -.093 * Y, .093 * Y, .266, 48);
  for (double s : {-1., 1.}) {
    auto n = Y * s;
    b.tube({{.49, .52, .53}}, n * .093, n * .111, .258, 52);
    for (int i = 0; i < 10; i++) {
      V p = .196 * radial(.1 * i);
      b.tube(black, p + n * .109, p + n * .115, .034, 16);
      p = .125 * radial(.1 * i + .05);
      b.tube(charcoal, p + n * .109, p + n * .118, .021);
      b.tube(silver, p + n * .118, p + n * .145, .016, 6);
    }
    b.patch(silver, 64, 8, n, [&](double u, double v) {
      return (.227 + .041 * v) * radial(u) +
             (.113 + .026 * v + .009 * std::sin(pi * v)) * n;
    });
    b.tube(steel, .108 * n, .153 * n, .091, 28);
    b.tube(silver, .154 * n, .161 * n, .069, 28);
    for (double a : {.269, .31, .372})
      b.patch(a < .3 ? silver : black, 64, 3, n, [&](double u, double v) {
        return (a + .012 * v) * radial(u) +
               ((a < .3 ? .142 : .136) + .003 * std::sin(pi * v)) * n;
      });
  }
}
void seat(Tooling &b, V p) {
  auto shell = [&](double u, double v) {
    double t = 2 * u - 1;
    return p + V{-.172 - .129 * v + .056 * t * t + .042 * std::sin(pi * v),
                 .216 * t * (1. - .13 * v * v),
                 .047 + .604 * v - .046 * std::pow(t, 6)};
  };
  for (double s : {-1., 1.}) {
    b.patch(s < 0 ? charcoal : fabric, 18, 14, s * X,
            [&](double u, double v) { return shell(u, v) + .043 * s * X; });
    b.patch(charcoal, 1, 12, s * Y, [&](double u, double v) {
      return shell(s > 0 ? 1 : 0, v) + .086 * (u - .5) * X;
    });
    b.patch(s < 0 ? black : fabric, 16, 14, s * Z, [&](double u, double v) {
      double t = 2 * v - 1;
      return p + V{.468 * (u - .5), .222 * t,
                   .052 * s + .046 * t * t - .036 * std::sin(pi * u)};
    });
    b.tube(charcoal, p + V{-.248, .177 * s, .56}, p + V{-.261, .177 * s, .686},
           .023);
    b.bend(charcoal, p + V{-.261, .177 * s, .686}, p + V{-.27, .175 * s, .757},
           p + V{-.27, .10 * s, .757}, .023);
  }
  b.box(charcoal, p + V{0, 0, -.018}, {.485, .452, .125}, .052);
  b.patch(fabric, 18, 9, -X, [&](double u, double v) {
    return shell(u, .67 + .33 * v) - .045 * X;
  });
  b.patch(charcoal, 16, 2, Z, [&](double u, double v) {
    return shell(u, 1.) + .086 * (v - .5) * X;
  });
  b.tube(charcoal, p + V{-.27, -.1, .757}, p + V{-.27, .1, .757}, .023);
  b.tube(steel, p - .44 * Z, p - .06 * Z, .051);
  b.tube(black, p - .44 * Z, p - .42 * Z, .108);
}
void cabin(Tooling &b) {
  constexpr Finish vinyl{{.146, .16, .171}, Surface::Vinyl};
  b.box(vinyl, {0, 0, .298}, {7.77, 1.53, .084});
  b.box(ivory, {0, 0, 2.551}, {7.62, 1.215, .113}, .034);
  for (double x : {-2.435, -.741, .953, 2.647}) {
    b.box(steel, {x, 0, 2.489}, {1.526, .631, .026}, .01);
    for (int i = -8; i <= 8; i++)
      b.box(charcoal, {x, .032 * i, 2.472}, {1.486, .016, .009});
  }
  b.box(charcoal, {3.846, 0, .723}, {.384, 2.333, .817}, .082);
  b.box(charcoal, {3.864, 0, 1.083}, {.336, 2.269, .092}, .042);
  b.box(charcoal, {3.867, 0, 2.449}, {.325, 2.32, .241}, .055);
  for (double s : {-1., 1.}) {
    double y = s * .995;
    for (auto [a, e] : {std::pair{-3.85, axles[0] - .55},
                        std::pair{axles[0] + .55, axles[1] - .55},
                        std::pair{axles[1] + .55, 3.86}})
      b.box(vinyl, {(a + e) / 2, y, .289}, {e - a, .46, .102});
    for (double x : axles) {
      b.box(charcoal, {x, s * .823, .587}, {1.13, .125, .615}, .058);
      b.box(charcoal, {x, s * .985, .939}, {1.16, .458, .164}, .076);
      b.box(rubber, {x, s * .844, .988}, {1.12, .127, .081}, .039);
      for (double sign : {-1., 1.})
        b.box(charcoal, {x + sign * .524, s * .99, .61}, {.086, .43, .61}, .04);
    }
    b.box({{.306, .338, .365}}, {-.643, s * 1.161, 1.047}, {5.894, .087, .141},
          .028);
    b.box(gold, {-.142, s * .421, .343}, {6.87, .024, .005});
    for (double x : seatRows)
      seat(b, {x, s * .68, .78});
    b.box(charcoal, {0, s * .83, 2.557}, {7.42, .48, .136}, .06);
    b.box(lamp, {0, s * .627, 2.496}, {7.35, .074, .035}, .014);
    for (int i = 0; i < 66; i++)
      b.box(steel, {.109 * i - 3.57, s * .83, 2.487}, {.036, .24, .01});
    b.tube(silver, {-3.76, s * .458, 2.232}, {2.364, s * .458, 2.232}, .021);
    for (double x : {-3.74, -1.91, .384, 2.322}) {
      b.tube(silver, {x, .458 * s, .34}, {x, .458 * s, 2.626}, .019);
      for (double z : {.353, 2.214, 2.598})
        b.tube(charcoal, {x, .458 * s, z}, {x, .458 * s, z + .034}, .033);
    }
    for (int i = 0; i < 9; i++) {
      V p{.629 * i - 3.38, .458 * s, 2.232};
      b.tube(charcoal, p - X * .031, p + X * .031, .033);
      for (double d : {-1., 1.})
        b.bend(rubber, p, p + V{d * .145, 0, -.216}, p + V{d * .071, 0, -.235},
               .012);
      b.tube(charcoal, p + V{-.071, 0, -.235}, p + V{.071, 0, -.235}, .017);
    }
  }
  b.box(gold, {doorX, -1.163, .345}, {1.16, .077, .012});
  b.box(lamp, {doorX, -1.195, .301}, {1.12, .042, .025});
  for (double s : {-1., 1.}) {
    V p{doorX + .611 * s, -.957, .35};
    b.bend(gold, p, p + Z * .55 + Y * .23, p + Z * .713 + Y * .23, .022);
    b.tube(gold, p + Z * .713 + Y * .23, p + Z * 1.57 + Y * .23, .022);
    b.bend(gold, p + Z * 1.57 + Y * .23, p + Z * 1.877 + Y * .23, p + Z * 1.92,
           .022);
  }
  seat(b, {2.901, .698, .78});
  b.box(charcoal, {3.643, .563, .843}, {.515, .993, 1.04}, .123);
  b.box(black, {3.565, .586, 1.294}, {.637, 1.112, .238}, .098);
  b.tube(steel, {3.56, .685, .93}, {3.242, .685, 1.186}, .052);
  b.patch(rubber, 40, 8, -Y, [&](double u, double v) {
    V a = .8 * X - .6 * Z, n = .6 * X + .8 * Z;
    return V{3.242, .685, 1.186} +
           (.208 + .021 * std::cos(2 * pi * v)) *
               (std::cos(2 * pi * u) * Y + std::sin(2 * pi * u) * a) +
           .021 * std::sin(2 * pi * v) * n;
  });
  b.panel(glass, {2.424, .728, 1.64}, .857 * Y, 1.78 * Z);
  for (double y : {.292, 1.16})
    b.tube(steel, {2.424, y, .34}, {2.424, y, 2.56}, .024);
}
void side(Tooling &b, double s) {
  V out = s * Y;
  auto skin = [&](double x, double z) {
    return V{x, s * (w - .029 * std::pow((z - .916) / .73, 4)), z};
  };
  auto flank = [&](double a, double e) {
    for (auto [lo, hi, f] :
         {std::tuple{.212, .49, skirt}, std::tuple{.49, .864, teal},
          std::tuple{.864, 1.114, enamel}}) {
      b.patch(f, 10, 8, out, [&](double u, double v) {
        return skin(std::lerp(a, e, u), std::lerp(lo, hi, v));
      });
    }
  };
  auto front = s < 0 ? doorX - halfDoor : shoulder;
  flank(-shoulder, axles[0] - arch);
  flank(axles[0] + arch, axles[1] - arch);
  flank(axles[1] + arch, front);
  if (s < 0)
    flank(doorX + halfDoor, shoulder);
  for (double x : axles) {
    auto rim = [&](double u, double d) {
      return skin(x - (arch + d) * std::cos(pi * u),
                  r + (arch + d) * std::sin(pi * u));
    };
    b.patch(enamel, 48, 8, out, [&](double u, double v) {
      auto p = rim(u, 0);
      return skin(p.x, std::lerp(p.z, 1.114, v));
    });
    b.patch(rubber, 48, 4, out, [&](double u, double v) {
      return rim(u, .043 * v) + (.006 + .007 * std::sin(pi * v)) * out;
    });
    b.patch(black, 48, 1, -Z,
            [&](double u, double v) { return rim(u, 0) - v * .378 * out; });
    for (double d : {-1., 1.})
      b.box(rubber, {x + d * arch, s * 1.017, .329}, {.031, .38, .243});
  }
  int count = s < 0 ? 5 : 6;
  double step = (front + shoulder) / count;
  for (int i = 0; i < count; i++) {
    double x = -shoulder + step * (i + .5);
    b.box(black, {x - step * .5 + .029, s * 1.183, 1.855}, {.058, .084, 1.5});
    b.panel(window, {x, s * 1.209, 1.79}, -s * step * X, 1.286 * Z);
    b.box(black, {x, s * 1.197, 2.177}, {step, .047, .039});
    b.box(black, {x, s * 1.198, 1.132}, {step, .042, .059});
    b.box(tint, {x, s * 1.18, 2.528}, {step, .082, .22});
    b.box(rubber, {x, s * 1.173, 1.066}, {step, .068, .083});
  }
  if (s < 0) {
    b.box(black, {3.652, -1.178, 1.829}, {.116, .078, 1.448});
    for (double x : {doorX - halfDoor, doorX + halfDoor})
      b.box(black, {x, -1.184, 1.437}, {.067, .077, 2.445});
    b.box(black, {doorX, -1.172, 2.504}, {1.174, .092, .258});
  }
  b.box(rubber, {0, s * 1.194, 2.67}, {7.421, .041, .078});
  for (int j = 0; j < 10; j++)
    b.box(charcoal, {-3.423, s * 1.224, .53 + .041 * j}, {.428, .008, .019});
  for (double x : {-3.586, -1.79, 1.044, 2.323})
    b.box(amber, {x, s * 1.221, .536}, {.092, .017, .036}, .007);
}
V nose(double t, double z) {
  double bow = std::sqrt(std::max(0., 1. - std::pow(t, 6)));
  double rake = .102 * glm::smoothstep(.93, 2.79, z);
  return {shoulder + bow * (.476 - rake -
                            .049 * std::exp(-std::pow((z - .477) / .12, 2))),
          w * t, z};
}
void face(Tooling &b) {
  auto strip = [&](Finish f, double a, double e, double lo, double hi,
                   double offset = 0.) {
    b.patch(f, 56, 8, X, [&](double u, double v) {
      double t = std::lerp(a, e, u);
      return nose(t, std::lerp(lo, hi, v)) + offset * X;
    });
  };
  strip(skirt, -1, 1, .211, .482);
  strip(teal, -1, 1, .482, 1.023);
  strip(black, -1, 1, 1.023, 1.118);
  strip(window, -.899, .899, 1.118, 2.381);
  strip(tint, -1, 1, 2.381, 2.694);
  for (double s : {-1., 1.}) {
    strip(black, .929 * s, s, 1.118, 2.381);
    strip(tint, .899 * s, .929 * s, 1.118, 2.381);
    V root = nose(.31 * s, 1.052) + X * .022;
    V tip = nose(.48 * s + .11, 1.529) + X * .057;
    b.tube(black, root, tip, .019);
    b.tube(rubber, tip - .262 * Z - .072 * Y, tip + .408 * Z + .112 * Y, .018);
    V mirror{3.948, 1.443 * s, 2.095};
    for (double d : {-.042, .042})
      b.bend(black, V{3.64, 1.18 * s, 2.516 + d},
             V{4.039, 1.457 * s, 2.645 + d}, mirror + Z * .145 + d * Z, .021);
    b.box(rubber, mirror, {.159, .212, .451}, .071);
    b.box(tint, mirror - X * .08, {.02, .156, .364}, .009);
    b.patch(black, 28, 6, X, [&](double u, double v) {
      return nose(s * (.439 + .449 * u - .045 * v),
                  .562 + .094 * u * u + .241 * v) +
             .011 * X;
    });
    for (int i = 0; i < 3; i++) {
      double t = .502 + .118 * i;
      V p = nose(s * t, .699 + .02 * i);
      b.tube(silver, p + .007 * X, p + .04 * X, .065, 24);
      b.tube(i == 2 ? amber : lamp, p + .04 * X, p + .049 * X, .047, 24);
    }
    b.tube(lamp, nose(s * .43, .792) + X * .029,
           nose(s * .767, .864) + X * .029, .013);
  }
  strip(black, -.376, .376, .601, .722, .007);
  for (int i = 0; i < 4; i++)
    strip(steel, -.368, .368, .61 + i * .028, .62 + i * .028, .013);
  // The undertray is inset from the tyre inner sidewalls.
  b.box(black, {0, 0, .213}, {7.66, 1.567, .119}, .051);
  b.box(black, {4.181, 0, .341}, {.038, .588, .152}, .016);
  b.panel(sheet(Surface::Plate), {4.202, 0, .341}, .484 * Y, .108 * Z);
}
} // namespace
void Models::vehicle() {
  Tooling b;
  side(b, 1);
  side(b, -1);
  face(b);
  cabin(b);
  b.box(teal, {-3.948, 0, 1.448}, {.504, 2.44, 2.487}, .224);
  b.box(tint, {-4.15, 0, 1.898}, {.1, 1.97, 1.196}, .043);
  for (double s : {-1., 1.})
    b.box(red, {-4.136, .995 * s, .811}, {.109, .123, .45}, .044);
  b.box(teal, {-.043, 0, 2.716}, {8.207, 2.441, .31}, .152);
  b.box(enamel, {-.12, 0, 2.834}, {7.903, 2.372, .282}, .139);
  b.box(ivory, {-.961, 0, 3.013}, {4.827, 1.88, .245}, .121);
  for (int i = 0; i < 14; i++)
    b.box(steel, {-2.838 + i * .114, 0, 3.136}, {.057, 1.261, .012});
  bus = b.finish();
  for (int k = 0; k < 7; k++) {
    Tooling d;
    auto sign =
        sheet(std::array{Surface::Destination, Surface::Return,
                         Surface::B2North, Surface::B2South, Surface::B3North,
                         Surface::B3South, Surface::HarborBus}[k]);
    d.patch(sign, 40, 2, X, [&](double u, double v) {
      return nose((u - .5) * 1.577, 2.399 + .235 * v) + X * .012;
    });
    d.panel(sign, {1.504, -1.227, 2.514}, 1.501 * X, .18 * Z);
    (k < 2 ? frontSign[k] : otherSigns[k - 2]) = d.finish();
  }
  Tooling door;
  for (double s : {-1., 1.}) {
    door.box(black, {s * .130, 0, 1.35}, {.034, .035, 2.054});
    door.box(silver, {s * .108, 0, 1.35}, {.01, .041, 2.001});
  }
  for (double z : {.39, 1.28, 2.317})
    door.box(rubber, {0, 0, z}, {.222, .034, .089});
  door.panel(glass, {0, 0, 1.355}, .224 * X, 1.913 * Z);
  busDoor = door.finish();
  Tooling t;
  tyre(t);
  wheel = t.finish();
}
} // namespace omg::industrial
