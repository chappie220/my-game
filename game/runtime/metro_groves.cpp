#include "game/runtime/metro_groves.hpp"
#include <algorithm>
#include <cmath>

namespace omg::city::metro {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
float random01(Id id, Id tag) {
  return float(derive(id, 983, tag) >> 40) * 0x1p-24f;
}
Point uv(const Quad &q, double u, double v) {
  return glm::mix(glm::mix(q[0], q[1], u), glm::mix(q[3], q[2], u), v);
}

struct Plane {
  std::array<Point, 3> triangle;
  Point boundsMin, boundsMax;
  glm::dmat2 inverse;
  D heights, water;
  V normal;

  Plane(const Vertex &a, const Vertex &b, const Vertex &c)
      : triangle{Point(a.position), Point(b.position), Point(c.position)},
        boundsMin(glm::min(triangle[0], glm::min(triangle[1], triangle[2]))),
        boundsMax(glm::max(triangle[0], glm::max(triangle[1], triangle[2]))),
        inverse(glm::inverse(
            glm::dmat2(triangle[1] - triangle[0], triangle[2] - triangle[0]))),
        heights(a.position.z, b.position.z, c.position.z),
        water(a.metalRough.x, b.metalRough.x, c.metalRough.x),
        normal(glm::normalize(
            glm::cross(b.position - a.position, c.position - a.position))) {}
  D weights(Point q) const {
    auto t = inverse * (q - triangle[0]);
    return {1. - t.x - t.y, t};
  }
  // Intersect one convex crop strip with this ground triangle. The result
  // has at most seven vertices. Interpolate the actual dry surface, including
  // seam vertices, rather than stretching a flat rectangle across the slope.
  void plant(Mesh &m, const Quad &q, V tint, double lift) const {
    std::array<Point, 8> poly, out;
    std::ranges::copy(q, poly.begin());
    unsigned n = 4;
    for (unsigned i = 0; i < 3; ++i) {
      auto a = triangle[i], delta = triangle[(i + 1) % 3] - a;
      auto inward = Point(-delta.y, delta.x);
      unsigned k = 0;
      auto prev = poly[n - 1];
      double last = glm::dot(prev - a, inward);
      for (unsigned j = 0; j < n; ++j) {
        auto point = poly[j];
        double side = glm::dot(point - a, inward);
        if ((last < 0.) != (side < 0.))
          out[k++] = glm::mix(prev, point, last / (last - side));
        if (side >= 0.)
          out[k++] = point;
        prev = point;
        last = side;
      }
      if (k < 3)
        return;
      std::copy_n(out.begin(), k, poly.begin());
      n = k;
    }
    unsigned first = unsigned(m.vertices.size());
    auto tangent = glm::normalize(V(normal.z, 0.f, -normal.x));
    for (unsigned i = 0; i < n; ++i) {
      auto z = glm::dot(heights, weights(poly[i])) + lift;
      m.vertices.push_back(
          {V(poly[i], z), normal, tint, {0, .87f}, {}, {tangent, 1}});
    }
    for (unsigned i = 2; i < n; ++i)
      m.indices.insert(m.indices.end(), {first, first + i - 1, first + i});
  }
};

struct Road {
  Point a, axis;
  double meters, half;
  bool clear(Point q, double r) const {
    auto delta = q - a;
    auto nearest = axis * std::clamp(glm::dot(axis, delta), 0., meters);
    return glm::length(delta - nearest) > half + r + 1.;
  }
};

struct Site {
  std::vector<Plane> planes;
  std::vector<Road> roads;
  const Selection &view;

