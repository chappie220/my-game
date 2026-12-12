#include "game/runtime/metro_surface.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city::metro {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
V substrate(const Neighborhood &c) {
  if (c.built()) {
    float density = float(c.density);
    return glm::mix(V(.13, .19, .09), V(.43, .40, .35), .28f + .64f * density);
  }
  if (c.terrain == GroundType::Ocean)
    return {.016, .105, .164};
  if (c.terrain == GroundType::Wetland)
    return {.09, .24, .144};
  if (c.terrain == GroundType::Mountain)
    return {.035, .108, .05};
  if (c.pattern == Pattern::Farmland)
    return {.085, .159, .051};
  return glm::mix(V(.17, .194, .076), V(.031, .121, .063),
                  float(std::clamp(c.soil + .22, 0., 1.)));
}

template <class T>
T interpolate(const std::array<T, 4> &q, double u, double v) {
  return glm::mix(glm::mix(q[0], q[1], u), glm::mix(q[3], q[2], u), v);
}
std::array<unsigned, 4> indices(const Plan &p, unsigned i) {
  auto a = i + i / p.side;
  return {a, a + 1, a + p.side + 2, a + p.side + 1};
}
} // namespace
SurveySurface::SurveySurface(const Plan &p)
    : patches_(p.cells.size()), corners_((p.side + 1) * (p.side + 1)) {
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    const auto &c = p.cells[i];
    auto &patch = patches_[i];
    bool shore = false;
    for (unsigned j = 0; j < 4; ++j) {
      auto neighbor = p.neighbor(i, j);
      if (neighbor != none)
        shore |= (p.cells[neighbor].terrain == GroundType::Ocean) !=
                 (c.terrain == GroundType::Ocean);
    }
    patch.watercourse = c.terrain == GroundType::River ||
                        c.terrain == GroundType::Wetland || shore;
    patch.cuts = patch.watercourse || c.built() || c.node != none ? 4 : 1;
    if (c.terrain == GroundType::River)
      for (unsigned j = 0; j < 4; ++j) {
        auto neighbor = p.neighbor(i, j);
        if (neighbor != none && p.cells[neighbor].built())
          patch.cuts = 8;
      }
    if (i < p.side || i + p.side >= p.cells.size() || !(i % p.side) ||
        !((i + 1) % p.side))
      patch.cuts = 1;
    for (auto k : indices(p, i)) {
      corners_[k].color += substrate(c);
      corners_[k].count += 1.f;
    }
  }
  for (auto &c : corners_)
    c.color /= c.count;
  for (unsigned i = 0; i < p.links.size(); ++i) {
    auto &l = p.links[i];
    if (l.crossing != Crossing::RiverBridge)
      continue;
    auto [a, b] = std::minmax(l.a, l.b);
    unsigned step = a % p.side == b % p.side ? p.side : 1;
    for (auto j = a + step; j < b; j += step) {
      patches_[j].cuts = 16;
      patches_[j].bridge = i;
    }
  }
}

double SurveySurface::grade(const Plan &p, unsigned i, Point q, double u,
                            double v, double base, double sampled) const {
  auto &patch = patches_[i];
  if (!patch.watercourse || p.cells[i].built() || p.cells[i].node != none)
    return base;
  // Preserve the exact bank stations. Between them sample the river profile
  // rather than stretching a plane across a valley.
  auto weight = glm::smoothstep(0., .17, std::min({u, v, 1. - u, 1. - v}));
  double h = std::lerp(base, sampled, weight);
  if (patch.bridge == none)
    return h;
  const auto &deck = p.links[patch.bridge].deck;
  double nearest = 110., level = h;
  for (unsigned k = 1; k < deck.size(); ++k) {
    auto a = Point(deck[k - 1]), d = Point(deck[k]) - a;
    auto t = std::clamp(glm::dot(q - a, d) / glm::dot(d, d), 0., 1.);
    auto distance = glm::distance(q, a + t * d);
    if (distance < nearest) {
      nearest = distance;
      level = std::lerp(deck[k - 1].z, deck[k].z, t);
    }
  }
  // Taper the cut to zero at each surveyed abutment and on the sides. Allow
  // for the whole 26 m carriageway and one tessellation interval either side.
  auto axis = glm::normalize(Point(deck.back() - deck.front()));
  double end = std::min(glm::dot(q - Point(deck.front()), axis),
                        glm::dot(Point(deck.back()) - q, axis));
  double clearance = glm::smoothstep(0., 58., end);
  double bank = 1. - glm::smoothstep(54., 110., nearest);
  return std::lerp(h, std::min(h, level - 3.4 * clearance),
                   bank * glm::smoothstep(0., 12., end));
}

double SurveySurface::height(const Plan &p, unsigned i, Point q) const {
  auto &c = p.cells.at(i);
  Point st = coordinates(c, q);
  double z = ground(c, q);
  if (patches_[i].watercourse)
    z = grade(p, i, q, st.x, st.y, z, planet::sample(p.world, p.up(q)).height);
  return std::max(0., z);
}

