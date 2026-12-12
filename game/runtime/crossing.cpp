#include "game/runtime/crossing.hpp"
#include <algorithm>
namespace omg::city {
namespace {
using V = glm::vec3;
constexpr V up{0, 0, 1}, concrete{.46, .44, .405}, rail{.72, .68, .55};
void wall(Mesh &m, V a, V b, V c, V d, V color) {
  auto t = glm::normalize(b - a);
  auto n = glm::cross(t, d - a);
  if (glm::length(n) < 1.e-6f)
    return;
  n = glm::normalize(n);
  unsigned i = m.vertices.size();
  for (auto p : {a, b, c, d})
    m.vertices.push_back({p, n, color, {0, .72}, {}, {t, 1}});
  m.indices.insert(m.indices.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
}
} // namespace
Mesh buildCrossing(const Alignment &path, const Grid &grid, Mesh &terrain) {
  Mesh m;
  std::vector<bool> roof(terrain.vertices.size()), floor(roof.size());
  float half = path.road == Road::Highway ? 10.f : 6.f;
  // Cut the approaches where the designed carriageway lies below the survey.
  // Keep the mountain roof intact over the covered part of a bore.
  for (unsigned i = 1; i < path.nodes.size(); ++i) {
    auto &end = path.nodes[i];
    V a = path.nodes[i - 1].position, b = end.position;
    auto t = glm::normalize(V(b.x - a.x, b.y - a.y, 0));
    V n{-t.y, t.x, 0};
    auto lane = [&](float lo, float hi, float lift, V color) {
      wall(m, a + n * lo + up * lift, b + n * lo + up * lift,
           b + n * hi + up * lift, a + n * hi + up * lift, color);
    };
    lane(-half, half, .18f, {.066, .073, .08});
    lane(-.23, .23, .21, {.96, .71, .15});
    for (float sign : {-1.f, 1.f}) {
      auto side = sign * half * n;
      lane(sign * (half - 1) - .15f, sign * (half - 1) + .15f, .21,
           {.95, .94, .85});
      if (half > 7) {
        auto mid = (a + b) * .5f + sign * half * .5f * n + .21f * up;
        wall(m, mid - .12f * n, mid + 4.f * t - .12f * n,
             mid + 4.f * t + .12f * n, mid + .12f * n, rail);
      }
      auto lo = a + side, hi = b + side;
      auto h = up * 1.1f;
      wall(m, lo, hi, hi + h, lo + h, rail);
      wall(m, hi, lo, lo + h, hi + h, concrete);
      wall(m, lo + h - n * .34f, hi + h - n * .34f, hi + h + n * .34f,
           lo + h + n * .34f, rail);
    }
    if (end.incoming == Crossing::Tunnel) {
      auto arc = [&](int j, float r) {
        auto q = j * 3.14159265f / 16;
        return r * std::cos(q) * n + (3.5f + .62f * r * std::sin(q)) * up;
      };
      for (int j = 0; j < 16; ++j) {
        auto u = arc(j, half + .4f), v = arc(j + 1, half + .4f);
        auto k = arc(j, half + 1.4f), l = arc(j + 1, half + 1.4f);
        wall(m, a + u, b + u, b + v, a + v, concrete * .65f);
        wall(m, b + k, a + k, a + l, b + l, concrete);
        if (path.nodes[i - 1].incoming != Crossing::Tunnel)
          wall(m, a + k, a + u, a + v, a + l, rail);
        if (i + 1 == path.nodes.size() ||
            path.nodes[i + 1].incoming != Crossing::Tunnel)
          wall(m, b + u, b + k, b + l, b + v, rail);
      }
      for (float side : {-1.f, 1.f}) {
        auto v = (half + .4f) * side * n;
        wall(m, a + v, b + v, b + v + 3.6f * up, a + v + 3.6f * up, concrete);
        wall(m, b + v, a + v, a + v + 3.6f * up, b + v + 3.6f * up, concrete);
      }
    } else if (end.incoming != Crossing::Surface) {
      for (float side : {-1.f, 1.f}) {
        auto v = side * half * n;
        wall(m, a + v, b + v, b + v - 2.f * up, a + v - 2.f * up, concrete);
        wall(m, b + v, a + v, a + v - 2.f * up, b + v - 2.f * up, concrete);
      }
      lane(-half, half, -2., concrete);
    }
    auto lo = glm::min(a, b) - V(half + 4), hi = glm::max(a, b) + V(half + 4);
    for (double y = std::floor(lo.y / 2.) * 2; y <= hi.y; y += Grid::pitch)
      for (double x = std::floor(lo.x / 2.) * 2; x <= hi.x; x += Grid::pitch) {
        if (std::max(std::abs(x), std::abs(y)) > grid.extent())
          continue;
        auto index = unsigned((y + grid.extent()) / Grid::pitch) * grid.side() +
                     unsigned((x + grid.extent()) / Grid::pitch);
        auto &v = terrain.vertices[index];
        auto d = glm::dot(v.position - a, t), length = glm::dot(b - a, t);
        if (d < -2 || d > length + 2 ||
            std::abs(glm::dot(v.position - a, n)) > half + 2)
          continue;
        auto z = glm::mix(a.z, b.z, d / length);
        if (end.incoming == Crossing::Tunnel) {
          if (v.position.z - z > 11.f) {
            roof[index] = true;
            continue;
          }
          floor[index] = true;
        }
        if (end.incoming == Crossing::Surface || v.position.z > z)
          v.position.z = z - .22f;
      }
  }
  for (auto &s : path.structures)
    if (s.kind != Crossing::Tunnel) {
      auto first = path.nodes[s.first].distance;
      for (unsigned i = 1; i < s.spans; ++i) {
        V p = path.at(first + s.meters * i / s.spans);
        V base{p.x, p.y, grid(Point(p)).height - 2};
        if (base.z + 2 >= p.z)
          continue;
        for (int j = 0; j < 12; ++j) {
          auto ring = [](float k) {
            return 1.6f *
                   V(std::cos(k * .5235988f), std::sin(k * .5235988f), 0);
          };
          auto a = ring(j), b = ring(j + 1);
          wall(m, base + a, base + b, p + b, p + a, concrete);
        }
      }
    }
  // The height field cannot represent two surfaces in one cell. Omit
  // triangles connecting the approach cut to the rock over the tunnel.
  std::vector<unsigned> ground;
  ground.reserve(terrain.indices.size());
  for (size_t k = 0; k < terrain.indices.size(); k += 3) {
    auto a = terrain.indices[k], b = terrain.indices[k + 1],
         c = terrain.indices[k + 2];
    if ((roof[a] || roof[b] || roof[c]) && (floor[a] || floor[b] || floor[c]))
      continue;
    ground.insert(ground.end(), {a, b, c});
  }
  terrain.indices = std::move(ground);
  terrain.subsets.clear();
  terrain.finalize();
  m.finalize();
  return m;
}
} // namespace omg::city
