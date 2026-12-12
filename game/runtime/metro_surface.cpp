#include "game/runtime/metro_surface.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city::metro {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
// Vertex metadata shared by the regular and transition variants of mesh.frag.
// Above the climate terrain tag (1), below-zero tags are facade profiles.
constexpr float surveyTag = 2.f;
float waterWeight(const planet::Surface &s) {
  // At the coast planet::sample clamps the bed to sea level but keeps
  // bathymetry in its water weight. Preserve the zero contour of that bed.
  const float shore = 1.f - glm::smoothstep(-15.f, 8.f, 0.f);
  float marine = .5f + 2.5f * (s.water - shore);
  // Match routeGround's 50% river crossing threshold (incision 0.9625).
  float inland = (s.incision - .925f) / .075f;
  return std::clamp(std::max(marine, inland), 0.f, 1.f);
}
Vertex terrainVertex(Point xy, double z, V normal, V color, float water) {
  normal = glm::normalize(glm::mix(normal, V(0, 0, 1), water));
  auto tangent = glm::normalize(V(normal.z, 0.f, -normal.x));
  return {V(xy, std::max(0., z)), normal,        color,
          {water, surveyTag},     glm::vec2(xy), {tangent, 1}};
}
// Inland cover comes from the same planet as the horizon. Keep open water
// out of the lowland palette so a coarse sample cannot tint a dry neighbor.
V landCover(const planet::Surface &site) {
  return glm::mix(V(.135, .193, .082), site.color,
                  float(glm::smoothstep(0., 80., site.height)));
}
V substrate(const Neighborhood &c, V natural) {
  if (c.built()) {
    float density = float(c.density);
    return glm::mix(V(.13, .19, .09), V(.43, .40, .35), .28f + .64f * density);
  }
  if (c.pattern == Pattern::Farmland)
    return {.085, .159, .051};
  return natural;
}

// The park occupies a real street block. Only replace its contribution at
// the corners it reaches, leaving other frontages, plazas and fields alone.
bool planted(const Plan &p, unsigned i, unsigned corner) {
  const auto &cell = p.cells[i];
  if (cell.built() && cell.waterfront)
    for (const auto &b : p.blocksOf(i))
      if ((b.space == Space::WaterfrontPark ||
           b.space == Space::GreenCorridor) &&
          glm::distance(cell.corners[corner], p.nodes[b.nodes[corner]].point) <
              .001)
        return true;
  return false;
}