  Site(const CityModel &city, const Selection &s) : view(s) {
    const auto &p = city.plan;
    Mesh surface;
    city.surface.append(surface, p, s.cell);
    planes.reserve(surface.indices.size() / 3);
    auto at = [&](unsigned i) -> const Vertex & {
      return surface.vertices[surface.indices[i]];
    };
    for (unsigned i = 0; i < surface.indices.size(); i += 3)
      planes.emplace_back(at(i), at(i + 1), at(i + 2));
    const auto &c = p.cells[s.cell];
    auto traffic = [&](std::span<const unsigned> indices, bool bridges) {
      for (auto index : indices) {
        auto &road = p.streets[index];
        if (road.crossing == Crossing::Tunnel ||
            (road.crossing == Crossing::RiverBridge) != bridges)
          continue;
        auto a = p.nodes[road.a].point, b = p.nodes[road.b].point;
        auto length = glm::distance(a, b);
        if (length <= 0. || glm::distance(a, c.center) > length + 1.1 * p.pitch)
          continue;
        roads.push_back({a, (b - a) / length, length, .5 * road.width});
      }
    };
    traffic(city.index.streets[s.cell], false);
    for (unsigned side = 0; side < 4; ++side) {
      auto j = p.neighbor(s.cell, side);
      if (j == none)
        continue;
      traffic(city.index.streets[j], false);
      auto diagonal = p.neighbor(j, (side + 1) % 4);
      if (diagonal != none)
        traffic(city.index.streets[diagonal], false);
    }
    traffic(city.index.bridges, true);
  }
  void patch(Mesh &m, const Quad &q, V tint, double lift) const {
    Point lo = q.front(), hi = lo;
    for (auto v : q) {
      lo = glm::min(lo, v);
      hi = glm::max(hi, v);
    }
    for (const auto &plane : planes) {
      if (lo.x > plane.boundsMax.x || lo.y > plane.boundsMax.y ||
          hi.x < plane.boundsMin.x || hi.y < plane.boundsMin.y)
        continue;
      plane.plant(m, q, tint, lift);
    }
  }
  struct Ground {
    double z, water, up;
  };
  std::optional<Ground> groundAt(Point q) const {
    for (const auto &plane : planes) {
      if (glm::clamp(q, plane.boundsMin, plane.boundsMax) != q)
        continue;
      auto w = plane.weights(q);
      if (std::min({w.x, w.y, w.z}) < -1.e-8)
        continue;
      auto water = glm::dot(plane.water, w);
      if (water > .12 || plane.normal.z < .73f)
        return {};
      return Ground{glm::dot(plane.heights, w), water, plane.normal.z};
    }
    return {};
  }
  void grow(Canopy &canopy, Point q, Id id, double height, double radius,
            V color, double lift, std::optional<Ground> soil = {}) const {
    for (const auto &road : roads)
      if (!road.clear(q, radius))
        return;
    if (!soil)
      soil = groundAt(q);
    if (!soil)
      return;
    double d = glm::distance(view.focus, q);
    if (view.lod != Lod::Building || d > 192.)
      d = std::numeric_limits<double>::infinity();
    canopy.trees.push_back({{q, soil->z + lift}, id, height, radius, d, color});
  }
};

// Low, discontinuous riparian growth is not a forest allocation. The
// 48-hour planning climate is immutable while these pages stream.
void margin(const Site &site, Canopy &canopy, const Plan &p, unsigned i) {
  const auto &c = p.cells[i];
  // A street or cultivated frontage exposes the outer bank. Reduce both
  // recruitment and stature over the last few crown widths, while sharing
  // full shelter across neighboring natural cells.
  std::array<bool, 4> exposed;
  std::array<Point, 4> inward;
  for (unsigned k = 0; k < 4; ++k) {
    auto j = p.neighbor(i, k);
    exposed[k] = j != none && (p.cells[j].built() ||
                               p.cells[j].pattern == Pattern::Farmland);
    auto e = glm::normalize(c.corners[(k + 1) % 4] - c.corners[k]);
    inward[k] = {-e.y, e.x};
  }
  const auto &f = p.region.features;
  double kelvin = f.temperature - .0065 * (c.elevation - f.elevation);
  double warmth = glm::smoothstep(270., 286., kelvin) *
                  (1. - glm::smoothstep(306., 319., kelvin));
  double climate = warmth * (.24 + .76 * glm::smoothstep(.04, .65, f.moisture));
  unsigned rows = std::max(1u, unsigned(std::round(std::sqrt(c.area) / 13.)));
  for (unsigned y = 0; y < rows; ++y)
    for (unsigned x = 0; x < rows; ++x) {
      auto id = derive(c.id, 3142, y * rows + x);
      auto recruitment = random01(id, 0);
      if (recruitment >= climate)
        continue;
      double u = (x + .1 + .8 * random01(id, 1)) / rows;
      double v = (y + .1 + .8 * random01(id, 2)) / rows;
      auto q = uv(c.corners, u, v);
      auto root = site.groundAt(q);
      if (!root)
        continue;
      double shelter = glm::smoothstep(.92, .998, root->up) *
                       (1. - glm::smoothstep(0., .12, root->water));
      double setback = p.pitch, gap = p.pitch;
      for (unsigned k = 0; k < 4; ++k) {
        double distance = glm::dot(q - c.corners[k], inward[k]);
        gap = std::min(gap, distance);
        if (exposed[k])
          setback = std::min(setback, distance);
      }
      shelter *= .27 + .73 * glm::smoothstep(0., 72., setback);
      if (recruitment >= climate * shelter)
        continue;
      // Reject both real inundation and a wet interpolant. The latter
      // can differ from the analytic channel on a coarse triangle.
      auto s = planet::sample(p.world, p.up(q));
      if (s.height <= 0. || s.ice > .2f || s.incision >= .9625f)
        continue;
      double soil = glm::smoothstep(.04f, .58f, s.vegetation);
      double moisture = glm::smoothstep(.48f, .89f, s.incision);
      const auto &h = c.heights;
      double grade =
          std::lerp(std::lerp(h[0], h[1], u), std::lerp(h[3], h[2], u), v);
      double drainage = glm::smoothstep(-1., 1.5, s.height - grade);
      double vigor =
          climate * soil * moisture * shelter * (1. - .67 * drainage);
      if (recruitment >= vigor)
        continue;
      double height = (4.5 + 9. * vigor) * (.62 + .51 * random01(id, 3));
      double radius = height * (.31 + .12 * random01(id, 4));
      if (gap <= radius)
        continue;
      auto leaves = glm::mix(V(.044, .123, .048), V(.138, .264, .053),
                             .65f * random01(id, 5) + .35f * float(vigor));
      site.grow(canopy, q, id, height, radius, leaves, 0., root);
    }
}

void stand(const Site &site, Canopy &canopy, const Plan &p, unsigned i) {
  const auto &c = p.cells[i];
  // Interpolate a common closure at each shared edge. A stratum at the
  // forest margin has a lower recruitment rate than a sheltered interior.
  auto cover = [&](unsigned side) {
    auto j = p.neighbor(i, side);
    return j == none ? c.canopy : p.cells[j].canopy;
  };
  std::array line{cover(0), cover(1), cover(2), cover(3)};
  unsigned rows = std::max(1u, unsigned(std::round(std::sqrt(c.area) / 15.)));
  float warm =
      glm::smoothstep(270.f, 298.f, float(p.region.features.temperature));
  for (unsigned y = 0; y < rows; ++y)
    for (unsigned x = 0; x < rows; ++x) {
      auto id = derive(c.id, 3140, y * rows + x);
      double u = (x + .5 + .59 * (random01(id, 1) - .5)) / rows;
      double v = (y + .5 + .59 * (random01(id, 2) - .5)) / rows;
      double border = std::lerp(double(line[3]), double(line[1]), u) +
                      std::lerp(double(line[0]), double(line[2]), v);
      double density = .54 * c.canopy + .23 * border;
      if (random01(id, 0) >= density)
        continue;
      double height =
          (10. + 10. * density + 6. * warm) * (.61 + .54 * random01(id, 3));
      double radius = height * (.22 + .14 * random01(id, 4));
      if (std::min({u, v, 1. - u, 1. - v}) * p.pitch < radius + 1.)
        continue;
      V tone = glm::mix(V(.031, .105, .043), V(.081, .237, .047),
                        .16f * warm + .78f * random01(id, 5));
      site.grow(canopy, uv(c.corners, u, v), id, height, radius, tone, 0.);
    }
}
void orchard(const Site &site, Canopy &canopy, const Field &field,
             const Quad &q) {
  bool timber = field.practice == Practice::Forestry;
  double spacing = timber ? 14. : 10.5;
  auto rows = [&](Point a, Point b) {
    return std::max(1u, unsigned(std::floor(glm::distance(a, b) / spacing)));
  };
  unsigned width = rows(q[0], q[1]), depth = rows(q[0], q[3]);
  for (unsigned y = 0; y < depth; ++y)
    for (unsigned x = 0; x < width; ++x) {
      auto id = derive(field.id, 3141, y * width + x);
      auto tree = uv(q, (x + .46 + .08 * random01(id, 1)) / width,
                     (y + .46 + .08 * random01(id, 2)) / depth);
      double height = (timber ? 16. : 6.4) *
                      (.75 + .26 * field.suitability + .26 * random01(id, 3));
      double radius = (timber ? .25 : .52) * height;
      auto color =
          glm::mix(V(.042, .124, .028), V(.162, .287, .049), random01(id, 4));
      site.grow(canopy, tree, id, height, radius, color, .16);
    }
}
} // namespace

