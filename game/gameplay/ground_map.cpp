#include "game/gameplay/neighborhood.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city::home {
namespace {
int bin(double x) { return int(std::floor(x / 6.)); }
double cross(Point a, Point b) { return a.x * b.y - b.x * a.y; }
} // namespace
void GroundMap::add(const Mesh &m) {
  for (size_t i = 0; i < m.indices.size(); i += 3) {
    auto pos = [&](size_t k) {
      return Vec(m.vertices.at(m.indices.at(i + k)).position);
    };
    auto a = pos(0), b = pos(1), c = pos(2);
    double area = cross(Point(b - a), Point(c - a));
    if (std::abs(area) < 1.e-10)
      continue;
    auto lo = glm::min(a, glm::min(b, c)), hi = glm::max(a, glm::max(b, c));
    auto index = unsigned(faces_.size());
    faces_.push_back({a, b - a, c - a, 1. / area});
    for (int x = bin(lo.x); x <= bin(hi.x); ++x)
      for (int y = bin(lo.y); y <= bin(hi.y); ++y)
        cells_[{x, y}].push_back(index);
  }
}
GroundMap::GroundMap(const Snapshot &s, const Mesh &paths)
    : grid_(s.grid.value()) {
  add(s.pavement.streets);
  add(s.pavement.junctions);
  add(s.pavement.sidewalks);
  add(paths);
}
double GroundMap::height(Point p) const {
  if (!(std::max(std::abs(p.x), std::abs(p.y)) < grid_.extent() - .35))
    return -std::numeric_limits<double>::infinity();
  double h = grid_(p).height;
  auto cell = cells_.find({bin(p.x), bin(p.y)});
  if (cell != cells_.end())
    for (auto i : cell->second) {
      auto &[a, u, v, inverse] = faces_[i];
      double x = cross(p - Point(a), Point(v)) * inverse;
      double y = cross(Point(u), p - Point(a)) * inverse;
      if (x >= -1.e-7 && y >= -1.e-7 && x + y <= 1.0000001)
        h = std::max(h, a.z + x * u.z + y * v.z);
    }
  return h;
}
double Address::distance(Point p) const {
  auto q = p - building->footprint.front();
  Point local{glm::dot(q, x), glm::dot(q, y)};
  return glm::length(local - glm::clamp(local, Point(0.), Point(width, depth)));
}
void Residence::fit() {
  if (!rooms.empty())
    return;
  for (auto &r : plan.rooms) {
    auto contents = furnish(plan, r);
    furniture.insert(furniture.end(), contents.obstacles.begin(),
                     contents.obstacles.end());
    rooms.push_back(contents.mesh.indices.empty()
                        ? nullptr
                        : std::make_shared<Mesh>(std::move(contents.mesh)));
  }
}
} // namespace omg::city::home
