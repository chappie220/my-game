#include "game/industrial/fabrication.hpp"
#include "game/industrial/rail_models.hpp"
#include <iostream>
namespace omg::industrial {
namespace {
using namespace shop;
using B = Tooling;
constexpr Finish lacquer{{.86, .843, .81}, Surface::Coat},
    lining{{.825, .776, .666}, Surface::Enamel},
    ink{{.013, .019, .027}, Surface::Coat},
    scarlet{{.735, .022, .042}, Surface::Coat},
    bluecloth{{.059, .093, .196}, Surface::Fabric},
    cover{{.946, .901, .822}, Surface::Fabric};
void wheels(B &b, double x) {
  b.box(edge, {x, 0, -.47}, {3.98, 2.28, .39}, .073);
  for (double a : {x - 1.24, x + 1.24}) {
    b.tube(steel, {a, -1.25, -.722}, {a, 1.25, -.722}, .094, 20);
    for (double s : {-1., 1.}) {
      V p{a, .72 * s, -.722};
      b.tube(inox, p - .071 * s * Y, p + .076 * s * Y, .427, 48);
      b.tube(iron, p - .091 * s * Y, p - .066 * s * Y, .456, 48);
      b.tube(black, p + .076 * s * Y, p + .081 * s * Y, .381, 40);
      b.tube(edge, p + .081 * s * Y, p + .337 * s * Y, .178, 32);
      flange(b, p + s * Y * .362, s * Y, .139, 6, steel);
      for (double dx : {-.31, .31})
        for (int k = 0; k < 5; k++)
          rim(b, steel, p + s * .426 * Y + dx * X + k * .046 * Z, Z, .094, .019,
              14);
    }
  }
  for (double s : {-1., 1.})
    b.box(iron, {x, s * 1.132, -.587}, {3.58, .163, .162}, .044);
}
// The cab shell, windshield recess and headlamps share this longitudinal loft.
V skin(double t, double a) {
  // A rounded section at the equipment door evolves into an
  // elliptical radome. Both radii vanish only at the nose apex.
  double r = sqrt(1 - std::pow(t, 8.));
  double w = 1.649 * (1 - .29 * t * t) * r;
  auto soft = [&](double q) {
    return q * std::pow(.0002 + q * q, -.249 * (1 - t));
  };
  double s = glm::smoothstep(.027, 1., t);
  double z = 1.16 - .796 * s;
  double h = (1.806 - 1.057 * s) * r;
  return {11.98 * t, w * soft(cos(a)), z + h * soft(sin(a))};
}
// Trim at the structural joint with the aerodynamic cab, keeping the
// original panel UVs and tangent handedness across the splice.
Model rearHalf(const Model &source) {
  Model out;
  for (auto &piece : source) {
    auto m = std::make_shared<Mesh>();
    auto &src = *piece.mesh;
    for (unsigned i = 0; i < src.indices.size(); i += 3) {
      auto start = unsigned(m->vertices.size());
      for (unsigned j = 0; j < 3; j++) {
        auto &p = src.vertices[src.indices[i + j]];
        auto &q = src.vertices[src.indices[i + (j + 1) % 3]];
        float x = p.position.x, y = q.position.x;
        if (x <= 0)
          m->vertices.push_back(p);
        if ((x < 0 && y > 0) || (x > 0 && y < 0)) {
          auto cut = x / (x - y);
          auto v = p;
          v.position = glm::mix(p.position, q.position, cut);
          v.uv = glm::mix(p.uv, q.uv, cut);
          v.normal = normalize(glm::mix(p.normal, q.normal, cut));
          v.tangent = glm::vec4(
              normalize(glm::vec3(glm::mix(p.tangent, q.tangent, cut))),
              p.tangent.w);
          m->vertices.push_back(v);
        }
      }
      for (unsigned k = start + 2; k < m->vertices.size(); ++k)
        m->indices.insert(m->indices.end(), {start, k - 1, k});
      if (m->vertices.size() - start < 3)
        m->vertices.resize(start);
    }
    if (!m->indices.empty()) {
      m->finalize();
      out.push_back({m, piece.material});
    }
  }
  return out;
}
void nose(B &b) {
  wheels(b, 3.521);
  // Closed, recessed coupler cover. Its forward end sweeps back up
  // inside the radome, and the aft end tucks behind the bogie.
  b.patch({{.036, .038, .041}, Surface::Enamel}, 48, 48, Z,
          [&](double u, double v) {
            double t = pi * (v - .5) * .998;
            double r = cos(t) * (1. - .33 * v);
            return V(7.54 + 3.635 * sin(t), 1.146 * r * sin(2 * pi * u),
                     -.297 - .489 * cos(2 * pi * u) * r);
          });
  auto lip = [](double t) { return .434 + .627 * pow((t - .466) / .324, 4); };
  auto slice = [&](double u) { return .151 + .623 * u; };
  for (double s : {-1., 1.}) {
    auto face = [&](double t, double a) { return skin(t, a) * V(1, s, 1); };
    b.patch(lacquer, 64, 48, V(.47, s, -.17), [&](double u, double v) {
      double t = slice(u);
      return face(t, std::lerp(-pi * .5, lip(t), v));
    });
    for (double t : {.151, .774}) {
      double extent = t < .2 ? 0. : .999998;
      b.patch(lacquer, 50, 76, V(.471, s, 0), [&](double u, double v) {
        double k = std::lerp(t, extent, 1. - (1. - u) * (1. - u));
        return face(k, pi * (v - .5));
      });
    }
    auto arc = [&](double t, double ratio) {
      return face(t, std::lerp(lip(t), pi * .5, ratio));
    };
    b.patch(glass, 64, 32, V(.63, s, .88),
            [&](double u, double v) { return arc(slice(u), v); });
    for (int k = 0; k < 64; k++) {
      double t = slice(k / 64.), q = slice((k + 1) / 64.);
      b.tube(ink, arc(t, 0), arc(q, 0), .041, 12);
      b.tube(inox, face(t, lip(t) - .046), face(q, lip(q) - .046), .019, 10);
    }
    for (double t : {.151, .774})
      for (int i = 0; i < 20; i++)
        b.tube(ink, arc(t, i / 20.), arc(t, (i + 1) / 20.), .041, 12);
    b.tube(steel, {1.31, s * 1.338, -.588}, {5.28, s * 1.331, -.588}, .057);
    for (int k = 0; k < 2; k++) {
      auto hub = V{3.521 + (k ? 1.24 : -1.24), 1.335 * s, -.719};
      b.tube(iron, hub, hub + .079 * s * Y, .205, 32);
      flange(b, hub + .092 * s * Y, s * Y, .129, 8, inox);
    }
    b.patch(scarlet, 86, 6, s * Y, [&](double u, double v) {
      double t = .884 * u;
      return face(t, -.071 - .123 * u + .049 * (1. - .34 * u) * (v - .5)) +
             .032 * s * Y;
    });
    b.patch(ink, 32, 14, Y * s, [&](double u, double v) {
      double t = .302 * u;
      return face(t, -.017 + .21 * u + v * .33 * (1. - .95 * u)) + .019 * s * Y;
    });
    for (int layer = 0; layer < 3; layer++)
      b.patch(layer == 0   ? ink
              : layer == 1 ? inox
                           : lamp,
              34, 10, V(1, s, .61), [&](double u, double v) {
                double t = .528 + .285 * u;
                double angle =
                    .241 + .021 * sin(pi * u) +
                    (.312 - layer * .076) * (v - .5) * (.1 + .9 * sin(pi * u));
                return face(t, angle) + (.031 + .015 * layer) * V{.68, s, .443};
              });
    for (int i = 0; i < 3; ++i) {
      V axis = normalize(V(.87, s, .33));
      V lens = face(.654 + i * .041, .257) + .084 * axis;
      b.tube(ink, lens - .056 * axis, lens + .031 * axis, .099, 32);
      rim(b, inox, lens + .033 * axis, axis, .084, .011, 32);
      b.tube(lamp, lens + .031 * axis, lens + .046 * axis, .069, 32);
    }
    auto blade = [&](double u) {
      return arc(.688 - .244 * u, .669 - .488 * u) + .043 * V(.51, s * .25, 1.);
    };
    for (int i = 0; i < 24; ++i)
      b.tube(ink, blade(i / 24.), blade((i + 1) / 24.), .018, 10);
  }
  b.tube(lacquer, {11.975, 0, .364}, {11.985, 0, .364}, .013, 20);
  b.box(navy, {1.54, 0, 1.251}, {.116, 3.205, 2.69}, .039);
  b.box(black, {1.471, 0, 1.072}, {.11, .917, 2.119}, .041);
  b.panel(tint, {1.41, 0, 1.524}, -.634 * Y, .716 * Z);
}
void barrel(B &b) {
  b.box({{.172, .173, .182}, Surface::Fabric}, {0, 0, -.107},
        {23.71, 3.189, .214}, .043);
  b.box(edge, {0, 0, -.377}, {22.96, 2.667, .357}, .066);
  for (double s : {-1., 1.}) {
    wheels(b, s * 8.24);
    b.patch(lacquer, 8, 32, Y * s, [&](double u, double v) {
      return V{23.61 * (u - .5), s * (1.655 - .353 * v * v),
               2.193 + .744 * sin(v * 1.57)};
    });
    for (auto [a, w] :
         {std::pair{0., 14.78}, {-10.157, 3.302}, {10.157, 3.302}}) {
      b.box(lacquer, {a, 1.587 * s, .233}, {w, .142, 1.113}, .063);
      b.box(lacquer, {a, 1.58 * s, 2.09}, {w, .155, .341}, .058);
      b.box(scarlet, {a, 1.663 * s, .686}, {w, .014, .134});
      b.box(ink, {a, 1.6 * s, 2.003}, {w, .134, .148});
      b.box(ink, {a, 1.607 * s, .83}, {w, .119, .153});
      int count = a == 0 ? 7 : 2;
      for (int i = 0; i < count; i++) {
        double x = a + w * ((i + .5) / count - .5);
        b.panel(glass, {x, 1.613 * s, 1.405}, -s * w / count * X, 1.09 * Z);
        for (double sign : {-1., 1.}) {
          V p{x + sign * (.5 * w / count - .053), 1.59 * s, 1.411};
          b.box(ink, p, {.113, .149, 1.173}, .043);
          b.box(lining, p - .109 * s * Y, {.136, .099, 1.24}, .047);
        }
      }
    }
    for (double x : {-8., 8.}) {
      for (double t : {-1., 1.})
        b.box(rubber, {x + t * .589, 1.578 * s, 1.072}, {.055, .178, 2.202},
              .022);
      b.box(inox, {x, 1.56 * s, .004}, {1.196, .327, .016});
      b.box(gold, {x, 1.563 * s, .019}, {1.115, .047, .013});
    }
    b.patch(lacquer, 10, 24, s * Y, [&](double u, double v) {
      return V{12.1 * (u - .5), s * (1.641 - .177 * v * v), -.219 - .532 * v};
    });
    for (int j = -5; j <= 5; j++) {
      b.box(edge, {1.06 * j, 1.631 * s, -.386}, {.014, .016, .342});
      if (j % 3 == 0)
        for (int k = 0; k < 7; k++)
          b.box(navy, {1.06 * j, 1.64 * s, -.261 - k * .032},
                {.649, .019, .019});
    }
    b.box(lacquer, {0, 1.559 * s, -.113}, {23.54, .189, .254}, .072);
  }
  b.box(lacquer, {0, 0, 2.722}, {23.66, 2.832, .476}, .226);
  b.box(steel, {0, 0, 2.999}, {8.671, 2.033, .107}, .052);
  for (int i = 0; i < 37; i++)
    b.box(navy, {i * .205 - 3.7, 0, 3.057}, {.123, 1.835, .024});
}
void chair(B &b) {
  // Upholstery is swept around the lumbar support, faceted at the tray recess.
  V root{0, 0, .437};
  b.box(edge, {0, 0, .179}, {.242, .336, .356}, .041);
  b.box(steel, {0, 0, .049}, {.536, .372, .081}, .032);
  b.box(bluecloth, root, {.563, .481, .162}, .076);
  auto cushion = [](double t, double a, double lift) {
    double z = .452 + .823 * t;
    double w = .246 - .038 * pow(t, 9);
    double r = 1 - .17 * pow(t, 18);
    return V{-.186 - .146 * t + (.079 + .034 * t) * cos(a) * r - lift * (1 - t),
             (w + lift) * sin(a),
             z + .044 * pow(t, 7) * cos(a) -
                 .074 * pow(t, 10) * pow(sin(a), 6)};
  };
  b.patch(bluecloth, 34, 20, -X,
          [&](double u, double v) { return cushion(v, 2 * pi * u, 0); });
  b.patch(bluecloth, 36, 4, Z, [&](double u, double v) {
    auto a = cushion(1, 2 * pi * u, 0);
    return glm::mix(a, V(-.331, 0, 1.294), .985 * v);
  });
  b.patch(cover, 24, 12, -X, [&](double u, double v) {
    return cushion(.791 + .209 * v, pi + (u - .5) * 1.84, .009) - .008 * X;
  });
  b.patch(cover, 28, 14, X, [&](double u, double v) {
    return cushion(.763 + .237 * v, (u - .5) * 1.84, .014) + .013 * X;
  });
  b.patch(cover, 24, 16, Z, [&](double u, double v) {
    double a = (u - .5) * 1.84;
    return glm::mix(cushion(1, pi + a, .009) - .008 * X,
                    cushion(1, -a, .014) + .013 * X, v) +
           .056 * sin(pi * v) * Z;
  });
  b.box({{.238, .234, .229}}, {-.388, 0, .821}, {.091, .397, .316}, .044);
  b.box({{.45, .449, .446}}, {-.441, 0, .812}, {.016, .352, .272}, .007);
  for (double side : {-1., 1.}) {
    for (int i = 0; i < 14; ++i) {
      double a = pi + side * 1.08;
      b.tube({{.184, .261, .423}, Surface::Fabric},
             cushion(.041 + i * .063, a, .005),
             cushion(.104 + i * .063, a, .005), .0036, 6);
    }
    b.tube(edge, {-.437, side * .151, .674}, {-.437, side * .151, .816}, .011,
           12);
    b.tube(inox, {-.442, side * .151, .717}, {-.447, side * .151, .696}, .017,
           16);
  }
  b.box(edge, {-.446, 0, .988}, {.04, .092, .037}, .018);
  for (double s : {-1., 1.}) {
    V p{-.149, s * .246, .592};
    b.tube(inox, p, p + .036 * s * Y, .049, 16);
    b.box(charcoal, p + .147 * X + .064 * Z, {.462, .048, .058}, .022);
  }
}
void cabin(B &b) {
  b.box({lining.c, Surface::Headliner}, {0, 0, 2.478}, {23.518, 1.653, .214},
        .088);
  for (double s : {-1., 1.}) {
    b.box(lining, {0, s * 1.474, .393}, {14.86, .123, .782}, .048);
    b.box(wood, {0, s * 1.443, .756}, {14.81, .158, .058}, .024);
    b.patch(lining, 5, 28, -Z, [&](double u, double v) {
      return V{23.62 * (u - .5), s * (.59 + .963 * v), 2.409 - .389 * v * v};
    });
    for (int i = 0; i < 4; i++)
      b.box(edge, {0, (.394 + i * .043) * s, 2.372}, {23.21, .021, .021});
    b.box(lamp, {0, .729 * s, 2.356}, {23.283, .103, .036}, .017);
    b.box(inox, {0, .86 * s, 1.974}, {13.361, .081, .067}, .031);
    b.box(lining, {0, 1.199 * s, 1.964}, {13.385, .659, .064}, .023);
    b.box(lamp, {0, 1.129 * s, 1.927}, {13.325, .054, .015});
    for (int i = -3; i <= 3; i++) {
      V p{i * 2.098, .89 * s, 1.978};
      b.bend(inox, p, p + .281 * Z, p + .445 * Y * s + .205 * Z, .018);
      if (i % 2) {
        b.box(i > 0 ? navy : wood, p + V(.117, s * .289, .126),
              {.645, .329, .201}, .066);
        b.box(inox, p + V(.117, s * .289, .249), {.155, .034, .053}, .017);
      }
    }
    for (double sign : {-1., 1.}) {
      b.box(wood, {s * 6.88, .997 * sign, 1.12}, {.139, 1.076, 2.224}, .024);
      b.box(steel, {s * 6.88, .467 * sign, 1.131}, {.171, .067, 2.251}, .03);
      b.box(lining, {s * 10.227, .999 * sign, .519}, {2.901, 1.126, 1.038},
            .101);
    }
    b.box(navy, {s * 6.861, 0, 2.072}, {.211, 2.208, .467}, .041);
  }
  for (int j = -7; j <= 7; j++)
    b.box(lamp, {j * 1.497, 0, 2.361}, {.57, .221, .027});
}
void driving(B &b) {
  b.box({{.076, .084, .094}}, {4.403, 0, .552}, {1.664, 2.856, 1.071}, .125);
  b.box({{.061, .072, .081}, Surface::Enamel}, {4.05, 0, 1.033},
        {1.414, 2.948, .161}, .074);
  b.box(ink, {4.39, 0, 1.229}, {.532, 2.754, .392}, .113);
  b.box(rubber, {4.292, 0, 1.467}, {.532, 2.854, .052}, .024);
  for (double side : {-1., 1.}) {
    for (int i = side < 0 ? 0 : 1; i < 2; ++i) {
      V v{4.099, side * .431 * i, 1.261};
      b.box(ink, v, {.03, .012, .286}, .003);
      for (double dz : {-.127, .127})
        b.tube(inox, v + dz * Z, v + dz * Z - .019 * X, .005, 10);
    }
    for (int a = 0; a < 3; a++)
      for (int k = 0; k < 3; k++) {
        auto center = V(4.118, side * (.952 + .107 * a), 1.174 + .086 * k);
        b.box(edge, center, {.093, .091, .076}, .008);
        b.box(black, center - .047 * X, {.033, .078, .067}, .006);
        auto light = k == 2   ? (a == 1 ? red : amber)
                     : a == k ? Finish{{.119, .598, .372}, Surface::Green}
                              : steel;
        b.box(light, center - .068 * X, {.011, .048, .033}, .003);
      }
    V p{3.716, .467 * side, 1.106};
    b.box(edge, p, {.44, .183, .033}, .013);
    b.box(black, p + .021 * Z, {.391, .045, .016});
    for (int i = 0; i < 11; i++)
      b.box(ivory, p + V(.034 * (i - 5), .065 * side, .021),
            {.009, .028, .009});
    b.beam(inox, p, p + V(.086, 0, .103), .044, .044);
    b.tube(black, p + V(.092, -.113, .103), p + V(.092, .113, .103), .036, 28);
    for (double d : {-1., 1.}) {
      auto tip = p + V(.092, d * .113, .103);
      b.tube(inox, tip, tip + .008 * d * Y, .034, 30);
      b.tube(ink, tip + .008 * d * Y, tip + .017 * d * Y, .029, 30);
      for (int k = 0; k < 7; k++)
        rim(b, edge, tip - Y * d * (.013 + .006 * k), Y, .036, .0017, 24);
    }
    for (int i = 0; i < 6; i++) {
      auto a = V{3.924, side * (.051 + .058 * i), 1.114};
      b.tube(edge, a, a + .027 * Z, .026, 16);
      b.tube(i % 3 ? Finish{{.14, .83, .56}, Surface::Green} : amber,
             a + .027 * Z, a + .037 * Z, .019, 16);
    }
    for (int i = 0; i < 4; i++)
      for (int k = 0; k < 2; k++) {
        V a{3.815 + .097 * k, side * (.638 + .104 * i), 1.123};
        b.box(edge, a, {.08, .086, .044}, .016);
        b.box((i + k) % 3 ? ivory : red, a + .026 * Z, {.047, .054, .027},
              .012);
      }
    b.box(navy, {3.108, side * 1.219, 1.586}, {1.912, .178, .124}, .048);
  }
  b.tube(gold, {3.656, -.825, 1.11}, {3.656, -.825, 1.15}, .084, 32);
  b.tube(red, {3.656, -.825, 1.15}, {3.656, -.825, 1.231}, .066, 32);
  b.tube(red, {3.656, -.825, 1.225}, {3.656, -.825, 1.247}, .077, 44);
  rim(b, ink, {3.656, -.825, 1.213}, Z, .067, .003, 42);
}
void collector(B &b) {
  for (double side : {-1., 1.}) {
    for (double x : {-1., 1.})
      for (int j = 0; j < 6; j++)
        b.tube(oxide, {x, side * .382, 3.062 + .038 * j},
               {x, side * .382, 3.103 + .038 * j}, .11 - (j % 2) * .035, 20);
    b.beam(iron, {-1.268, side * .382, 3.29}, {1.226, side * .382, 3.29}, .101,
           .109);
    V p{-.928, side * .381, 3.372}, q{.891, side * .221, 3.995};
    b.beam(scarlet, p, q, .071, .082);
    b.beam(edge, q, {-.231, side * .364, 4.419}, .053, .062);
    if (side < 0) {
      b.tube(steel, {-.29, -.72, 4.428}, {-.29, .72, 4.428}, .022);
      b.beam(iron, {-.285, -.719, 4.473}, {-.285, .719, 4.473}, .072, .054);
    }
    b.bend(steel, {-.289, side * .67, 4.439}, {-.289, side * 1., 4.44},
           {-.289, side * 1.21, 4.219}, .021);
  }
}
} // namespace
Model coachSeat() {
  Tooling b;
  chair(b);
  return b.finish();
}
void RailModels::bullet() {
  B b;
  barrel(b);
  body = b.finish();
  nose(b);
  cap = b.finish();
  // The cab has a different optical surface on the exterior of the
  // laminate and in the driver sightline.
  for (auto &piece : cap)
    if (piece.material.blended()) {
      auto mesh = std::make_shared<Mesh>(*piece.mesh);
      for (auto &v : mesh->vertices) {
        v.albedo = {.012, .027, .041};
        v.metalRough = {0, 10};
      }
      Material mat;
      mat.roughness = .14;
      mat.metallic = .29;
      shield.push_back({mesh, mat});
      auto pane = std::make_shared<Mesh>(*mesh);
      for (auto &v : pane->vertices)
        v.metalRough.y = 25;
      canopyGlass.push_back({pane, mat});
      windshield.push_back(piece);
    }
  std::erase_if(cap, [](auto &part) { return part.material.blended(); });
  b.box(lacquer, {.273, 0, 1.2}, {.694, 3.164, 3.418}, .32);
  b.box(tint, {.625, 0, 1.731}, {.075, 2.66, 1.248}, .034);
  b.box(navy, {.622, 0, .624}, {.123, 3.15, .532}, .055);
  for (double s : {-1., 1.})
    b.tube(lamp, {.65, s * .963, .563}, {.782, s * .963, .563}, .122, 24);
  localCap = b.finish();
  for (double s : {-1., 1.}) {
    if (s < 0) {
      b.box(lacquer, {0, 0, .432}, {1.139, .101, .876}, .046);
      b.box(lacquer, {0, 0, 1.985}, {1.139, .101, .421}, .037);

      b.box(black, {0, 0, 1.797}, {.928, .107, .072});
      b.box(black, {0, 0, .886}, {.928, .107, .068});
    }
    b.box(ink, {s * .49, 0, 1.321}, {.141, .116, 1.669}, .049);
    b.box(scarlet, {0, .054 * s, .685}, {1.124, .015, .117});
  }
  b.panel(glass, {0, .05, 1.302}, .756 * X, .838 * Z);
  doors = b.finish();
  for (int i = -4; i <= 4; i++) {
    for (double s : {-1., 1.})
      b.box(rubber, {i * .048, 1.543 * s, 1.186},
            {.05, .142 + .024 * (i % 2), 3.026});
    b.box(black, {i * .048, 0, 2.631}, {.049, 3.149, .462});
  }
  b.box(edge, {0, 0, -.082}, {.533, 3.168, .164});
  vestibule = b.finish();
  cabin(b);
  interior = b.finish();
  chair(b);
  row = b.finish();
  collector(b);
  pantograph = b.finish();
  driving(b);
  desk = b.finish();
  b.box(lacquer, {0, 0, 1.073}, {23.71, 3.241, 3.62}, .388);
  b.box(ink, {0, 0, 1.421}, {23.62, 3.262, 1.154});
  b.box(scarlet, {0, 0, .677}, {23.68, 3.287, .136});
  farCar = b.finish();
}
RailModels::RailModels() {
  bullet();
  lead = rearHalf(body);
  leadInside = rearHalf(interior);
  harborStation();
  auto count = [](const Model &m) {
    size_t n = 0;
    for (auto &p : m)
      n += p.mesh->indices.size() / 3;
    return n;
  };
  std::clog << "[Rail meshes] coach=" << count(body) << " lead=" << count(lead)
            << " leadInside=" << count(leadInside)
            << " nose=" << count(cap) + count(shield) << " seat=" << count(row)
            << " interiors=" << count(interior) << " door=" << count(doors)
            << " joint=" << count(vestibule) << " desk=" << count(desk)
            << " pantograph=" << count(pantograph)
            << " harbor=" << count(harbor)
            << " conventional=" << count(conventional)
            << " localCab=" << count(localCap) << " plaza=" << count(terminal)
            << " tower=" << count(office) << '\n';
}
} // namespace omg::industrial
