#include "game/runtime/settlement_landscape.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace omg::city {
namespace {
using V = glm::vec3;
constexpr V up{0, 0, 1};
constexpr V soil{.265, .157, .081};

struct Canopy {
  V tint;
  double pitch;
  float height;
};
constexpr std::array<Canopy, unsigned(Crop::Count)> crops{
    {{{.64, .44, .102}, 2.8, .83},
     {{.31, .54, .125}, 2.6, .58},
     {{.217, .413, .042}, 2.9, 1.78},
     {{.58, .465, .13}, 2.8, .72},
     {{.26, .41, .086}, 3.2, 2.28},
     {{.093, .28, .042}, 7., 4.15},
     {{.23, .416, .069}, 2.55, .41},
     {{.135, .343, .057}, 2.9, 1.12},
     {{.343, .454, .105}, 4.5, .25},
     {{.057, .188, .064}, 6.5, 7.7}}};

// Clip a full-width planting row to the convex field, retaining headlands at
// both ends. The inward offset uses each actual edge's unit normal.
bool clip(const Polygon &poly, Point origin, Point axis, double inset,
          double &lo, double &hi) {
  for (size_t i = 0; i < poly.size(); ++i) {
    auto a = poly[i], d = poly[(i + 1) % poly.size()] - a;
    if (glm::length(d) < 1.e-8)
      continue;
    auto inward = glm::normalize(Point{-d.y, d.x});
    double slope = glm::dot(axis, inward);
    double h = inset - glm::dot(origin - a, inward);
    if (slope > 1.e-9)
      lo = std::max(lo, h / slope);
    else if (slope < -1.e-9)
      hi = std::min(hi, h / slope);
    else if (h > 1.e-8)
      return false;
    if (hi - lo < 1.)
      return false;
  }
  return true;
}
unsigned vertex(Mesh &mesh, V point, V normal, V tint) {
  unsigned i = mesh.vertices.size();
  auto tangent = glm::normalize(
      glm::cross(std::abs(normal.z) > .9f ? V{0, 1, 0} : up, normal));
  mesh.vertices.push_back({point, normal, tint, {0, .85f}, {}, {tangent, 1}});
  return i;
}
void quad(Mesh &m, unsigned a, unsigned b, unsigned c, unsigned d) {
  m.indices.insert(m.indices.end(), {a, b, c, a, c, d});
}
void orchardTree(Mesh &m, V base, const Canopy &c, bool timber) {
  constexpr unsigned sides = 6;
  auto ring = [&](float z, float radius, V tint) {
    auto i = unsigned(m.vertices.size());
    for (unsigned j = 0; j < sides; ++j) {
      auto angle = j * 1.04719755f;
      auto n = V{std::cos(angle), std::sin(angle), 0};
      vertex(m, base + up * z + n * radius, glm::normalize(n + .42f * up),
             tint);
    }
    return i;
  };
  auto join = [&](unsigned a, unsigned b) {
    for (unsigned j = 0; j < sides; ++j) {
      auto k = (j + 1) % sides;
      quad(m, a + j, a + k, b + k, b + j);
    }
  };
  auto stem = ring(-.2f, .18f, soil);
  auto end = ring(1.95f, .115f, soil);
  join(stem, end);
  auto low = ring(1.28f, .87f, c.tint * .62f);
  auto mid = ring(timber ? 2.3f : 2.52f, 1.94f, c.tint);
  auto high = ring(c.height * .87f, timber ? .56f : 1.27f, c.tint * 1.2f);
  join(low, mid);
  join(mid, high);
  auto top = vertex(m, base + c.height * up, up, c.tint * 1.34f);
  for (unsigned j = 0; j < sides; ++j) {
    auto k = (j + 1) % sides;
    m.indices.insert(m.indices.end(),
                     {high + j, high + k, top, low + k, low + j, end});
  }
}

void rows(Mesh &m, const Grid &g, const Field &f) {
  auto &poly = f.boundary;
  if (poly.size() < 3 || f.practice == Practice::Fallow)
    return;
  auto row = cropRows(g, f);
  auto u = row.axis, v = Point{-u.y, u.x};
  V across(v, 0.);
  auto &c = crops.at(unsigned(f.crop));
  bool trees =
      f.practice == Practice::Orchard || f.practice == Practice::Forestry;
  bool roof = f.practice == Practice::Greenhouse;
  bool grazed =
      f.practice == Practice::Pasture || f.practice == Practice::Ranch;
  double width = trees       ? 2.
                 : roof      ? 2.65
                 : f.terrace ? 1.48
                 : grazed    ? .2
                             : .32 * row.pitch;
  auto [lower, upper] =
      std::ranges::minmax(poly, {}, [&](Point p) { return glm::dot(p, v); });
  double start = glm::dot(lower, v), length = glm::dot(upper - lower, v);
  unsigned count = std::max(1u, unsigned(length / row.pitch));
  for (unsigned i = 0; i < count; ++i) {
    auto origin =
        v * (start + .5 * length + (i - .5 * (count - 1)) * row.pitch);
    double lo = -g.extent() * 2, hi = -lo;
    if (!clip(poly, origin, u, width + .21, lo, hi))
      continue;
    if (trees) {
      unsigned n = std::max(1u, unsigned((hi - lo) / row.pitch) + 1);
      for (unsigned j = 0; j < n; ++j) {
        auto q = origin + u * (.5 * (hi + lo) + (j - .5 * (n - 1)) * row.pitch);
        orchardTree(m, V(q, g(q).height), c, f.crop == Crop::Timber);
      }
      continue;
    }
    // Shared cross-sections follow the sampled terrain. A broad, level
    // bench and a retaining face replace the narrow ridges on terraces.
    unsigned steps = unsigned(std::ceil((hi - lo) / (roof ? 3. : 4.)));
    auto stride = roof || f.terrace ? 5u : 3u;
    for (unsigned j = 0; j <= steps; ++j) {
      auto q = origin + u * std::lerp(lo, hi, double(j) / steps);
      auto left = q - width * v, right = q + width * v;
      float a = g(left).height, b = g(right).height;
      float z = g(q).height;
      auto base = unsigned(m.vertices.size());
      V tint = c.tint * (i % 3 == 0 ? .94f : 1.f);
      if (roof) {
        z = std::max({z, a, b});
        V film = j % 3 == 0 ? V{.63, .78, .79} : V{.78, .88, .84};
        vertex(m, V(left, a - .2f), -across, film * .61f);
        vertex(m, V(left, z + 2.1f), glm::normalize(up - across), film);
        vertex(m, V(q, z + 3.3f), up, film);
        vertex(m, V(right, z + 2.1f), glm::normalize(up + across), film);
        vertex(m, V(right, b - .2f), across, film * .61f);
        if (j == 0 || j == steps) {
          for (unsigned k = 1; k < 4; ++k) {
            unsigned x = base + k, y = x + 1;
            if (!j)
              std::swap(x, y);
            m.indices.insert(m.indices.end(), {base, x, y});
          }
        }
      } else if (f.terrace) {
        z = std::max({a, b, z}) + .115f;
        vertex(m, V(left, a - .12f), -across, soil);
        vertex(m, V(left, z), up, tint * .69f);
        vertex(m, V(q, z + c.height * .56f), up, tint);
        vertex(m, V(right, z), up, tint * .69f);
        vertex(m, V(right, b - .12f), across, soil);
      } else {
        vertex(m, V(left, a - .09f), glm::normalize(up - across), tint * .53f);
        vertex(m, V(q, z + c.height), up, tint);
        vertex(m, V(right, b - .09f), glm::normalize(up + across), tint * .53f);
      }
      if (j)
        for (unsigned k = 0; k + 1 < stride; ++k) {
          auto index = base + k;
          quad(m, index - stride, index, index + 1, index + 1 - stride);
        }
    }
  }
}
} // namespace