Vertex SurveySurface::vertex(const Plan &p, unsigned i, double u,
                             double v) const {
  auto &c = p.cells[i];
  auto &h = c.heights;
  auto xy = interpolate(c.corners, u, v);
  double z = std::lerp(std::lerp(h[0], h[1], u), std::lerp(h[3], h[2], u), v);
  auto at = indices(p, i);
  std::array<V, 4> palette;
  for (int k = 0; k < 4; ++k)
    palette[k] = corners_[at[k]].color;
  V color = interpolate(palette, u, v);
  float water = c.terrain == GroundType::Ocean ? 1.f : 0.f;
  if (patches_[i].watercourse) {
    auto s = planet::sample(p.world, p.up(xy));
    z = grade(p, i, xy, u, v, z, s.height);
    water = std::max(s.water, glm::smoothstep(.93f, .97f, s.incision));
    color = glm::mix(color, V{.016, .136, .178}, water);
  }
  auto ix =
      glm::mix(c.corners[1] - c.corners[0], c.corners[2] - c.corners[3], v);
  auto iy =
      glm::mix(c.corners[3] - c.corners[0], c.corners[2] - c.corners[1], u);
  D dx{ix, std::lerp(h[1] - h[0], h[2] - h[3], v)};
  D dy{iy, std::lerp(h[3] - h[0], h[2] - h[1], u)};
  return {V(xy, std::max(0., z)),
          V(glm::normalize(glm::cross(dx, dy))),
          color,
          {water, .78f},
          {},
          {V(glm::normalize(dx)), 1}};
}

// The coarser of two adjoining patches explicitly includes the finer edge
// samples. This also closes long oblique seams after projection to the sphere.
void SurveySurface::append(Mesh &m, const Plan &p, unsigned i) const {
  unsigned n = patches_[i].cuts;
  std::array<unsigned, 4> pieces;
  for (unsigned side = 0; side < 4; ++side) {
    auto neighbor = p.neighbor(i, side);
    pieces[side] =
        neighbor == none ? 1u : std::max(1u, patches_[neighbor].cuts / n);
  }
  auto add = [&](double x, double y) {
    m.vertices.push_back(vertex(p, i, x / n, y / n));
    return unsigned(m.vertices.size() - 1);
  };
  unsigned first = m.vertices.size();
  for (unsigned y = 0; y <= n; ++y)
    for (unsigned x = 0; x <= n; ++x)
      add(x, y);
  for (unsigned y = 0; y < n; ++y)
    for (unsigned x = 0; x < n; ++x) {
      auto a = first + y * (n + 1) + x, b = a + n + 1;
      std::array counts{y == 0 ? pieces[0] : 1u, x + 1 == n ? pieces[1] : 1u,
                        y + 1 == n ? pieces[2] : 1u, x == 0 ? pieces[3] : 1u};
      if (std::ranges::max(counts) == 1) {
        m.indices.insert(m.indices.end(), {a, a + 1, b + 1, a, b + 1, b});
        continue;
      }
      auto mid = add(x + .5, y + .5);
      std::array perimeter{a, a + 1, b + 1, b};
      constexpr std::array corners{Point(0., 0.), Point(1., 0.), Point(1., 1.),
                                   Point(0., 1.)};
      for (unsigned edge = 0; edge < 4; ++edge) {
        auto next = (edge + 1) % 4;
        unsigned prev = perimeter[edge];
        for (unsigned k = 1; k <= counts[edge]; ++k) {
          auto q =
              glm::mix(corners[edge], corners[next], double(k) / counts[edge]);
          auto current =
              k == counts[edge] ? perimeter[next] : add(x + q.x, y + q.y);
          m.indices.insert(m.indices.end(), {mid, prev, current});
          prev = current;
        }
      }
    }
}

Mesh SurveySurface::surroundings(const Plan &p) const {
  // Only the free-standing survey camera needs this apron. Planet mode has
  // its own streamed terrain. Share the exact four rim contours, then sample
  // the same world definition at progressively larger distances.
  Mesh m;
  auto n = p.side;
  for (unsigned i = 0; i < n; ++i)
    m.vertices.push_back(vertex(p, i, 0., 0.));
  for (unsigned i = 0; i < n; ++i)
    m.vertices.push_back(vertex(p, (i + 1) * n - 1, 1., 0.));
  for (unsigned i = 0; i < n; ++i)
    m.vertices.push_back(vertex(p, n * n - 1 - i, 1., 1.));
  for (unsigned i = 0; i < n; ++i)
    m.vertices.push_back(vertex(p, (n - 1 - i) * n, 0., 1.));
  auto count = unsigned(m.vertices.size());
  unsigned last = 0;
  double distance = 0.;
  for (double step = p.pitch; distance < 190000.; step *= 1.56) {
    distance += step;
    auto start = unsigned(m.vertices.size());
    for (unsigned i = 0; i < count; ++i) {
      auto base = m.vertices[i];
      auto q = Point(base.position);
      // Shift the whole rim at a common scale to preserve star-shaped edges.
      q *= 1. + distance / (.5 * p.pitch * n);
      auto site = planet::sample(p.world, p.up(q));
      auto norm = glm::transpose(p.frame.axes) * site.normal;
      auto mix = float(glm::smoothstep(0., 3200., distance));
      auto color =
          glm::mix(base.albedo,
                   site.height > 0. ? site.color : V{.016, .105, .164}, mix);
      m.vertices.push_back({V(q, std::max(0., site.height)),
                            V(norm),
                            color,
                            {site.water, .78f},
                            {},
                            {1, 0, 0, 1}});
      unsigned j = (i + 1) % count;
      m.indices.insert(m.indices.end(), {last + i, start + i, start + j,
                                         last + i, start + j, last + j});
    }
    last = start;
  }
  return m;
}
} // namespace omg::city::metro
