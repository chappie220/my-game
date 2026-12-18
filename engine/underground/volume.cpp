#include "engine/underground/volume.hpp"
#include <algorithm>
namespace omg::underground {
sdf::Grid Volume::grid() { return {{-15.983, -2.172, -12.136}, .5}; }
std::vector<sdf::Key> Volume::chunks() {
  std::vector<sdf::Key> keys;
  for (int i = 0; i < 2; i++)
    for (int j = 0; j < 3; j++)
      for (int k = 0; k < 2; k++)
        keys.push_back({i, j, k});
  return keys;
}
Volume::Volume(Passage form) : passage(form) {
  using enum Kind;
  auto &c = passage;
  if (c.kind != Drift) {
    auto rng = [&](int i) {
      return geology::fraction(1771 * i + int(c.kind) * 1337);
    };
    for (int i = 1; i <= 180; i++) {
      double y = 9 + 24 * rng(i),
             x = (i % 2 ? 1 : -1) * (1.56 + 6 * rng(i + 501));
      double z = c.floor({x, y});
      if (c.voidDistance({x, y, z + .27}) > 0)
        continue;
      double r = .059 + .413 * pow(rng(i + 333), 2);
      formations.push_back(
          {{x, y, z + .017}, r, .77 * r, i * .52, Formation::Shape::Scree});
    }
    if (c.kind == Karst)
      for (int i = 1; i <= 116; i++) {
        double x = 12 * rng(i) - 6, y = 13.2 + 19 * rng(342 + i);
        double bed = c.floor({x, y});
        if (c.voidDistance({x, y, bed + 2}) > -.4)
          continue;
        bool down = i % 3;
        if (!down && std::abs(x) < 1.65)
          continue;
        double h = bed;
        if (down) {
          h += 2;
          while (c.voidDistance({x, y, h}) < 0)
            h += .13;
        }
        double radius = .092 + .56 * pow(rng(i + 71), 2);
        double len = radius * (down ? 7.9 : 4.83);
        formations.push_back({{x, y, h},
                              radius,
                              down ? -len : len,
                              0,
                              Formation::Shape::Calcite});
      }
    if (c.kind == Fissure)
      for (int i = 0; i < 48; i++) {
        double y = 14 + i * .409, x = (i % 2 ? -1 : 1) * (2.57 + rng(i));
        V p{x, y, c.floor({x, y}) - .55};
        double h = 3.1 + rng(61 + i) * 6.;
        formations.push_back(
            {p, .41 + .347 * rng(i + 90), h, 0, Formation::Shape::Column});
      }
  }
  sdf::Field field([&](sdf::Vec p) { return form.density({p.x, p.y, p.z}); });
  mesh = sdf::extract(field, grid(), chunks());
  for (auto &v : mesh.vertices) {
    auto n = field.gradient(v.p, .04);
    normals.push_back({n.x, n.y, n.z});
  }
  for (unsigned i = 0; i < mesh.faces.size(); i++) {
    auto f = mesh.faces[i].v;
    auto y = [&](auto j) { return int(mesh.vertices[j].p.y + 3); };
    for (int j = std::min({y(f[0]), y(f[1]), y(f[2])});
         j <= std::max({y(f[0]), y(f[1]), y(f[2])}); j++)
      strips.at(j).push_back(i);
  }
}
std::optional<double> Volume::ground(Point q) const {
  double z = passage.floor(q);
  if (q.y < 4.1 && std::abs(q.x) < 1.55)
    return 0.;
  if (q.y > 34 || q.y < 4 || passage.voidDistance(V(q, z + .48)) > -.26 ||
      passage.voidDistance(V(q, z + 1.81)) > -.26)
    return {};
  if (passage.kind == Kind::River && z < passage.lake + .12)
    return {};
  for (auto &f : formations) {
    if (f.origin.z > z + 2. && f.origin.z + f.rise > z + 2.)
      continue;
    if (f.shape == Formation::Shape::Scree && f.rise < .14)
      continue;
    if (glm::distance(Point(f.origin), q) < f.radius + .26)
      return {};
  }
  auto v = [&](unsigned i) {
    auto p = mesh.vertices[i].p;
    return V(p.x, p.y, p.z);
  };
  auto cross = [](Point a, Point b) { return a.x * b.y - a.y * b.x; };
  for (auto i : strips.at(int(q.y + 3))) {
    auto f = mesh.faces[i].v;
    auto p = v(f[0]), a = v(f[1]) - p, b = v(f[2]) - p;
    double d = cross(a, b);
    if (d <= 0)
      continue;
    double u = cross(q - Point(p), b) / d, t = cross(a, q - Point(p)) / d;
    if (u >= -1.e-8 && t >= -1.e-8 && u + t <= 1.00000001) {
      double hit = p.z + a.z * u + b.z * t;
      if (std::abs(hit - z) < .48)
        return hit;
    }
  }
  return {};
}
} // namespace omg::underground
