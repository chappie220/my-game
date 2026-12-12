#include "game/runtime/metro_surface.hpp"
#include <algorithm>
#include <cmath>
#include <tuple>
#include <unordered_map>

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
    float paved = .12f + .8f * glm::smoothstep(.05f, .85f, density);
    auto grass = glm::mix(natural, V(.098, .178, .069), .61f);
    return glm::mix(grass, V(.43, .40, .35), paved);
  }
  if (c.pattern == Pattern::Farmland)
    return c.rural == RuralUse::Garden ? V(.063, .141, .038)
                                       : V(.104, .166, .057);
  auto forest = glm::mix(V(.021, .077, .036), V(.067, .126, .039),
                         glm::smoothstep(-.8f, .86f, c.position));
  return glm::mix(natural, forest, c.canopy);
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
    // Outside the jurisdiction the survey stores only the centre incision.
    // Probe the broader valley as a narrow bed can cross a corner while
    // missing the centre. Preserve the detail required by roads.
    if (!patch.watercourse && c.pattern == Pattern::Outside &&
        c.terrain != GroundType::Ocean && c.incision > .62) {
      patch.watercourse = true;
      patch.cuts = std::max(patch.cuts, c.incision > .72 ? 4u : 2u);
    }
    if (c.terrain == GroundType::River)
      for (unsigned j = 0; j < 4; ++j) {
        auto neighbor = p.neighbor(i, j);
        if (neighbor != none && p.cells[neighbor].built())
          patch.cuts = 8;
      }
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
      // On a narrow course the diagonal can connect opposite dry corners
      // across the channel. Resolve mixed quads with a measured midpoint.
      std::array perimeter{a, a + 1, b + 1, b};
      auto wet = [&](unsigned j) { return m.vertices[j].metalRough.x >= .5f; };
      bool bank =
          patches_[i].watercourse && p.cells[i].pattern == Pattern::Outside &&
          std::ranges::any_of(perimeter,
                              [&](unsigned j) { return wet(a) != wet(j); });
      if (std::ranges::max(counts) == 1 && !bank) {
        m.indices.insert(m.indices.end(), {a, a + 1, b + 1, a, b + 1, b});
        continue;
      }
      auto mid = add(x + .5, y + .5);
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

namespace {
// The horizon is a set of closed strips. Refine the longest side of a
// triangle near a channel, regardless of how the channel crosses the strip.
// Cache split edges so both incident triangles use the same measurement.
class Horizon {
  struct Station {
    V tint;
    double distance;
    float incision;
  };
  const Plan &p;
  const double detailed;
  Mesh mesh;
  std::vector<Station> stations;
  std::unordered_map<std::uint64_t, unsigned> splits;
  std::vector<std::array<unsigned, 3>> leaves;

  static std::uint64_t edge(unsigned a, unsigned b) {
    return (std::uint64_t(std::min(a, b)) << 32) | std::max(a, b);
  }

  Point point(unsigned i) const { return Point(mesh.vertices[i].position); }

  unsigned sample(Point q, V tint, double distance) {
    auto site = planet::sample(p.world, p.up(q));
    // finish() rotates the local up to the radial once for the whole chart.
    auto tilt = q / p.world.radius;
    auto norm = glm::transpose(p.frame.axes) * site.normal;
    norm -= D(tilt * norm.z, -glm::dot(tilt, Point(norm)));
    auto mix = float(glm::smoothstep(0., 3200., distance));
    auto color = glm::mix(tint, landCover(site), mix);
    auto i = unsigned(mesh.vertices.size());
    mesh.vertices.push_back(terrainVertex(
        q, site.height, V(glm::normalize(norm)), color, waterWeight(site)));
    stations.push_back(
        {tint, distance, site.height > 0. ? site.incision : 0.f});
    return i;
  }

  // An adjacent triangle can have requested a finer edge after this leaf
  // stopped refining. Follow its midpoint chain without resampling the field.
  void emit(unsigned a, unsigned b, unsigned c) {
    for (int k = 0; k < 3; ++k) {
      if (auto it = splits.find(edge(a, b)); it != splits.end()) {
        emit(a, it->second, c);
        emit(it->second, b, c);
        return;
      }
      std::tie(a, b, c) = std::tuple{b, c, a};
    }
    mesh.indices.insert(mesh.indices.end(), {a, b, c});
  }

public:
  Horizon(const Plan &plan, double extent) : p(plan), detailed(extent) {}

  unsigned size() const { return unsigned(mesh.vertices.size()); }

  unsigned rim(const Vertex &v, float incision) {
    auto i = unsigned(mesh.vertices.size());
    mesh.vertices.push_back(v);
    stations.push_back({v.albedo, 0., incision});
    return i;
  }

  unsigned outer(unsigned i, double scale, double distance) {
    return sample(point(i) * scale, stations[i].tint, distance);
  }

