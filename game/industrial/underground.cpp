#include "game/industrial/fabrication.hpp"
namespace omg::industrial {
namespace {
using namespace underground;
using enum Kind;
using B = Tooling;
constexpr Finish oreStone{{.369, .238, .183}, Surface::Ore},
    stone{{.39, .306, .212}, Surface::Stone},
    cement{{.47, .48, .45}, Surface::Concrete};
// A fracture has a few large planes and a chipped bevel on either edge.
// Split faces at their actual ridges, independent of the DC rock normals.
void fragment(B &b, V o, V size, Finish f, double phase) {
  using namespace shop;
  auto rand = [&](int n) {
    return geology::fraction(uint64_t(std::abs(phase) * 13923) + n);
  };
  constexpr int N = 7;
  std::array<V, N> lo, hi, middle;
  for (int i = 0; i < N; i++) {
    double a = phase + 2 * pi * (i + .4 * rand(i)) / N;
    V d = radial(Z, a) * (.82 + .34 * rand(13 + i));
    lo[i] = o + size * (d * (.6 + .35 * rand(31 + i)) +
                        V(-.09, .08, -.63 - .28 * rand(24 + i)));
    hi[i] = o + size * (d * (.43 + .375 * rand(41 + i)) +
                        V(.18, -.123, .56 + .31 * rand(62 + i) + .27 * d.x));
    middle[i] = o + size * (d + Z * (.38 * rand(88 + i) - .19));
  }
  V crown = o + size * V(.13, -.15, .93), base = o - size * V(.13, .04, .9);
  for (int i = 0; i < N; i++) {
    int j = (i + 1) % N;
    V out = (middle[i] + middle[j]) * .5 - o;
    auto face = Finish{f.c * float(.73 + .38 * rand(115 + i)), f.kind};
    triangle(b, face, hi[i], hi[j], crown, Z);
    triangle(b, face, lo[i], lo[j], base, -Z);
    quad(b, face, lo[i], lo[j], middle[j], middle[i], out);
    quad(b, face, middle[i], middle[j], hi[j], hi[i], out);
  }
}
void basalt(B &b, V p, double r, double h, unsigned key) {
  using namespace shop;
  auto random = [&](unsigned i) { return geology::fraction(key * 83 + i); };
  V axis{.11 + .08 * (random(14) - .5), .07 * random(19), 1};
  double rotation = .4 * random(5);
  Finish basaltSkin{{.132, .136, .146}, Surface::Basalt};
  // Truncated hexagon. Short connecting faces form rock chips at the arrises.
  using Ring = std::array<V, 12>;
  auto ring = [&](double z, double radius, unsigned cut) {
    Ring row;
    for (int i = 0; i < 6; i++) {
      V a = radial(Z, rotation + pi * i / 3),
        d = radial(Z, rotation + pi * (i + 1) / 3);
      auto end = [&](int j, V direction) {
        return p + axis * z +
               radius * (.94 + .11 * random(34 + j)) * direction +
               Z * (.19 * r * direction.x + .16 * r * direction.y +
                    .21 * r * random(cut * 8 + 55 + j));
      };
      V u = end(i, a), v = end((i + 1) % 6, d);
      row[2 * i] = mix(u, v, .066);
      row[2 * i + 1] = mix(u, v, .934);
    }
    return row;
  };
  auto sides = [&](const Ring &a, const Ring &d, Finish f) {
    for (int i = 0; i < 12; i++) {
      int j = (i + 1) % 12;
      auto dir = (a[i] + a[j]) * .5 - p;
      dir -= axis * dir.z;
      quad(b, f, a[i], a[j], d[j], d[i], dir);
    }
  };
  int n = 2 + int(h * .77);
  Ring last = ring(0, r, 0);
  for (int k = 1; k <= n; k++) {
    double top = h * (k == n ? 1. : (k - .33 + .51 * random(k * 9)) / n);
    auto lower = ring(top - .051, r, k), lip = ring(top, r * .921, k);
    sides(last, lower, basaltSkin);
    sides(lower, lip, basaltSkin);
    if (k == n) {
      V center = p + axis * h + .082 * r * Z;
      for (int i = 0; i < 12; i++)
        triangle(b, basaltSkin, lip[i], lip[(i + 1) % 12], center, Z);
    } else {
      auto seam = ring(top + .022, r * .914, k);
      last = ring(top + .072, r, k);
      sides(lip, seam, random(k + 86) > .68 ? shop::oxide : black);
      sides(seam, last, basaltSkin);
    }
  }
}
void flowstone(B &b, const Passage &c) {
  using namespace shop;
  for (double side : {-1., 1.}) {
    for (int k = 0; k < 9; k++) {
      auto rng = [&](int j) {
        return geology::fraction((side < 0 ? 713 : 1734) + k * 131 + j);
      };
      double phase = rng(2) * 2 * pi;
      double y = 16.83 + 1.72 * k + 1.11 * rng(0),
             x = side * (3.36 + 2.412 * rng(1));
      double bed = c.floor({x, y}), top = bed + 2;
      while (c.voidDistance({x, y, top}) < 0)
        top += .12;
      if (top <= bed + 2.1)
        continue;
      Finish calcite{Color(.725, .501, .289) * float(.65 + .44 * rng(4)),
                     Surface::Calcite};
      // Travertine shelves crumble along bedding planes, with large slabs
      // under smaller spalls. Their exposed edges have independent fractures.
      for (int i = 0; i < 13; i++) {
        double t = rng(5 + i);
        V o{x + side * (.88 * t + .38), y + 2.75 * (rng(18 + i) - .5),
            bed + t * .894 - .16};
        double r = .47 + 1.08 * rng(32 + i);
        fragment(b, o, {r, r * .83, .22 + .39 * rng(46 + i)}, calcite,
                 phase + i * .77);
      }
      // A curtain is a scalloped sheet. Its long folds die away at the
      // lower lip instead of becoming triangles at each high frequency peak.
      double fall = 1.71 + (top - bed) * (.148 + .48 * rng(62));
      auto drape = [&](double u, double v) {
        double a = phase + 35 * u + 1.41 * sin(8 * u + phase) + .46 * v;
        double edge = .818 + .133 * sin(7 * u + phase) +
                      .058 * cos(17 * u + phase) + .046 * sin(a);
        double fold =
            (.125 * cos(a) + .061 * cos(1.71 * a) + .022 * sin(4 * a)) *
            (1.24 - .62 * v);
        return V{x + side * (fold + .314 * sin(u * 6 + phase) + .191 * v * v),
                 y + 2.24 * (u - .5), top + 1.224 - fall * v * edge};
      };
      b.patch(calcite, 104, 32, -side * X, drape, {1.7, 3.7});
      for (int i = 0; i < 13; i++) {
        double u = (i + .5) / 13., span = .119 + .948 * pow(rng(102 + i), 1.76);
        V foot = drape(u, 1.);
        b.patch(calcite, 28, 17, -X,
                [&](double t, double v) {
                  double a = t * 2 * pi;
                  double r = (.015 + .106 * pow(1. - v, 1.41)) *
                             (1. + .14 * cos(6 * a + phase));
                  return foot + r * radial(Z, a) + Z * (-span * v + .259);
                },
                {.49, span});
      }
      if (rng(64) < .58)
        continue;
      // Branches of one drip converge into a root at the foot, not a
      // freestanding set of equal-width shafts.
      for (int j = 0; j < 6; j++) {
        double a0 = phase + 2.4 * j,
               reach = (j == 0 ? 1. : .216 + .611 * rng(78 + j));
        double thick = (j == 0 ? .318 : .087 + .123 * rng(87 + j));
        V o = V{x, y, bed - .42} +
              radial(Z, a0) * (j == 0 ? 0. : .26 + .38 * rng(93 + j));
        b.patch(calcite, 48, 42, -X,
                [&](double u, double v) {
                  double a = 2 * pi * u;
                  double twist = .43 * sin(5 * v + a0);
                  double base =
                      .247 + 2.48 * pow(1 - v, 2.35) + .39 * pow(v, 5.);
                  if (j != 0)
                    base = (.75 + 1.12 * pow(1 - v, 2.)) *
                           (1. - .996 * glm::smoothstep(.83, 1., v));
                  double r =
                      thick * base *
                      (1. + .135 * cos(9 * a + twist) + .11 * sin(15 * a + a0) +
                       .086 * sin(27 * v + a0) + .121 * cos(3 * a + 8 * v));
                  return o + V{r * cos(a) + .081 * sin(6 * v + a0),
                               r * sin(a) + .143 * cos(v * 4 + a0),
                               (top - bed + 1.103) * v * reach};
                },
                {1.3, 4.});
      }
    }
  }
}
void geologyMesh(B &b, const Volume &vol) {
  auto &c = vol.passage;
  auto &m = b.layers[c.kind == River     ? Surface::Wet
                     : c.kind == Fissure ? Surface::Basalt
                     : c.kind == Karst   ? Surface::Calcite
                                         : Surface::Stone];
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
      hue = {.295, .186, .111};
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
  if (c.kind == Karst) {
    flowstone(b, c);
    // A fractured limestone cap runs back into the blind end of the chamber.
    for (int i = 0; i < 68; i++) {
      double x = 7.8 * geology::fraction(183 + i) - 3.9;
      double z = 5.41 * geology::fraction(582 + i);
      double breadth = .513 + geology::fraction(i + 37);
      fragment(b, {x, 34.75, c.floor({x, 34.75}) + z},
               {breadth, .52 + .54 * geology::fraction(27 + i), .56 * breadth},
               {{.47, .314, .196}, Surface::Calcite}, i + .171);
    }
  }
  if (c.kind == Karst || c.kind == Fissure)
    for (int i = 0; i < 442; i++) {
      double r = .018 + .112 * pow(geology::fraction(711 + i), 2);
      double x = (i % 2 ? 1 : -1) * (.58 + 2.37 * geology::fraction(353 + i)),
             y = 15 + 18 * geology::fraction(91 + i);
      fragment(b, {x, y, c.floor({x, y}) + .17 * r}, {1.34 * r, r, .72 * r},
               c.kind == Karst
                   ? stone
                   : Finish{Color(.153, .141, .12), Surface::Basalt},
               i + .557);
    }
  unsigned group = 0;
  for (auto &form : vol.formations) {
    auto p = form.origin;
    auto radius = form.radius;
    if (form.shape == Volume::Formation::Shape::Scree)
      fragment(b, p, V(1, .76, .77) * radius,
               c.kind == Fissure ? charcoal : stone, form.phase);
    else if (form.shape == Volume::Formation::Shape::Column) {
      basalt(b, p, radius, form.rise, ++group);
      for (int j = 0; j < 3; j++) {
        V q = p + V(-std::copysign(.47, p.x), .373 * (j - 1), -.24);
        double h =
            1. + geology::fraction(55 + group * 6 + j) * (.56 * form.rise);
        basalt(b, q, .47 * radius, h, 300 + group * 3 + j);
        fragment(b, {q.x, q.y, q.z + .773}, V(.396, .468, .41),
                 {{.182, .173, .16}, Surface::Basalt}, h);
      }
    } else {
      double x = p.x, y = p.y, h = p.z, len = std::abs(form.rise);
      bool down = form.rise < 0;
      Finish calcium{{.821, .577, .328}, Surface::Calcite};
      b.patch(calcium, 48, 32, -X,
              [&](double u, double v) {
                double a = u * 2 * pi, twist = .56 * sin(4 * v + x);
                double r =
                    radius *
                    (.008 + .64 * pow(1 - v, down ? .71 : .39) +
                     .53 * pow(1 - v, 3.6)) *
                    (1 + .12 * cos(11 * a + twist) + .08 * sin(19 * a + twist) +
                     .071 * sin(33 * v + x) + .073 * cos(16 * v + 3 * a));
                return V{x + r * cos(a) + .074 * sin(3.5 * v + y),
                         y + r * sin(a) + .085 * v,
                         h + (down ? -1. : 1.) * (len * v - .46)};
              },
              {2 * pi * radius, len});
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
      b.box(navy, p + 1.16 * Z, {.162, .049, 2.18});
      for (double f : {-.089, .089})
        b.box(steel, p + 1.16 * Z + f * X, {.039, .216, 2.18});
      b.box(charcoal, p + .16 * Z, {.43, .406, .29}, .028);
    }
    // Sweep an I section along the ellipse. Its web and both flanges
    // retain their spacing through the crown and share the radial joints.
    auto arch = [&](double a, double offset, double axial) {
      return pt(2.46 * cos(a), y, 2.23 + 2.29 * sin(a)) +
             offset * normalize(V{2.29 * cos(a), 0, 2.46 * sin(a)}) + Y * axial;
    };
    auto strip = [&](Finish f, double r0, double r1, double z0, double z1) {
      for (int j = 0; j < 42; j++) {
        double a = pi * j / 42, d = pi * (j + 1) / 42;
        auto section = [&](double radius, double z, double radius2, double z2,
                           V n) {
          shop::quad(b, f, arch(a, radius, z), arch(d, radius, z),
                     arch(d, radius2, z2), arch(a, radius2, z2), n);
        };
        V n{cos(a), 0, sin(a)};
        section(r0, z0, r0, z1, -n);
        section(r1, z0, r1, z1, n);
        section(r0, z0, r1, z0, -Y);
        section(r0, z1, r1, z1, Y);
      }
    };
    strip(navy, -.073, .073, -.021, .021);
    for (double r : {-.089, .089})
      strip(steel, r - .017, r + .017, -.108, .108);
    for (double a : {.72, 1.571, 2.42}) {
      V u{cos(a), 0, sin(a)};
      auto q = arch(a, 0, -.039);
      b.box(shop::iron, q, {.136, .04, .454}, .008, {u, Y, cross(u, Y)});
      for (int j = -1; j <= 1; j++) {
        auto bolt = q + cross(u, Y) * (.139 * j);
        b.tube(steel, bolt, bolt - .068 * Y, .039, 6);
      }
    }
    b.tube(navy, pt(.51, y, 3.937), pt(.51, y, 4.49), .02);
    wicket(b, pt(.51, y, 3.93));
    shop::rim(b, shop::iron, pt(.51, y, 3.861), Z, .148, .015, 20);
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
  for (double y = 3.6; y < 33.; y += 2.56) {
    for (double s : {-1., 1.}) {
      for (int i = 0; i < 7; i++) {
        auto a = pt(s * 2.61, y - .09, .197 + i * .324),
             d = pt(s * 2.61, y + 2.643, .197 + i * .324);
        if (y < 18.8 || y > 23.9 || s > 0)
          b.beam(i % 3 ? Finish{Color(.171, .118, .073) *
                                    float(.83 + .24 * sin(i * 2.4 + y)),
                                Surface::Wood}
                       : shop::iron,
                 a, d, .089, .301);
      }
      auto p = pt(s * 2.46, y - .143, 2.237);
      b.box(shop::iron, p, {.343, .094, .591}, .016);
      for (double x : {-.106, .106})
        for (double z : {-.19, .19}) {
          V q = p + V(x, -.045, z);
          b.tube(shop::inox, q, q - Y * .047, .049, 6);
        }
      for (int j = 0; j < 10; j++) {
        double a = j * pi / 20;
        b.beam(shop::iron, pt(s * 2.631 * cos(a), y, 2.23 + 2.412 * sin(a)),
               pt(s * 2.631 * cos(a), y + 2.56, 2.23 + 2.412 * sin(a)), .092,
               .241);
      }
    }
    V flange = pt(-1.373, y - .079, 3.39);
    shop::rim(b, steel, flange, Y, .464, .042);
    for (int i = 0; i < 14; i++) {
      V q = flange + .466 * shop::radial(Y, 2 * pi * i / 14);
      b.tube(shop::inox, q, q - Y * .071, .021, 6);
    }
  }
  for (int i = 0; i < 335; i++) {
    double x = 5.4 * geology::fraction(i) - 2.7,
           z = .35 + 3.72 * geology::fraction(i + 830);
    double r = .134 + .431 * geology::fraction(i + 921);
    fragment(b,
             pt(x, 34.58 + .35 * sin(1.3 * x + .68 * z) + .19 * cos(4 * z), z),
             {1.7 * r, r * 1.23, .792 * r}, i % 3 ? oreStone : stone, i);
  }
  b.box(blue, pt(-3.38, 23, .59), {2.12, .78, 1.14}, .073);
  for (int i = 0; i < 5; i++)
    b.box(silver, pt(-3.38, 22.59, .31 + .162 * i), {1.89, .054, .042});
}
void sheave(B &b, V c, double r) {
  using namespace shop;
  for (double side : {-1., 1.}) {
    rim(b, rust, c + side * .09 * Y, Y, r, .072, 64);
    rim(b, iron, c + side * .081 * Y, Y, r - .116, .044, 64);
    b.box(steel, c + side * .335 * Y - .19 * Z, {.478, .246, .46}, .047);
  }
  rim(b, black, c, Y, r - .018, .074, 64);
  b.tube(edge, c - Y * .515, c + Y * .515, .093, 32);
  flange(b, c - Y * .508, -Y, .202, 8);
  for (int j = 0; j < 14; j++) {
    V v = radial(Y, 2 * pi * j / 14);
    b.beam(rust, c + v * .125, c + v * (r - .098), .108, .089);
  }
}
void fan(B &b, V p) {
  using namespace shop;
  b.tube(black, p, p + .25 * Y, 1.182, 48);
  b.patch(steel, 64, 1, X, [&](double u, double v) {
    return p + radial(Y, 2 * pi * u) * 1.222 - Y * .612 * v;
  });
  for (double t : {0., .55, .62})
    rim(b, iron, p - Y * t, Y, 1.221, .049, 56);
  for (int i = 0; i < 10; i++) {
    double phase = i * pi / 5;
    b.patch(inox, 12, 10, -Y, [&](double u, double v) {
      double a = phase + .37 * u + .39 * v;
      return p + radial(Y, a) * (.185 + .948 * v) -
             Y * (.12 + .21 * u + .084 * sin(v * pi));
    });
  }
  flange(b, p - .38 * Y, -Y, .341, 10);
  b.patch(iron, 32, 12, -Y, [&](double u, double v) {
    return p + radial(Y, 2 * pi * u) * (.254 - .109 * v) - Y * (.4 + .168 * v);
  });
  b.tube(edge, p - .55 * Y, p - .57 * Y, .147, 24);
  for (int i = -10; i <= 10; i++) {
    double x = .112 * i, h = sqrt(1.199 * 1.199 - x * x);
    b.tube(steel, p + V(x, -.627, -h), p + V(x, -.627, h), .009, 6);
    b.tube(steel, p + V(-h, -.644, x), p + V(h, -.644, x), .009, 6);
  }
  for (int i = 0; i < 24; i++) {
    V a = p - .63 * Y + 1.223 * radial(Y, pi * i / 12);
    b.tube(inox, a, a - .063 * Y, .027, 6);
  }
  for (double s : {-1., 1.}) {
    V base{p.x + .78 * s, p.y - .32, .19};
    b.beam(iron, base, base + Z * 1.49, .132, .162);
    b.box(cement, base, {.555, .83, .384}, .034);
  }
}
void hopper(B &b) {
  using namespace shop;
  V c{4.91, -4.928, 0};
  for (double s : {-1., 1.})
    for (double t : {-1., 1.}) {
      V p = c + V(1.429 * s, 1.36 * t, 0);
      b.box(cement, p + .13 * Z, {.57, .59, .272}, .026);
      b.box(iron, p + Z * 2.188, {.104, .249, 4.13});
      for (double a : {-.119, .119})
        b.box(iron, p + V(a, 0, 2.199), {.053, .312, 4.12});
      b.beam(steel, p + .41 * Z, p + V(-2.86 * s, 0, 3.74), .107, .092);
      b.beam(iron, p + .35 * Z, p + V(0, -2.72 * t, 3.74), .119, .093);
      b.beam(iron, p + Z * 3.783, p + V(-1.429 * s, 0, 3.783), .17, .334);
    }
  b.box(edge, c + Z * 2.31, {1.773, 1.86, 1.711}, .11);
  for (int j = 0; j < 8; j++)
    b.box(iron, c + V(0, -.967, 1.755 + .173 * j), {1.645, .126, .074});
  for (double z : {3.265, 3.578, 5.73, 6.144, 7.107}) {
    double w = z > 5 ? 3.88 : 1.82;
    b.box(rust, c + z * Z, {w, w * .831, .152}, .026);
  }
  for (int i = 0; i < 4; i++) {
    V n = radial(Z, i * pi * .5), u = cross(Z, n);
    auto corner = [&](double x, double v) {
      return c +
             (n * (i % 2 ? .831 : 1.) + u * x * (i % 2 ? 1. : .831)) *
                 (.851 + 1.027 * std::min(1., v * 1.66)) +
             Z * (3.22 + v * 3.89);
    };
    for (auto [l, h] : {std::pair{0., .603}, std::pair{.603, 1.}}) {
      quad(b, iron, corner(-1, l), corner(1, l), corner(1, h), corner(-1, h),
           n);
      for (int j = -3; j <= 3; j++)
        b.beam(rust, corner(j / 3., l), corner(j / 3., h), .116, .094);
    }
  }
  b.box(iron, c + Z * 7.068, {3.66, 3.04, .089});
  for (int j = -24; j <= 24; j++)
    b.box(steel, c + V(.083 * j, -1.796, 3.855), {.047, .99, .129});
  for (double y : {-2.212, -1.386})
    b.box(edge, c + V(0, y, 3.769), {4.36, .128, .238});
  rail(b, c + V(-2.12, -2.209, 3.864), c + V(2.12, -2.209, 3.864), 1.036);
  for (double side : {-1., 1.})
    rail(b, c + V(2.12 * side, -2.209, 3.864),
         c + V(2.12 * side, -1.319, 3.864), 1.036);
  ladder(b, c + V(-1.586, -2.497, 0), .547, 4.974);
  for (double z : {2.48, 3.158, 3.84, 4.58})
    rim(b, safety, c + V(-1.586, -2.626, z), Z, .406, .021);
  V start = c + V(0, -.435, .837), end = c + V(5.93, -.435, 3.104);
  b.beam(black, start, end, .67, .149);
  for (double side : {-1., 1.}) {
    V off = Y * side * .407;
    b.beam(iron, start + off, end + off, .1, .229);
    b.beam(steel, start + off - .567 * Z, end + off - .567 * Z, .081, .124);
    for (int i = 0; i < 10; i++)
      b.beam(steel, mix(start, end, i * .1) + off,
             mix(start, end, (i + 1) * .1) + off - .567 * Z, .054, .047);
    V stop = end + off - .631 * Z;
    b.beam(iron, stop, stop - Z * stop.z, .093, .139);
  }
  for (int j = 0; j <= 10; j++) {
    V p = mix(start, end, j * .1);
    b.tube(steel, p - .43 * Y, p + .43 * Y, .127, 16);
  }
  b.box(edge, c + Z * 1.35, {1.04, 1.27, .736}, .039);
}
void yard(B &b) {
  using namespace shop;
  for (double s : {-1., 1.}) {
    V a{3.31 * s, 2.457, 0};
    b.box(cement, a + 2.47 * Z, {1.07, 3.79, 4.963}, .092);
    b.beam(cement, a + 4.63 * Z, a + V(s * 2., -1.77, .398), .786, .881);
    for (double y : {.32, 3.61}) {
      auto joint = [&](double z) { return V{s * (3.394 - .163 * z), y, z}; };
      b.beam(iron, joint(0), joint(10.785), .289, .339);
      for (double k : {-.161, .161})
        b.beam(rust, joint(0) + Y * k, joint(10.785) + Y * k, .39, .046);
      for (double z = 5.82; z < 9.9; z += 1.404) {
        b.beam(steel, joint(z),
               joint(z + 1.404) - X * (s * (6.788 - .326 * (z + 1.404))), .135,
               .136);
        if (s > 0)
          b.beam(iron, joint(z), joint(z) - X * (s * (6.788 - .326 * z)), .114,
                 .135);
        b.box(iron, joint(z), {.475, .431, .49}, .014);
      }
    }
    for (int i = 0; i < 6; i++) {
      double h = 1.766 * i;
      V p{s * (3.394 - .163 * h), .32, h}, q = p - .288 * s * X + 1.766 * Z;
      b.beam(steel, p, q + Y * 3.29, .135, .118);
      b.beam(steel, p + Y * 3.29, q, .118, .117);
    }
    b.box(iron, {s * 3.39, .32, .216}, {.976, .911, .431}, .018);
    b.box(safety, {s * 2.48, .11, .759}, {.152, .191, 1.509}, .038);
    for (double z : {.307, .717, 1.127})
      b.box(black, {s * 2.48, .11, z}, {.157, .199, .147});
  }
  b.box(cement, {0, 2.46, 5.278}, {7.76, 3.825, .817}, .042);
  b.box(iron, {0, .191, 5.312}, {7.514, .27, .935}, .016);
  for (double z : {5.811, 9.984}) {
    b.box(edge, {0, 1.932, z}, {5.56, 4.234, .173});
    for (double k : {-.24, 4.098})
      rail(b, {-2.776, k, z}, {2.776, k, z}, .87);
    for (double x : {-2.72, 2.72})
      rail(b, {x, -.196, z}, {x, 4.088, z}, .873);
  }
  ladder(b, {-2.057, -.495, 5.811}, .479, 5.152);
  for (double y : {.824, 2.824}) {
    sheave(b, {0, y, 11.352}, 1.255);
    for (double side : {-1., 1.})
      b.beam(steel, {side * .671, y, 10.034}, {0, y, 11.352}, .179, .215);
    b.tube(black, {.72, y, 12.391}, {8.7, y - 2., 5.51}, .039);
  }
  for (double z : {.4, 2.05, 3.7, 5.35})
    for (double s : {-1., 1.}) {
      for (int i = 0; i < 18; i++) {
        double x = s * (3.72 + .61 * i +
                        .39 * geology::fraction(i * 38 + int(z * 10)));
        double h = 11.36 - .045 * x * x;
        fragment(b, {x, 4.6 + z * .332, h * .52 + z - 3.49},
                 {1.543, 2.68, 2.19}, stone, i + z);
      }
    }
  for (int k = 0; k < 74; k++) {
    double x = (k % 2 ? 1. : -1.) * (4.6 + 8.7 * geology::fraction(173 + k));
    double z = 11.9 - .037 * x * x;
    fragment(b, {x, 8.47 + 1.9 * geology::fraction(431 + k), z - 2.6},
             {1.58, 2.196, 2.362 + geology::fraction(94 + k)}, stone,
             11. + .552 * k);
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
  fan(b, {-7.04, -3.434, 2.256});
  fan(b, {-10.06, -3.434, 2.256});
  for (int i = 0; i < 9; i++)
    b.box(steel, {-12.37, -3.452, 1.451 + .183 * i}, {.941, .235, .081});
  for (double s : {-1., 1.}) {
    V crest{8.7, -.15, 6.74}, eave = crest + V(s * 2.847, 0, -1.832);
    b.beam(navy, crest, eave, 4.824, .174);
    triangle(b, steel, crest - Y * 2.356, eave - Y * 2.356,
             crest - Y * 2.356 - Z * 1.837, -Y);
  }
  for (double y : {-1.176, .824}) {
    b.tube(edge, {8.696, y - .628, 5.321}, {8.696, y + .628, 5.321}, .467, 32);
    for (int j = -5; j <= 5; j++)
      rim(b, black, {8.696, y + .103 * j, 5.321}, Y, .461, .051);
  }
  hopper(b);
  for (int i = 0; i < 625; i++) {
    auto random = [&](int n) { return geology::fraction(i * 31 + n); };
    double x = random(1) * 2 - 1, y = random(2) * 2 - 1;
    double height = std::max(0., 1. - hypot(x, y));
    double r = .094 + .231 * random(3);
    V p{8.506 + 2.64 * x, -6.07 + 1.073 * y,
        r * .417 + 1.828 * height * random(4)};
    fragment(b, p, {r * 1.213, r, r * .873},
             random(5) < .24 ? iron : shop::oxide, random(6) * 201);
  }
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
      placard(U"FE1 NORTH  /  IRON WORKS", {0, .041, 5.32}, 4.936 * X, .761));
  using namespace shop;
  B trolley;
  for (double y : {-.563, .563}) {
    trolley.tube(iron, {-.613, y, .401}, {.613, y, .401}, .082);
    for (double s : {-1., 1.}) {
      V p{s * .46, y, .401}, n = X * s;
      trolley.tube(edge, p - .061 * n, p + .064 * n, .192, 36);
      trolley.tube(iron, p - .115 * n, p - .061 * n, .228, 36);
      rim(trolley, inox, p + .061 * n, n, .179, .012);
      flange(trolley, p + .096 * n, n, .108, 6, iron);
      trolley.box(iron, p + V(s * .118, 0, .089), {.108, .236, .274}, .022);
    }
  }
  for (double s : {-1., 1.}) {
    trolley.box(iron, {s * .558, 0, .647}, {.155, 1.81, .162}, .016);
    trolley.box(iron, {0, s * .902, .628}, {1.328, .169, .237}, .021);
    trolley.box(iron, {0, s * 1.041, .588}, {.281, .219, .144}, .027);
    rim(trolley, edge, {0, s * 1.183, .58}, Z, .099, .026, 24);
    trolley.tube(iron, {0, s * .791, .694}, {0, s * .791, 1.064}, .117, 24);
    flange(trolley, {0, s * .831, 1.054}, Y * s, .116, 6);
    for (int i = -3; i <= 3; i++) {
      V p{i * .136, .996 * s, .663};
      trolley.tube(steel, p, p + .033 * s * Y, .029, 6);
    }
    for (double y : {-.69, 0., .69})
      trolley.beam(rust, {.277 * s, y, .72}, {.731 * s, y, 1.477}, .067, .056);
    trolley.box(iron, {.727 * s, 0, 1.482}, {.079, 1.65, .091}, .014);
    trolley.box(iron, {0, .8 * s, 1.482}, {1.456, .074, .088}, .012);
    for (int j = -6; j <= 6; j++) {
      V p{j * .103, s * .84, 1.482};
      trolley.tube(steel, p, p + s * .019 * Y, .017, 8);
    }
    for (double sign : {-1., 1.}) {
      V a{.275 * sign, .787 * s, .73}, d{.723 * sign, .787 * s, 1.461};
      trolley.beam(rust, a, d, .065, .072);
      for (int i = 1; i < 8; i++) {
        V p = mix(a, d, i * .125) + .03 * s * Y;
        trolley.tube(steel, p, p + .018 * s * Y, .018, 8);
      }
    }
    quad(trolley, iron, {.286 * s, -.786, .705}, {.286 * s, .786, .705},
         {.724 * s, .786, 1.48}, {.724 * s, -.786, 1.48}, X * s);
    quad(trolley, iron, {-.286, .778 * s, .705}, {.286, .778 * s, .705},
         {.724, .778 * s, 1.48}, {-.724, .778 * s, 1.48}, Y * s);
  }
  trolley.box(iron, {0, 0, .731}, {.59, 1.558, .069});
  cart = trolley.finish();
  B cartLoad;
  cartLoad.box(oreStone, {0, 0, 1.31}, {1.069, 1.478, .267}, .07);
  for (int j = 0; j < 138; j++) {
    double x = geology::fraction(29 * j) * 1.13 - .565,
           y = geology::fraction(29 * j + 1) * 1.318 - .659;
    double r = .058 + .11 * geology::fraction(29 * j + 2);
    fragment(cartLoad, {x, y, 1.409 + .254 * (1. - hypot(x / .65, y / .887))},
             {r, r * .822, r * .883}, j % 3 ? oreStone : iron, j * 1.23);
  }
  ore = cartLoad.finish();
}
} // namespace omg::industrial
