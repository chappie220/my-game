#include "game/runtime/settlement_landscape.hpp"
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <numeric>

namespace omg::city {
namespace {
using V = glm::vec3;
bool contains(const Polygon &outline, Point p, double pad = 0.) {
  for (size_t i = 0; i < outline.size(); ++i) {
    auto d = outline[(i + 1) % outline.size()] - outline[i];
    if (glm::dot(Point(-d.y, d.x), p - outline[i]) < pad * glm::length(d))
      return false;
  }
  return true;
}
double distanceTo(Point p, Point a, Point b) {
  auto d = b - a;
  return glm::distance(
      p, a + std::clamp(glm::dot(p - a, d) / glm::dot(d, d), 0., 1.) * d);
}
// Shade the same terrain vertices used by the survey. No horizontal slabs
// spanning hills and no change to the collision surface.
template <class F>
void shade(Mesh &m, const Grid &g, const Polygon &outline, F color) {
  auto lo = outline.front(), hi = lo;
  for (auto p : outline) {
    lo = glm::min(lo, p);
    hi = glm::max(hi, p);
  }
  auto cell = [&](Point p) {
    return glm::ivec2(glm::clamp((p + g.extent()) / Grid::pitch, Point(0),
                                 Point(g.side() - 1)));
  };
  auto a = cell(lo), b = cell(hi);
  for (int y = a.y; y <= b.y; ++y)
    for (int x = a.x; x <= b.x; ++x) {
      unsigned i = y * g.side() + x;
      auto p = g.point(i);
      auto &v = m.vertices.at(i);
      if (contains(outline, p) && g.at(i).height > 0 && g.at(i).river < .5)
        v.albedo = color(p, v.albedo);
    }
}

std::shared_ptr<Mesh> tree(bool near, bool palm = false) {
  auto m = std::make_shared<Mesh>();
  auto face = [&](V a, V b, V c, V tint) {
    auto t = glm::normalize(b - a);
    auto n = glm::normalize(glm::cross(t, c - a));
    for (auto q : {a, b, c}) {
      m->indices.push_back(m->vertices.size());
      m->vertices.push_back({q, n, tint, {0, .89f}, {}, {t, 1}});
    }
  };
  auto ring = [](float t) { return V{std::cos(t), std::sin(t), 0}; };
  constexpr V up{0, 0, 1}, bark{.17, .106, .055};
  unsigned sides = near ? 10 : 6;
  for (unsigned i = 0; i < sides; i++) {
    float a = 6.2831853f * i / sides, b = 6.2831853f * (i + 1) / sides;
    auto u = ring(a) * .19f, v = ring(b) * .19f;
    auto tip = up * (palm ? 6.1f : 4.65f);
    face(u - .28f * up, v - .28f * up, tip + .61f * v, bark);
    face(u - .28f * up, tip + .61f * v, tip + .61f * u, bark);
  }
  if (palm) {
    // Feathered fronds fan out from a raised crown. Use two-sided
    // geometry so their silhouettes also read from the pavement.
    unsigned leaves = near ? 17 : 11;
    int divisions = near ? 6 : 3;
    for (unsigned i = 0; i < leaves; ++i) {
      float angle = i * 2.4f;
      V radial = ring(angle), across = glm::cross(up, radial);
      float tier = float(i % 4) / 3.f;
      V tint = glm::mix(V{.038, .17, .048}, V{.27, .48, .073}, tier);
      auto point = [&](float t, float side) {
        float width = (.065f + .36f * std::sin(3.1415926f * t));
        return 6.06f * up + radial * ((2.82f - 1.32f * tier) * t) +
               up * ((2.f + 1.5f * tier) * t - (3.2f - 1.5f * tier) * t * t) +
               width * (side * across - .58f * std::abs(side) * up);
      };
      for (int k = 0; k < divisions; ++k)
        for (float side : {-1.f, 1.f}) {
          float t = float(k) / divisions, next = float(k + 1) / divisions;
          V a = point(t, 0), b = point(next, 0), c = point(next, side),
            d = point(t, side);
          V color = side > 0 ? tint : tint * .76f;
          face(a, b, c, color);
          face(a, c, d, color);
          face(c, b, a, color);
          face(d, c, a, color);
        }
    }
    m->finalize();
    return m;
  }
  // Offset overlapping leaf clusters, tapered under the canopy.
  for (unsigned j = 0; j < (near ? 6u : 2u); ++j) {
    auto center = (j ? 1.12f : 0.f) * ring(j * 2.4f) +
                  up * (j ? 4.35f + .44f * std::sin(float(j)) : 5.46f);
    float radius = near ? (j ? 1.54f : 1.82f) : 2.16f;
    for (unsigned i = 0; i < sides; i++) {
      auto vertex = [&](float k, float h) {
        auto t = 6.2831853f * k / sides + 1.4f * j + .19f * h;
        return center + radius * (ring(t) * (.91f + .09f * std::cos(3 * t)) +
                                  (.44f * h + .1f * std::sin(5 * t)) * up);
      };
      auto a = vertex(i, -1), b = vertex(i + 1, -1), c = vertex(i + 1, 1),
           d = vertex(i, 1);
      auto color = glm::mix(V{.028, .125, .049}, V{.152, .334, .059},
                            .45f + .42f * std::sin(3.f * j + 1.4f * i));
      face(a, b, d, color * .78f);
      face(b, c, d, color);
      face(d, c, center + 1.1f * radius * up, color * 1.32f);
      face(b, a, center - radius * up, color * .54f);
    }
  }
  m->finalize();
  return m;
}
} // namespace
V districtTint(Form f) {
  constexpr V palette[] = {{.73, .58, .36}, {.91, .39, .20},  {.13, .48, .76},
                           {.99, .68, .13}, {.54, .28, .82},  {.045, .57, .63},
                           {.44, .56, .19}, {.045, .48, .12}, {.96, .42, .63}};
  return palette[unsigned(f)];
}
V landColor(const Ground &g) {
  if (g.height <= 0 && g.water > 0)
    return glm::mix(V{.032, .36, .39}, V{.011, .13, .275}, float(g.water));
  if (g.river > .1)
    return glm::mix(g.color, V{.038, .21, .23}, float(g.river));
  return g.color;
}
bool onField(const Snapshot &s, Point p) {
  return std::ranges::any_of(
      s.fields, [&](const Field &f) { return contains(f.boundary, p, -1.); });
}
void surfaceLots(Mesh &m, const Snapshot &s, bool parcels, bool footprints) {
  constexpr V crops[] = {
      {.64, .45, .12}, {.16, .37, .20}, {.28, .43, .06}, {.55, .52, .17}};
  for (auto &field : s.fields)
    shade(m, *s.grid, field.boundary, [&](Point q, V base) {
      V crop = crops[unsigned(field.crop)];
      if (parcels)
        return crop;
      bool east = glm::length(field.boundary[1] - field.boundary[0]) >
                  glm::length(field.boundary[3] - field.boundary[0]);
      double row = east ? q.y : q.x;
      float stripe = std::cos(row * 1.2) > 0 ? 1.f : .84f;
      return glm::mix(base, crop * stripe, .78f);
    });
  for (auto &p : s.parcels) {
    if (p.form == Form::Standard && !parcels && !footprints)
      continue;
    shade(m, *s.grid, p.boundary, [&](Point q, V base) {
      if (parcels)
        return districtTint(p.form);
      if (p.form == Form::Park)
        return glm::mix(base, V{.048, .292, .102}, .84f);
      if (footprints)
        return V{.135, .177, .19};
      auto depth = distanceTo(q, p.boundary[0], p.boundary[1]);
      bool shop = p.form == Form::OldTown || p.form == Form::Boulevard;
      bool court = shop || depth < 4.8 || p.form == Form::Civic;
      V material = court ? V{.45, .397, .324} : V{.12, .279, .079};
      return glm::mix(base, material, court ? .86f : .65f);
    });
  }
  if (footprints)
    for (auto &b : s.buildings)
      shade(m, *s.grid, b.footprint, [&](Point, V) {
        if (b.use == Use::Civic)
          return V{.98, .37, .62};
        if (b.use == Use::Shop || b.use == Use::Office)
          return V{1, .48, .045};
        if (b.floors >= 12)
          return V{.62, .22, 1};
        return b.floors > 4 ? V{.08, .54, 1} : V{.29, .85, .81};
      });
}
Planting plantStreets(const Snapshot &s) {
  Planting result;
  if (s.site.layout.rings == 1)
    return result;
  result.crown = {tree(true), tree(false), 95};
  bool warm = s.site.candidates.at(s.site.chosen.value()).temperature > 289.;
  if (warm)
    result.palm = {tree(true, true), tree(false, true), 86};
  auto &grid = *s.grid;
  std::vector<std::pair<Point, Point>> walks;
  for (auto &b : s.buildings) {
    auto lot = std::ranges::find(s.parcels, b.parcel, &Parcel::id);
    if (lot != s.parcels.end())
      walks.emplace_back(lot->access, b.entrance);
  }
  auto plant = [&](Point q, Id key, bool park, bool boulevard) {
    if (std::max(std::abs(q.x), std::abs(q.y)) > grid.extent())
      return;
    if (onField(s, q))
      return;
    auto g = grid(q);
    if (g.flood > .64 || g.water > .12 || g.river >= .5 || g.slope > .17)
      return;
    for (auto &j : s.graph.intersections)
      if (glm::distance(q, s.graph.nodes[j.node].p) < j.radius + 18. &&
          contains(j.exclusion, q, -1.2))
        return;
    for (auto &e : s.graph.edges)
      for (size_t k = 1; k < e.line.size(); ++k)
        if (distanceTo(q, e.line[k - 1], e.line[k]) < e.width * .5 + .52)
          return;
    for (auto &p : s.parcels) {
      if (glm::distance(q, p.access) < 2.)
        return;
      if (p.form == Form::Park &&
          distanceTo(
              q, p.access,
              std::accumulate(p.boundary.begin(), p.boundary.end(), Point{}) /
                  double(p.boundary.size())) < 1.7)
        return;
    }
    for (auto [access, door] : walks)
      if (distanceTo(q, access, door) < 1.65)
        return;
    for (auto &b : s.buildings)
      if ((!b.serviceBay.empty() && contains(b.serviceBay, q, -1.)) ||
          contains(b.footprint, q, -2.25) || glm::distance(b.entrance, q) < 3.1)
        return;
    for (auto &m : result.trees)
      if (glm::length(Point(m.transform[3]) - q) < 3.9)
        return;
    float scale = (park ? .92f : .65f) + float((key >> 7) % 100) * .005f;
    auto m = glm::translate(glm::mat4(1), V(q, g.height));
    bool palm = warm && (boulevard ? key % 3 != 0 : park && key % 7 == 0);
    auto transform =
        glm::scale(glm::rotate(m, float(key % 628) * .01f, V{0, 0, 1}),
                   V(scale, scale, scale * (.89f + .0035f * (key % 100))));
    result.trees.push_back({transform, palm});
  };
  for (auto &e : s.graph.edges) {
    if (e.road == Road::Highway || e.road == Road::Service)
      continue;
    for (size_t i = 1; i < e.line.size(); ++i) {
      auto a = e.line[i - 1], d = e.line[i] - a;
      double len = glm::length(d), step = e.road <= Road::Collector ? 9. : 14.;
      auto n = Point(-d.y, d.x) / len;
      for (int side : {-1, 1})
        for (double t = step * .5; t < len; t += step)
          plant(a + d * (t / len) + n * (side * (e.width * .5 + 1.35)),
                derive(e.id, 410, unsigned(t * 2) + (side == 1)), false,
                e.road == Road::Arterial);
    }
  }
  for (auto &p : s.parcels) {
    if (p.form != Form::Park && p.form != Form::Tower &&
        p.form != Form::Housing)
      continue;
    auto lo = p.boundary.front(), hi = lo;
    for (auto q : p.boundary) {
      lo = glm::min(lo, q);
      hi = glm::max(hi, q);
    }
    double spacing = p.form == Form::Park ? 5.4 : 9.;
    Id j = 0;
    for (double x = lo.x; x < hi.x; x += spacing)
      for (double y = lo.y; y < hi.y; y += spacing) {
        auto id = derive(p.id, 411, j++);
        Point q =
            Point(x, y) +
            spacing * Point(double(id % 100), double((id >> 32) % 100)) * .01;
        if (contains(p.boundary, q, 1.8))
          plant(q, id, true, false);
      }
  }
  return result;
}
} // namespace omg::city