CropRows cropRows(const Grid &g, const Field &f) {
  auto &c = crops.at(unsigned(f.crop));
  double pitch = f.practice == Practice::Greenhouse ? 6.8
                 : f.terrace                        ? 3.65
                                                    : c.pitch;
  V tint = f.practice == Practice::Fallow  ? soil
           : f.practice == Practice::Paddy ? V{.088, .245, .195}
                                           : c.tint;
  Point axis{1, 0};
  double longest = 0.;
  for (size_t i = 0; i < f.boundary.size(); ++i) {
    auto d = f.boundary[(i + 1) % f.boundary.size()] - f.boundary[i];
    if (glm::length(d) > longest) {
      longest = glm::length(d);
      axis = d / longest;
    }
  }
  if (f.terrace && !f.boundary.empty()) {
    auto center =
        std::accumulate(f.boundary.begin(), f.boundary.end(), Point{}) /
        double(f.boundary.size());
    auto h = [&](Point d) {
      return g(glm::clamp(center + d, Point(-g.extent()), Point(g.extent())))
          .height;
    };
    Point contour{h({0, -2}) - h({0, 2}), h({2, 0}) - h({-2, 0})};
    if (glm::length(contour) > .01)
      axis = glm::normalize(contour);
  }
  return {axis, pitch, tint};
}
std::shared_ptr<Mesh> farmMesh(const Snapshot &s) {
  if (!s.grid || s.fields.empty())
    return {};
  auto m = std::make_shared<Mesh>();
  for (auto &f : s.fields)
    rows(*m, *s.grid, f);
  if (m->indices.empty())
    return {};
  m->finalize();
  return m;
}
} // namespace omg::city
