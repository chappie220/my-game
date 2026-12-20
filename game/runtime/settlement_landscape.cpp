#include "game/runtime/foliage.hpp"
#include "game/runtime/nature_assets.hpp"
#include "game/runtime/settlement_landscape.hpp"
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <numeric>

namespace omg::city {
namespace {
using V = glm::vec3;
bool contains(const Polygon &outline, Point p, double pad = 0.) {
  if (outline.size() < 3)
    return false;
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

// Retain the warm-climate palm silhouette, with a ringed shaft and hanging leaflets.
std::shared_ptr<const Mesh> palm(bool near) {
  auto m = std::make_shared<Mesh>();
  constexpr V up{0, 0, 1};
  auto radial = [](float a) { return V{std::cos(a), std::sin(a), 0}; };
  auto quad = [&](unsigned i, unsigned step) {
    m->indices.insert(m->indices.end(), {i, i+1, i+step, i+1, i+step+1, i+step});
  };
  const unsigned sides = near ? 14 : 7;
  for (unsigned j = 0; j <= 5; ++j) {
    const float v = j / 5.f;
    for (unsigned i = 0; i <= sides; ++i) {
      const float u = float(i) / sides;
      const V n = radial(6.2831853f * u);
      const V p = (6.44f*v-.28f)*up + (.2f-.08f*v)*n + V(.32f*v*v,0,0);
      if (i && j)
        quad(unsigned(m->vertices.size())-sides-2, sides+1);
      m->vertices.push_back({p,n,V(.92f),{0,.8125f},{u,5*v},{glm::cross(up,n),1}});
    }
  }
  const auto shaft = unsigned(m->indices.size());
  m->subsets.push_back({0,shaft,unsigned(env::Surface::deciduousBark)});
  const unsigned steps = near ? 7 : 3;
  for (unsigned i = 0; i < (near ? 19u : 13u); ++i) {
    const V r = radial(i*2.4f), across = glm::cross(r,up);
    const float tier = (i%4)*.333333f, reach = 3.05f-1.45f*tier;
    for (unsigned j = 0; j <= steps; ++j) {
      const float v = float(j)/steps;
      const float slope = 2.2f+1.5f*tier - (6.5f-2.9f*tier)*v;
      const V mid = V(.32f,0,6.1f) + reach*v*r +
                    up*v*(2.2f+1.5f*tier-(3.25f-1.45f*tier)*v);
      const V n = glm::normalize(reach*up-slope*r);
      for (int k = -1; k <= 1; ++k) {
        const auto tangent = glm::normalize(across - .38f*k*n);
        const auto normal = glm::normalize(n + .38f*k*across);
        if (j && k > -1)
          quad(unsigned(m->vertices.size())-4,3);
        m->vertices.push_back({mid + .55f*k*tangent, normal, V(.58f+.41f*v),
                              {0,.875f},{.5f+.5f*k,v},{tangent,1}});
      }
    }
  }
  m->subsets.push_back({shaft,unsigned(m->indices.size())-shaft,unsigned(env::Surface::frond)});
  m->finalize();
  return m;
}
} // namespace

void Planting::draw(Frame &frame) const {
  std::vector<glm::mat4> palms;
  std::array<std::vector<glm::mat4>,5> broadleaf;
  for (const auto &tree : trees)
    (tree.palm ? palms : broadleaf[tree.variant]).push_back(tree.transform);
  for (unsigned i=0; i<broadleaf.size(); ++i)
    if (!broadleaf[i].empty())
      env::Foliage::grove(frame, env::Foliage::geometry(env::Element::secondary,i), broadleaf[i]);
  if (!palms.empty()) {
    static const Geometry fan{palm(true), palm(false), 40};
    env::Foliage::grove(frame, fan, palms);
  }
}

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
  for (auto &field : s.fields) {
    if (field.boundary.size() < 3)
      continue;
    auto rows = cropRows(*s.grid, field);
    shade(m, *s.grid, field.boundary, [&](Point q, V base) {
      if (parcels)
        return rows.tint;
      double offset = glm::dot(q, Point{-rows.axis.y, rows.axis.x});
      float stripe = std::cos(offset * 6.2831853 / rows.pitch) > 0 ? 1.f : .84f;
      return glm::mix(base, rows.tint * stripe, .78f);
    });
  }
  for (auto &p : s.parcels) {
    if (p.form == Form::Standard && !parcels && !footprints)
      continue;
    shade(m, *s.grid, p.boundary, [&](Point q, V base) {
      if (parcels)
        return districtTint(p.form);
      if (p.form == Form::Park)
        return glm::mix(base, V{.087, .147, .043}, .84f);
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
Planting plantStreets(const Snapshot &s, std::optional<Id> place) {
  Planting result;
  if (s.site.layout.rings == 1)
    return result;
  bool warm = s.site.candidates.at(s.site.chosen.value()).temperature > 289.;
  auto &grid = *s.grid;
  std::vector<std::pair<Point, Point>> walks;
  for (auto &b : s.buildings) {
    auto lot = std::ranges::find(s.parcels, b.parcel, &Parcel::id);
    if (lot != s.parcels.end())
      walks.emplace_back(lot->access, b.entrance);
  }
  struct Candidate { Point q; Id key; bool park, boulevard; };
  std::vector<Candidate> candidates;
  auto plant = [&](Point q, Id key, bool park, bool boulevard) {
    candidates.push_back({q,key,park,boulevard});
  };
  auto placeTree = [&](Candidate c) {
    auto [q,key,park,boulevard]=c;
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
          contains(b.footprint, q, place ? -3.25 : -2.25) || glm::distance(b.entrance, q) < 3.1)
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
    if (!palm)
      transform = glm::scale(glm::rotate(transform, 1.5707963f, V{1, 0, 0}), V(1.24f));
    result.trees.push_back({transform, palm, place ? unsigned((key>>21)%5) : 0u});
  };
  for (auto &e : s.graph.edges) {
    if (e.road == Road::Highway || e.road == Road::Service)
      continue;
    for (size_t i = 1; i < e.line.size(); ++i) {
      auto a = e.line[i - 1], d = e.line[i] - a;
      double len = glm::length(d), step = e.road <= Road::Collector ? 9. : 14.;
      auto n = Point(-d.y, d.x) / len;
      for (int side : {-1, 1})
        for (double t = step * .5; t < len; t += step) {
          Id key=derive(e.id,410,unsigned(t*2)+(side==1));
          double station=t;
          if (place) {
            key=derive(*place,key,i);
            station+=step*.58*(double(key>>11)*0x1p-53-.5);
            if(station>=len) continue;
          }
          plant(a + d * (station / len) + n * (side * (e.width * .5 + 1.35)),
                key, false, e.road == Road::Arterial);
        }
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
  // Resolve overlapping crowns in address order, independent of survey pages.
  if(place) std::ranges::sort(candidates,{},&Candidate::key);
  for(auto c:candidates) placeTree(c);
  return result;
}
} // namespace omg::city