  void refine(unsigned a, unsigned b, unsigned c) {
    float valley = 0.f;
    double distance = 0.;
    bool wet = false, dry = false;
    for (auto i : {a, b, c}) {
      valley = std::max(valley, stations[i].incision);
      distance += stations[i].distance / 3.;
      wet |= mesh.vertices[i].metalRough.x >= .5f;
      dry |= mesh.vertices[i].metalRough.x < .5f;
    }
    // Probe the broad valley first. Limit edges near a bank to 145 m
    // (less than a third of a city cell). Coarsen beyond the detailed apron.
    if (valley > .28f || (wet && dry)) {
      double spacing = (wet && dry) || valley > .90f ? 145.
                       : valley > .5f                ? 350.
                                                     : 710.;
      spacing *= 1. + std::max(0., distance - detailed) / 1250.;
      auto length = [&](unsigned i, unsigned j) {
        auto d = point(i) - point(j);
        return glm::dot(d, d);
      };
      double ab = length(a, b), bc = length(b, c), ca = length(c, a);
      if (bc > ab && bc >= ca)
        std::tie(a, b, c) = std::tuple{b, c, a};
      else if (ca > ab && ca > bc)
        std::tie(a, b, c) = std::tuple{c, a, b};
      auto &x = stations[a], &y = stations[b];
      // SurveySurface::append owns every subdivision of the inner rim.
      if (std::max({ab, bc, ca}) > spacing * spacing &&
          (x.distance > 0. || y.distance > 0.)) {
        auto [it, fresh] = splits.try_emplace(edge(a, b));
        if (fresh)
          it->second =
              sample(.5 * (point(a) + point(b)), .5f * (x.tint + y.tint),
                     .5 * (x.distance + y.distance));
        auto mid = it->second;
        refine(a, mid, c);
        refine(mid, b, c);
        return;
      }
    }
    leaves.push_back({a, b, c});
  }

  Mesh finish() {
    mesh.indices.reserve(leaves.size() * 3);
    for (auto [a, b, c] : leaves)
      emit(a, b, c);
    return std::move(mesh);
  }
};
} // namespace

Mesh SurveySurface::surroundings(const Plan &p) const {
  // Only the free-standing survey camera needs this apron. Planet mode has
  // its own streamed terrain. Reuse the exact rim stations of every patch.
  auto n = p.side;
  if (!n)
    return {};
  const double radius = .5 * p.pitch * n;
  // Keep full shoreline detail for the visible apron around an overview.
  // Beyond it, widen the strips and relax the split criterion together.
  const double detailed = .22 * radius + 1800.;
  Horizon horizon(p, detailed);
  std::vector<unsigned> rim;
  auto appendEdge = [&](unsigned i, unsigned offset, Point start, Point end) {
    unsigned cuts = patches_[i].cuts;
    for (unsigned k = 0; k < cuts; ++k) {
      auto q = glm::mix(start, end, double(k) / cuts);
      auto idx =
          horizon.rim(vertex(p, i, q.x, q.y), float(p.cells[i].incision));
      // Keep every inner segment. The base rings need only alternating
      // stations and all four corners before the water-driven refinement.
      if (!k && offset % 2 == 0)
        rim.push_back(idx);
    }
  };
  for (unsigned i = 0; i < n; ++i)
    appendEdge(i, i, {0., 0.}, {1., 0.});
  for (unsigned i = 0; i < n; ++i)
    appendEdge((i + 1) * n - 1, i, {1., 0.}, {1., 1.});
  for (unsigned i = 0; i < n; ++i)
    appendEdge(n * n - 1 - i, i, {1., 1.}, {0., 1.});
  for (unsigned i = 0; i < n; ++i)
    appendEdge((n - 1 - i) * n, i, {0., 1.}, {0., 0.});

  unsigned ringEnd = horizon.size();
  auto last = rim;
  std::vector<unsigned> next(rim.size());
  double distance = 0.;
  for (double step = std::max(1.5 * p.pitch, .021 * radius);
       distance < 190000.;) {
    distance += step;
    if (distance > detailed)
      step *= 1.5;
    double scale = 1. + distance / radius;
    for (unsigned i = 0; i < rim.size(); ++i)
      next[i] = horizon.outer(rim[i], scale, distance);
    for (unsigned i = 0; i < rim.size(); ++i) {
      unsigned j = (i + 1) % rim.size();
      horizon.refine(last[i], next[i], next[j]);
      // A survey edge may have several segments. Subsequent rings have
      // one initial segment each, then share any adaptive edge splits.
      auto end = j ? last[j] : ringEnd;
      for (unsigned k = last[i]; k < end; ++k)
        horizon.refine(k, next[j], k + 1 == end ? last[j] : k + 1);
    }
    ringEnd = next.back() + 1;
    last.swap(next);
  }
  return horizon.finish();
}
} // namespace omg::city::metro