V cropTint(Crop crop, double quality, Id id) {
  constexpr std::array<V, unsigned(Crop::Count)> canopy{{{.41, .337, .104},
                                                         {.057, .213, .142},
                                                         {.196, .282, .055},
                                                         {.379, .305, .093},
                                                         {.094, .237, .068},
                                                         {.069, .182, .044},
                                                         {.154, .28, .073},
                                                         {.06, .204, .073},
                                                         {.172, .263, .084},
                                                         {.044, .146, .063}}};
  auto pigment = glm::mix(V{.293, .251, .111}, canopy.at(unsigned(crop)),
                          .76f + .24f * float(quality));
  return pigment * (.84f + .28f * random01(id, 7));
}

void groves(Mesh &m, Canopy &canopy, const CityModel &city, const Page &page,
            const Selection &selection) {
  const auto &p = city.plan;
  auto &c = p.cells[page.cell];
  bool detail = selection.lod >= Lod::Neighborhood;
  bool bank = city.index.banks[page.cell];
  if (page.fields.empty() && (!detail || (c.canopy < .04f && !bank)))
    return;
  Site site(city, selection);
  if (c.canopy >= .04f)
    stand(site, canopy, p, page.cell);
  else if (detail && bank)
    margin(site, canopy, p, page.cell);
  for (const auto &field : page.fields) {
    Quad q;
    std::ranges::copy(field.boundary, q.begin());
    auto color = cropTint(field.crop, field.suitability, field.id);
    site.patch(m, q, color, .16);
    if (!detail)
      continue;
    if (field.practice == Practice::Orchard ||
        field.practice == Practice::Forestry) {
      orchard(site, canopy, field, q);
      continue;
    }
    if (selection.lod != Lod::Building)
      continue;
    bool tea = field.practice == Practice::Tea;
    bool paddy = field.practice == Practice::Paddy;
    double span = glm::distance(q[0], q[1]);
    unsigned rows = std::max(1u, unsigned(std::round(span / (tea     ? 3.5
                                                             : paddy ? 14.
                                                                     : 4.4))));
    for (unsigned i = 0; i < rows; ++i) {
      double a = (i + .16) / rows;
      double b = a + (paddy ? .05 : tea ? .62 : .35) / rows;
      Quad band{uv(q, a, .015), uv(q, b, .015), uv(q, b, .985), uv(q, a, .985)};
      site.patch(m, band,
                 paddy ? V(.221, .197, .076) : color * (tea ? .52f : .72f),
                 tea     ? .78
                 : paddy ? .36
                         : .24);
    }
  }
}
} // namespace omg::city::metro
