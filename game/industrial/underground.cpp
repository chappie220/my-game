#include "game/industrial/models.hpp"
namespace omg::industrial {
namespace {
using namespace underground;
using enum Kind;
using B = Tooling;
constexpr Finish oxide{{.42, .146, .042}, Surface::Stone},
    stone{{.39, .306, .212}, Surface::Stone},
    cement{{.47, .48, .45}, Surface::Concrete};
void lump(B &b, V o, V size, Finish f, double phase, int rings = 9) {
  b.patch(f, rings, 6, -X, [&](double u, double v) {
    double a = 2 * pi * u, h = (v - .5) * 3.124;
    double r =
        1 + .21 * sin(a * 3 + phase + .57 * h) + .09 * cos(5 * a - 2 * h);
    return o + size * V{cos(a) * cos(h) * r, sin(a) * cos(h) * r, sin(h)};
  });
}
void geologyMesh(B &b, const Volume &vol) {
  auto &c = vol.passage;
  auto &m = b.layers[c.kind == River ? Surface::Wet : Surface::Stone];
  for (unsigned i = 0; i < vol.mesh.vertices.size(); i++) {
    auto point = vol.mesh.vertices[i].p;
    V p{point.x, point.y, point.z}, n = vol.normals[i];
    auto t = normalize(cross(std::abs(n.z) < .86 ? Z : Y, n));
    double bed = p.z + .19 * sin(.85 * p.x + .7 * p.y) + .24 * sin(p.x * .72) +
                 p.y * .134;
    double band =
        sin(6 * bed) + .42 * cos(17 * bed) + .48 * sin(p.x * 5 + p.y * 4);
    float value = float(.79 + .156 * band + .16 * sin(p.y * 1.45 + p.x * 2.3));
    Color hue = c.kind == Karst     ? Color(.63, .465, .31)
                : c.kind == Fissure ? Color(.16, .145, .152)
                : c.kind == River   ? Color(.31, .37, .34)
                                    : Color(.28, .22, .177);
    if (c.kind == Drift && p.y > 27 && std::abs(sin(bed * 1.75)) < .48)
      hue = {.74, .22, .064};
    if (c.kind == Fissure && std::abs(sin(bed * 2.5 + p.x)) < .16)
      hue = {.57, .28, .098};
    m.vertices.push_back(
        {p, n, hue * value, {float(20. + p.z), 23.f}, {p.x, p.y}, {t, 1}});
  }
  for (auto f : vol.mesh.faces)
    m.indices.insert(m.indices.end(), f.v.begin(), f.v.end());
}
void cavern(B &b, const Volume &vol) {
  auto &c = vol.passage;
  if (c.kind == River) {
    b.patch({{.019, .164, .155}, Surface::Pool}, 124, 180, Z,
            [&](double u, double v) {
              double x = -.35 + 9.87 * u, y = 13 + 22 * v;
              return V{x, y,
                       c.lake + .011 * sin(16 * y + 5 * sin(x * 1.76)) +
                           .016 * cos(7 * x + 12 * y)};
            },
            {3, 6});
  }
  for (auto &form : vol.formations) {
    auto p = form.origin;
    auto radius = form.radius;
    if (form.shape == Volume::Formation::Shape::Scree)
      lump(b, p, V(1, .76, .77) * radius, c.kind == Fissure ? charcoal : stone,
           form.phase);
    else if (form.shape == Volume::Formation::Shape::Column)
      b.tube({{.159, .133, .127}, Surface::Stone}, p,
             p + V(.11 * form.rise, .24, form.rise), radius, 6);
    else {
      double x = p.x, y = p.y, h = p.z, len = std::abs(form.rise);
      bool down = form.rise < 0;
      b.patch({{.717, .52, .327}, Surface::Wet}, 16, 18, -X,
              [&](double u, double v) {
                double a = u * 2 * pi;
                double r = radius * (.016 + pow(1 - v, 1.38)) *
                           (1 + .146 * cos(7 * a + v) + .055 * sin(46 * v));
                return V{x + r * cos(a) + .083 * v, y + r * sin(a),
                         h + (down ? -1. : 1.) * (len * v - .41)};
              },
              {1, 2});
    }
  }
}
void wicket(B &b, V p) {
  b.box(navy, p, {.385, .29, .24}, .056);
  b.tube(lamp, p - .157 * Z, p + .115 * Z, .123);
  for (int i = 0; i < 8; i++) {
    double a = i * pi / 4;
    V m = p + .146 * V(cos(a), sin(a), 0);
    b.tube(steel, m - .197 * Z, m + .115 * Z, .011);
  }
  b.tube(navy, p - .207 * Z, p - .182 * Z, .161);
}
void drift(B &b, const Passage &c) {
  auto pt = [&](double x, double y, double z) {
    return V{x, y, c.floor({x, y}) + z};
  };
  for (double y = 3.6; y < 35; y += 2.56) {
    for (double s : {-1., 1.}) {
      auto p = pt(2.46 * s, y, 0);
      b.box(steel, p + 1.08 * Z, {.205, .217, 2.49});
      b.box(charcoal, p + .16 * Z, {.43, .406, .29}, .028);
    }
    auto arch = [&](double a, double r) {
      return pt(r * cos(a), y, 2.23 + 2.29 * sin(a));
    };
    for (int j = 0; j < 20; j++) {
      for (double r : {2.37, 2.55})
        b.beam(steel, arch(j * pi / 20, r), arch((j + 1) * pi / 20, r), .19,
               .046);
      b.beam(navy, arch(j * pi / 20, 2.46), arch((j + 1) * pi / 20, 2.46), .124,
             .166);
    }
    b.tube(navy, pt(.51, y, 3.937), pt(.51, y, 4.49), .02);
    wicket(b, pt(.51, y, 3.93));
    b.tube(steel, pt(-1.373, y - .063, 3.39), pt(-1.373, y + .063, 3.39), .443,
           24);
  }
  for (double y = -6; y < 33; y += .5) {
    b.box(wood, pt(0, y, .05), {1.45, .17, .146}, .012);
    for (double x : {-.46, .46})
      b.beam(silver, pt(x, y, .154), pt(x, y + .5, .154), .08, .115);
    b.beam(navy, pt(1.86, y, .014), pt(1.86, y + .5, .014), .368, .07);
    if (y >= 2.)
      b.tube(steel, pt(-1.373, y, 3.39), pt(-1.373, y + .5, 3.39), .417, 24);
    if (y >= 2.)
      for (double z : {1., 1.24, 1.442})
        b.tube(z == 1. ? gold : steel, pt(-2.22, y, z), pt(-2.22, y + .5, z),
               .064);
  }
  b.tube(steel, {-1.373, 2., 3.39}, {-1.373, 1.34, 3.39}, .439, 24);
  b.bend(steel, {-1.373, 1.34, 3.39}, {-1.373, .6, 3.39}, {-2.15, .6, 3.39},
         .423);
  b.tube(steel, {-2.15, .6, 3.39}, {-5.08, .6, 3.39}, .423, 24);
  for (double x : {-4.36, -2.073}) {
    b.box(navy, {x, .6, 1.52}, {.156, .15, 3.04});
    b.box(steel, {x, .6, 2.956}, {.31, .896, .096});
  }
  b.box(steel, {-2.22, 2., 1.07}, {.42, .248, 1.967}, .04);
  for (int i = 0; i < 96; i++) {
    double x = 5.4 * geology::fraction(i) - 2.7,
           z = .35 + 3.72 * geology::fraction(i + 830);
    lump(b, pt(x, 34.58, z), {.629, .398, .267}, i % 3 ? oxide : stone, i);
  }
  b.box(blue, pt(-3.38, 23, .59), {2.12, .78, 1.14}, .073);
  for (int i = 0; i < 5; i++)
    b.box(silver, pt(-3.38, 22.59, .31 + .162 * i), {1.89, .054, .042});
}
void yard(B &b) {
  for (double s : {-1., 1.}) {
    b.box(cement, {s * 3.2, 3.4, 2.6}, {1.06, 3.23, 5.36}, .085);
    b.box(gold, {s * 2.51, 1.499, .84}, {.176, .21, 1.67}, .066);
    for (int j = 0; j < 4; j++)
      b.box(black, {s * 2.51, 1.499, .275 + .342 * j}, {.179, .217, .161},
            .033);
    for (double y : {1.7, 5.3}) {
      b.beam(navy, {s * 3.42, y, .1}, {s * 2.42, y, 11.6}, .313, .33);
    }
    for (int i = 0; i < 4; i++) {
      double z = i * 2.8, x = 3.42 - .242 * i;
      b.beam(steel, {s * x, 1.7, z}, {s * (x - .242), 5.3, z + 2.8}, .186,
             .213);
      b.beam(steel, {s * x, 5.3, z}, {s * (x - .242), 1.7, z + 2.8}, .186,
             .213);
    }
  }
  b.box(cement, {0, 3.4, 5.51}, {7.48, 3.32, 1.2}, .083);
  b.box(navy, {0, 1.653, 5.51}, {7.12, .19, .97}, .047);
  b.box(gold, {0, 3.5, 10.65}, {5.65, 4.22, .34}, .044);
  for (double x : {7.4, 9.4}) {
    b.tube(steel, {x, -3., 4.556}, {x, -3., 5.92}, .156);
    b.box(gold, {x, -3., 5.594}, {.714, .483, .661}, .067);
  }
  for (double x : {-2.5, 2.5})
    for (int j = 0; j < 5; j++) {
      b.beam(steel, {x, 1.623, 5.886 + .91 * j}, {x, 5.32, 6.796 + .91 * j},
             .12, .126);
    }
  for (double y : {2., 4.86}) {
    b.tube(navy, {-2.53, y, 11.71}, {2.53, y, 11.71}, .142);
    for (double x : {-1., 1.}) {
      b.tube(orange, {x - .13, y, 11.71}, {x + .13, y, 11.71}, 1.37, 32);
      b.tube(steel, {x - .145, y, 11.71}, {x + .145, y, 11.71}, 1.163, 32);
      b.tube(black, {x, y, 13.03}, {x + 8.4, -3., 5.62}, .031);
    }
  }
  for (double s : {-1., 1.}) {
    auto p = V(s * 9, -.79, 0);
    Finish cladding{{.35, .464, .49}, Surface::Rib};
    if (s > 0) {
      for (double side : {-1., 1.})
        b.box(cladding, p + V(4.08 * side, 0, 2.17), {.151, 5.19, 4.413});
      b.box(cladding, p + V(0, 2.513, 2.17), {8.13, .16, 4.413});
      b.box(cladding, p + V(-1.08, -2.516, 2.17), {6.15, .154, 4.413});
      b.box(cladding, p + V(3.957, -2.516, 2.17), {.396, .154, 4.413});
      b.box(cladding, p + V(2.876, -2.516, 3.627), {1.764, .154, 1.499});
      for (int j = 0; j < 8; j++) {
        V locker = p + V(-3.54 + j * .718, 1.87, 1.128);
        b.box(navy, locker, {.712, .915, 2.246}, .047);
        b.box(steel, locker - .468 * Y, {.647, .058, 2.113}, .023);
        b.box(gold, locker + V(.184, -.512, -.074), {.067, .045, .196});
        for (double z : {.683, .756, .829})
          b.box(black, locker + V(0, -.505, z), {.441, .023, .028});
      }
      b.box(wood, p + V(.48, -.61, .808), {2.31, 1.062, .118}, .052);
      for (double x : {-.477, 1.437})
        b.box(navy, p + V(x, -.61, .396), {.136, 1.04, .792});
      b.box(steel, p + V(.51, -.492, 1.175), {.132, .122, .621});
      b.box(black, p + V(.51, -.501, 1.55), {1.093, .148, .674}, .039);
      b.panel(sheet(Surface::Panel), p + V(.51, -.583, 1.55), .97 * X,
              .541 * Z);
      b.box(lamp, p + V(.14, 0, 4.274), {5.61, .282, .045});
    } else
      b.box(cladding, p + Z * 2.17, {8.31, 5.19, 4.413}, .052);
    b.box(navy, p + Z * 4.556, {8.69, 5.626, .338}, .053);
    for (int i = -3; i <= (s > 0 ? 1 : 3); i++) {
      b.box(tint, p + V(1.08 * i, -2.618, 2.58), {1.03, .088, 1.563}, .033);
      b.box(silver, p + V(1.08 * i, -2.68, 1.78), {1.105, .23, .083});
    }
    b.box(steel, p + V(0, -2.78, 1.123), {1.258, .2, 2.294}, .023);
    b.box(lamp, p + V(0, -2.976, 3.55), {2.32, .127, .058});
  }
  for (double x : {-7., -10.}) {
    V p{x, -3.86, 2.48};
    b.tube(steel, p, p + Y * .48, 1.21, 32);
    b.tube(black, p - Y * .07, p, .977, 32);
    for (int j = 0; j < 16; j++) {
      double a = pi * j / 8;
      b.beam(silver, p - Y * .14,
             p - Y * .14 + V(.98 * cos(a), 0, .98 * sin(a)), .026, .039);
    }
  }
  for (int i = 0; i < 60; i++)
    lump(b,
         {6 + 4 * geology::fraction(i), -6 + 2 * geology::fraction(i + 135),
          .223 + .516 * geology::fraction(i + 78)},
         V(.67, .62, .59), oxide, i);
  for (double x : {3.3, 5.3})
    for (double y : {-5., -2.5})
      b.box(steel, {x, y, 1.47}, {.189, .189, 3.019});
  b.patch(orange, 4, 1, -X, [](double u, double v) {
    double a = pi * .25 + u * 2 * pi;
    return V(4.3, -3.75, 2.04 + 2. * v) +
           V(cos(a), sin(a), 0) * (.55 + v * 1.74);
  });
  for (double x : {3.3, 5.3}) {
    b.box(steel, {x, -3.75, 3.04}, {.226, 2.96, .176});
    b.beam(navy, {x, -5., .14}, {x, -2.5, 2.935}, .105, .087);
  }
  b.box(navy, {4.3, -3.75, 1.461}, {1.377, 1.532, 1.212}, .063);
  for (int j = 0; j < 6; j++)
    b.box(silver, {4.3, -4.54, 1.21 + .12 * j}, {1.043, .059, .033});
  b.box(gold, {4.3, -3.75, 4.05}, {3.41, 3.356, .164}, .039);
}
} // namespace
void Models::tunnels(const architecture::Research &field) {
  B b;
  b.box({{.68, .68, .68}, Surface::Asphalt}, {-162.5, 26, -.196},
        {235, 10, .39});
  b.box(cement, {-36, 26, -.092}, {18, 3.3, .236});
  for (double y : {21.49, 30.3})
    b.box(gold, {-162.5, y, .013}, {235, .109, .013});
  for (int i = 0; i < 51; i++)
    b.box(ivory, {-47. - 4.6 * i, 26, .013}, {2.416, .123, .011});
  for (double x = -57; x > -278; x -= 22) {
    b.tube(steel, {x, 21.58, 0}, {x, 21.58, 5.7}, .083);
    b.bend(steel, {x, 21.58, 5.5}, {x, 21.58, 6.8}, {x, 23.4, 6.8}, .063);
    b.box(lamp, {x, 23.4, 6.74}, {.36, .87, .084}, .034);
  }
  for (auto &p : field.routes)
    b.box(cement, {p.portal.x, 36.53, -.165}, {30, 11.1, .317});
  b.box({{.742, .731, .69}, Surface::Tile}, {field.lab.lobby.x, 34.5, -.17},
        {27, 7, .341});
  road = b.finish();
  for (unsigned i = 0; i < 4; i++) {
    auto &vol = field.volume(i);
    B rockwork;
    geologyMesh(rockwork, vol);
    if (i == 3)
      drift(rockwork, vol.passage);
    else
      cavern(rockwork, vol);
    rock[i] = rockwork.finish();
  }
  B h;
  yard(h);
  head = h.finish();
  head.push_back(
      placard(U"FE1 SITE OFFICE", {11.811, -3.446, 3.458}, 2.429 * X, .342));
  head.push_back(
      placard(U"FE1 NORTH  /  IRON WORKS", {0, 1.542, 5.5}, 6.91 * X, .823));
  B trolley;
  trolley.box(orange, {0, 0, .82}, {1.224, 1.544, .848}, .117);
  trolley.box(charcoal, {0, 0, .369}, {1.211, 1.686, .196}, .033);
  for (double z : {.535, 1.203})
    trolley.box(steel, {0, 0, z}, {1.281, 1.599, .109}, .036);
  for (double x : {-.46, .46})
    for (double y : {-.556, .556})
      trolley.tube(steel, {x - .087, y, .397}, {x + .087, y, .397}, .192, 18);
  for (int i = -2; i <= 2; i++)
    trolley.box(navy, {.251 * i, -.788, .86}, {.041, .056, .661});
  cart = trolley.finish();
  B cartLoad;
  for (int i = 0; i < 35; i++)
    lump(cartLoad,
         {.94 * geology::fraction(i) - .47,
          1.2 * geology::fraction(i + 39) - .6,
          1.229 + geology::fraction(i + 77) * .139},
         V(.18), oxide, i);
  ore = cartLoad.finish();
}
} // namespace omg::industrial
