#include "engine/settlement/contact.hpp"
#include <algorithm>
namespace omg::city {
namespace {
using D = glm::dvec3;
double cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }
void test(const Mesh &m, Point p, Surface kind, Contact &hit) {
  for (size_t i = 0; i < m.indices.size(); i += 3) {
    auto position = [&](int k) {
      return D(m.vertices[m.indices[i + k]].position);
    };
    auto a = position(0), u = position(1) - a, v = position(2) - a;
    double area = cross(Point(u), Point(v));
    if (std::abs(area) < 1.e-10)
      continue;
    Point d = p - Point(a);
    double x = cross(d, v) / area, y = cross(u, d) / area;
    if (x < -1.e-7 || y < -1.e-7 || x + y > 1.0000001)
      continue;
    double z = a.z + x * u.z + y * v.z;
    if (z > hit.elevation)
      hit = {kind, z, glm::normalize(glm::cross(u, v) * glm::sign(area))};
  }
}
} // namespace
Contact probe(const Snapshot &s, Point p) {
  if (!s.graph.edges.empty() && s.pavement.streets.indices.empty())
    throw std::invalid_argument("contact requires resident pavement");
  if (!s.grid)
    throw std::invalid_argument("street layer required");
  auto &g = *s.grid;
  auto height = [&](Point q) {
    return g(glm::clamp(q, Point(-g.extent()), Point(g.extent()))).height;
  };
  Point dx{.1, 0}, dy{0, .1};
  Contact hit{Surface::Terrain, g(p).height,
              glm::normalize(D(height(p - dx) - height(p + dx),
                               height(p - dy) - height(p + dy), .2))};
  test(s.pavement.streets, p, Surface::Roadway, hit);
  test(s.pavement.junctions, p, Surface::Intersection, hit);
  test(s.pavement.sidewalks, p, Surface::Sidewalk, hit);
  for (auto &b : s.buildings) {
    bool inside = true;
    auto &f = b.footprint;
    for (size_t i = 0; i < f.size(); ++i)
      if (cross(f[(i + 1) % f.size()] - f[i], p - f[i]) < 0)
        inside = false;
    if (inside && b.base + b.height > hit.elevation)
      hit = {Surface::Building, b.base + b.height, {0, 0, 1}, b.id};
  }
  return hit;
}
} // namespace omg::city
