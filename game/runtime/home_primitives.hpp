#pragma once
#include "game/runtime/home_mesh.hpp"
#include <numbers>

namespace omg::city::home::detail {
using V = glm::vec3;
inline constexpr Vec X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
inline constexpr V iron{.026, .036, .039}, copper{.55, .304, .11},
    walnut{.24, .097, .036}, oak{.46, .256, .112}, chalk{.79, .749, .667},
    clay{.455, .222, .12}, green{.073, .168, .142}, limestone{.478, .448, .39};
struct Paint {
  V color;
  Finish kind{Finish::Plaster};
  float roughness{.73};
};

struct Builder {
  Mesh &m;
  void quad(Vec a, Vec b, Vec c, Vec d, Paint paint, Vec uvOrigin = {}) {
    auto t = glm::normalize(b - a), n = glm::normalize(glm::cross(t, d - a)),
         bitangent = glm::cross(n, t);
    auto at = unsigned(m.vertices.size());
    for (auto p : {a, b, c, d})
      m.vertices.push_back({V(p),
                            V(n),
                            paint.color,
                            finish(paint.kind, paint.roughness),
                            {float(glm::dot(p - uvOrigin, t)),
                             float(glm::dot(p - uvOrigin, bitangent))},
                            {V(t), 1}});
    m.indices.insert(m.indices.end(), {at, at + 1, at + 2, at, at + 2, at + 3});
  }
  void face(Box b, int axis, bool high, Paint paint, bool inward = false) {
    int u = (axis + 1) % 3, v = (axis + 2) % 3;
    if (high == inward)
      std::swap(u, v);
    Vec a = b.lo;
    if (high)
      a[axis] = b.hi[axis];
    Vec du{}, dv{};
    du[u] = b.size()[u];
    dv[v] = b.size()[v];
    if (du[u] > .00001 && dv[v] > .00001)
      quad(a, a + du, a + du + dv, a + dv, paint);
  }
  void box(Box b, Paint paint) {
    if (glm::any(glm::lessThanEqual(b.size(), Vec(.00001))))
      return;
    for (int k = 0; k < 3; k++)
      for (bool side : {false, true})
        face(b, k, side, paint);
  }
  void trim(Vec center, Vec size, Paint paint) {
    box({center - size * .5, center + size * .5}, paint);
  }
  // Circular section swept along the actual segment, including inclined
  // handrails.
  void tube(Vec a, Vec b, double r0, double r1, Paint paint, int count = 10) {
    if (glm::distance(a, b) < .0001)
      return;
    auto w = glm::normalize(b - a);
    auto u = glm::normalize(glm::cross(w, std::abs(w.z) < .95 ? Z : X));
    auto v = glm::cross(w, u);
    auto base = unsigned(m.vertices.size());
    for (int i = 0; i <= count; ++i) {
      double angle = 2. * std::numbers::pi * i / count;
      auto n = u * std::cos(angle) + v * std::sin(angle);
      auto t = glm::cross(w, n);
      auto normal = glm::normalize(n + (r0 - r1) / glm::distance(a, b) * w);
      for (int k = 0; k < 2; k++) {
        auto p = k ? b + n * r1 : a + n * r0;
        m.vertices.push_back(
            {V(p),
             V(normal),
             paint.color,
             finish(paint.kind, paint.roughness),
             {float(angle * (r0 + r1) * .5), float(k * glm::distance(a, b))},
             {V(t), 1}});
      }
      if (i < count) {
        unsigned j = base + i * 2;
        m.indices.insert(m.indices.end(),
                         {j, j + 2, j + 1, j + 1, j + 2, j + 3});
      }
    }
  }
  void rod(Vec a, Vec b, double radius, Paint paint, int sides = 10) {
    tube(a, b, radius, radius, paint, sides);
  }
};
inline void seal(Mesh &m) {
  if (!m.indices.empty())
    m.finalize();
}
} // namespace omg::city::home::detail
