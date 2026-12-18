#include "game/industrial/fabrication.hpp"
namespace omg::industrial::shop {
V radial(V axis, double angle) {
  V u = normalize(cross(std::abs(axis.z) > .9 ? Y : Z, axis));
  return u * cos(angle) + cross(axis, u) * sin(angle);
}
void rim(Tooling &b, Finish f, V c, V n, double r, double tube, int segments) {
  b.patch(f, segments, 10, radial(n, 0),
          [&](double u, double v) {
            double a = v * 2 * pi;
            return c + radial(n, 2 * pi * u) * (r + tube * cos(a)) +
                   n * (tube * sin(a));
          },
          {r * 2 * pi, tube * 2 * pi});
}
void flange(Tooling &b, V c, V n, double r, int bolts, Finish f) {
  double h = .103 * r;
  b.tube(f, c - h * n, c + h * n, r, 48);
  rim(b, f, c + n * h, n, r * .97, r * .031, 48);
  for (int i = 0; i < bolts; i++) {
    V q = c + radial(n, 2 * pi * i / bolts) * (.826 * r) + n * h;
    double a = r * std::min(.102, 1.24 / bolts);
    b.tube(charcoal, q, q + n * (a * .29), a * 1.29, 10);
    b.tube(inox, q + n * (a * .26), q + n * (a * 1.29), a, 6);
    b.tube(edge, q + n * (a * 1.27), q + n * (a * 1.61), .54 * a, 8);
  }
}
void valve(Tooling &b, V c, double r) {
  Finish lacquer{{.6, .023, .008}, Surface::Enamel};
  b.tube(edge, c + 1.5 * r * Y, c, r * .161);
  b.tube(lacquer, c + .16 * r * Y, c - .125 * r * Y, r * .226, 20);
  rim(b, lacquer, c, Y, r, .097 * r);
  for (int i = 0; i < 5; i++)
    b.tube(lacquer, c, c + r * radial(Y, i * 2 * pi / 5), r * .049, 8);
}
void dial(Tooling &b, V c, double r, double reading) {
  b.tube(edge, c, c + .61 * r * Y, r, 40);
  b.tube(ivory, c, c - .026 * r * Y, .936 * r, 40);
  rim(b, inox, c, Y, r * .96, r * .085);
  auto tick = [&](double i) { return radial(-Y, pi * (1.24 - 1.48 * i)); };
  for (int i = 0; i <= 24; i++) {
    V a = tick(i / 24.);
    b.tube(i >= 21 ? red : black,
           c - .041 * r * Y + r * (i % 4 ? .743 : .628) * a,
           c - .041 * r * Y + .849 * r * a, r * .022, 6);
  }
  b.tube(red, c - .07 * r * Y - .17 * r * tick(reading),
         c - .07 * r * Y + .692 * r * tick(reading), r * .042);
  b.tube(black, c - .03 * r * Y, c - .122 * r * Y, .106 * r);
}
void hose(Tooling &b, Finish f, V p, V mid, V end, double r, bool braided) {
  V axis = normalize(cross(mid - p, end - mid));
  b.patch(f, braided ? 192 : 24, 16, -axis,
          [&](double u, double v) {
            auto point = mix(mix(p, mid, u), mix(mid, end, u), u);
            V tangent = normalize(mix(mid - p, end - mid, u));
            double relief = braided
                                ? 1. + .047 * cos(2 * pi * (56 * u + 4 * v)) +
                                      .032 * cos(2 * pi * (56 * u - 4 * v))
                                : 1.;
            return point + r * relief *
                               (axis * cos(v * 2 * pi) +
                                cross(tangent, axis) * sin(v * 2 * pi));
          },
          {length(mid - p) + length(end - mid), 2 * pi * r});
}
void dome(Tooling &b, Finish f, V c, double radius, double rise) {
  b.patch(f, 80, 20, Z * rise,
          [&](double u, double v) {
            double a = 1.568 * v;
            return c + radius * cos(a) * radial(Z, u * 2 * pi) +
                   Z * (rise * sin(a));
          },
          {2 * pi * radius, 1.45 * radius});
  b.tube(f, c + (rise * .997) * Z, c + rise * Z, .01 * radius, 16);
}
void triangle(Tooling &b, Finish f, V a, V d, V e, V out) {
  auto &m = b.layers[f.kind];
  auto n = normalize(cross(d - a, e - a));
  if (dot(n, out) < 0) {
    std::swap(d, e);
    n = -n;
  }
  auto u = normalize(d - a), v = cross(n, u);
  for (auto p : {a, d, e}) {
    m.indices.push_back(unsigned(m.vertices.size()));
    m.vertices.push_back({p, n, f.c, {0, .51}, {dot(p, u), dot(p, v)}, {u, 1}});
  }
}
void quad(Tooling &b, Finish f, V a, V d, V e, V g, V out) {
  triangle(b, f, a, d, e, out);
  triangle(b, f, a, e, g, out);
}
void ladder(Tooling &b, V p, double width, double h) {
  for (double s : {-1., 1.}) {
    V a = p + s * width * .5 * X;
    b.box(inox, a + h * .5 * Z, {.051, .099, h}, .009);
    for (double z = .21; z < h - .7; z += 1.2)
      b.beam(steel, a + z * Z, a + z * Z + .303 * Y, .048, .051);
  }
  for (double z = .218; z < h - .6; z += .288)
    b.tube(inox, p + z * Z - width * .5 * X, p + z * Z + width * .5 * X, .022);
}
void rail(Tooling &b, V a, V d, double h, Finish finish) {
  int count = int(ceil(length(d - a) / 1.27));
  for (int i = 0; i <= count; i++) {
    auto p = mix(a, d, double(i) / count);
    b.tube(finish, p, p + h * Z, .024);
  }
  for (double z : {h * .5, h})
    b.tube(finish, a + z * Z, d + z * Z, .025);
}
void motor(Tooling &b, V p, double r, double h) {
  b.tube(edge, p, p + .17 * h * Z, r, 32);
  b.tube(steel, p + .17 * h * Z, p + h * Z, r * .857, 32);
  for (int i = 0; i < 24; i++) {
    V u = radial(Z, i * pi / 12);
    b.box(edge, p + u * r * .88 + .57 * h * Z, {r * .17, r * .068, h * .652}, 0,
          {u, cross(Z, u), Z});
  }
  b.tube(edge, p + .91 * h * Z, p + h * Z, r, 32);
  b.box(steel, p + .92 * r * X + .47 * h * Z, V(.65, .74, .79) * r, r * .087);
}
} // namespace omg::industrial::shop