// Estimate ground cover once at survey resolution. Incision approximates
// access to river water; raised bars drain faster than nearby depressions.
// Measure relief (m) against the uncut, continuous survey grade so neither
// bridge excavation nor sampling order can change a bank's moisture.
float riparianCover(const Features &f, const planet::Surface &s, double grade) {
  float valley = glm::smoothstep(.48f, .93f, s.incision);
  // Terrain vegetation already discounts gravel, rock, snow and marine sand.
  float plants = glm::smoothstep(.08f, .67f, s.vegetation);
  float warmth = glm::smoothstep(270.f, 286.f, float(f.temperature));
  float moisture = glm::smoothstep(.05f, .68f, float(f.moisture));
  float drainage = glm::smoothstep(-1.f, 1.5f, float(s.height - grade));
  return valley * plants * warmth * (.4f + .6f * moisture) *
         (1.f - .72f * drainage);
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
  if (p.cells.empty())
    return;
  // Only the broad substrate varies on this coarse lattice. Sample the
  // waterline below at full mesh resolution, including outside the city.
  constexpr unsigned stride = 4;
  const unsigned width = (p.side - 1) / stride + 2;
  std::vector<V> cover(width * width);
  for (unsigned y = 0; y < width; ++y)
    for (unsigned x = 0; x < width; ++x) {
      unsigned i = std::min(y * stride, p.side - 1) * p.side +
                   std::min(x * stride, p.side - 1);
      cover[y * width + x] =
          landCover(planet::sample(p.world, p.up(p.cells[i].center)));
    }
  auto natural = [&](unsigned x, unsigned y) {
    auto j = (y / stride) * width + x / stride;
    std::array palette{cover[j], cover[j + 1], cover[j + width + 1],
                       cover[j + width]};
    auto fraction = [&](unsigned k) {
      auto offset = k % stride;
      auto span = std::min(stride, p.side - 1 - (k - offset));
      return span ? double(offset) / span : 0.;
    };
    return interpolate(palette, fraction(x), fraction(y));
  };
  std::vector<std::uint8_t> counts(corners_.size());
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
    // The outer survey stores channel incision at cell centers but has
    // no river classification. Carry those channels into the horizon rings.
    if (!patch.watercourse && c.pattern == Pattern::Outside &&
        c.terrain != GroundType::Ocean && c.incision > .7) {
      patch.watercourse = true;
      patch.cuts = 2;
    }
    if (c.terrain == GroundType::River)
      for (unsigned j = 0; j < 4; ++j) {
        auto neighbor = p.neighbor(i, j);
        if (neighbor != none && p.cells[neighbor].built())
          patch.cuts = 8;
      }
    if (i < p.side || i + p.side >= p.cells.size() || !(i % p.side) ||
        !((i + 1) % p.side))
      patch.cuts = 1;
    // Include all incident quads, even across separately submitted chunks.
    auto at = indices(p, i);
    V color = substrate(c, natural(i % p.side, i / p.side));
    for (unsigned j = 0; j < 4; ++j) {
      auto &corner = corners_[at[j]];
      auto side = [&](unsigned k) {
        return D(c.corners[k] - c.corners[j], c.heights[k] - c.heights[j]);
      };
      corner.normal += V(glm::cross(side((j + 1) % 4), side((j + 3) % 4)));
      corner.color += planted(p, i, j) ? V(.073, .206, .065) : color;
      ++counts[at[j]];
      if (patch.watercourse && corner.water < 0.f) {
        auto site = planet::sample(p.world, p.up(c.corners[j]));
        corner.water = waterWeight(site);
        corner.canopy = riparianCover(p.region.features, site, c.heights[j]);
      }
    }
  }
  for (unsigned i = 0; i < corners_.size(); ++i) {
    auto &c = corners_[i];
    c.color /= float(counts[i]);
    c.normal = glm::normalize(c.normal);
  }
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
  // In a skewed chart the abutment can be oblique to the deck. Measure
  // distance from each actual bank edge so the entire landing keeps its
  // shared elevation, including either shoulder of the road.
  auto bankDistance = [&](unsigned cell, unsigned edge) {
    auto &points = p.cells[cell].corners;
    auto e = glm::normalize(points[(edge + 1) % 4] - points[edge]);
    return glm::dot(q - points[edge], Point(e.y, -e.x));
  };
  auto &link = p.links[patch.bridge];
  auto [a, b] = std::minmax(link.a, link.b);
  unsigned side = a % p.side == b % p.side ? 2u : 1u;
  double end = std::min(bankDistance(a, side), bankDistance(b, (side + 2) % 4));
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
  std::array<glm::vec4, 4> palette;
  std::array<V, 4> normals;
  for (int k = 0; k < 4; ++k) {
    const auto &corner = corners_[at[k]];
    palette[k] = glm::vec4(corner.color, corner.canopy);
    normals[k] = corner.normal;
  }
  // Outside the detailed river samples, fade out through the same corners
  // used for the neighboring park or undeveloped land.
  auto cover = interpolate(palette, u, v);
  float water = c.terrain == GroundType::Ocean ? 1.f : 0.f;
  bool eastWest = u == 0. || u == 1., northSouth = v == 0. || v == 1.;
  if (eastWest && northSouth) {
    unsigned k = v == 0. ? unsigned(u) : 3u - unsigned(u);
    float corner = corners_[at[k]].water;
    if (corner >= 0.f)
      water = corner;
  } else {
    bool sample = patches_[i].watercourse;
    if (!sample && (eastWest || northSouth)) {
      unsigned edge = v == 0. ? 0 : u == 1. ? 1 : v == 1. ? 2 : 3;
      auto other = p.neighbor(i, edge);
      sample = other != none && patches_[other].watercourse;
    }
    if (sample) {
      auto s = planet::sample(p.world, p.up(xy));
      cover.w = riparianCover(p.region.features, s, z);
      z = grade(p, i, xy, u, v, z, s.height);
      water = waterWeight(s);
    }
  }
  V color = glm::mix(V(cover), V(.028, .117, .038), cover.w);
  return terrainVertex(xy, z, interpolate(normals, u, v), color, water);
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
  // Four angular stations per interval. Coarse intervals alias the first
  // station so adjacent rings can share a fan without a T-junction.
  using Stations = std::array<unsigned, 4>;
  std::vector<Stations> last(count), next(count);
  for (unsigned i = 0; i < count; ++i)
    last[i].fill(i);
  std::vector<std::pair<Vertex, bool>> row(count);
  // Preserve channels just beyond the chart before widening distant rings.
  // Roughly one percent of chart radius, down to half a neighborhood.
  const double radius = .5 * p.pitch * n;
  const double spacing = std::max(.5 * p.pitch, .011 * radius);
  double distance = 0.;
  for (double step = spacing; distance < 190000.;) {
    distance += step;
    if (distance > 8000.)
      step *= 1.5;
    // Shift the whole rim at a common scale to preserve star-shaped edges.
    double scale = 1. + distance / radius;
    auto mix = float(glm::smoothstep(0., 3200., distance));
    auto sample = [&](Point base, V tint) {
      auto q = base * scale;
      auto site = planet::sample(p.world, p.up(q));
      // finish() rotates the local up to the radial once for the whole chart.
      auto tilt = q / p.world.radius;
      auto norm = glm::transpose(p.frame.axes) * site.normal;
      norm -= D(tilt * norm.z, -glm::dot(tilt, Point(norm)));
      auto v = terrainVertex(q, site.height, V(glm::normalize(norm)),
                             glm::mix(tint, landCover(site), mix),
                             waterWeight(site));
      return std::pair{v, site.incision > .4f && site.height > 0.};
    };
    for (unsigned i = 0; i < count; ++i)
      row[i] = sample(Point(m.vertices[i].position), m.vertices[i].albedo);
    for (unsigned i = 0; i < count; ++i) {
      unsigned j = (i + 1) % count;
      next[i].fill(unsigned(m.vertices.size()));
      auto &[a, channel] = row[i];
      auto &[b, nearby] = row[j];
      m.vertices.push_back(a);
      bool shore = (a.metalRough.x > .5f) != (b.metalRough.x > .5f);
      if (!channel && !nearby && !shore)
        continue;
      auto p0 = m.vertices[i], p1 = m.vertices[j];
      for (unsigned k = 1; k < next[i].size(); ++k) {
        double t = double(k) / next[i].size();
        auto q = glm::mix(Point(p0.position), Point(p1.position), t);
        next[i][k] = unsigned(m.vertices.size());
        m.vertices.push_back(
            sample(q, glm::mix(p0.albedo, p1.albedo, t)).first);
      }
    }
    for (unsigned i = 0; i < count; ++i)
      for (unsigned k = 0; k < next[i].size(); ++k) {
        auto j = k + 1 == next[i].size() ? (i + 1) % count : i;
        auto l = (k + 1) % next[i].size();
        auto a = last[i][k], b = next[i][k], c = next[j][l], d = last[j][l];
        if (b != c)
          m.indices.insert(m.indices.end(), {a, b, c});
        if (a != d)
          m.indices.insert(m.indices.end(), {a, c, d});
      }
    last.swap(next);
  }
  return m;
}
} // namespace omg::city::metro
