#include "game/runtime/metro_geometry.hpp"
#include "engine/settlement/metro/farming.hpp"
#include "game/runtime/metro_groves.hpp"
#include "game/runtime/metro_streetscape.hpp"
#include "game/runtime/metro_yards.hpp"
#include <algorithm>
#include <chrono>
#include <numeric>
#include <optional>

namespace omg::city::metro {
using D = glm::dvec3;
using V = glm::vec3;
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<double, std::milli>;

D project(const Plan &p, Point point, double height) {
  double r = p.world.radius;
  double scale = (r + height) / std::sqrt(r * r + glm::dot(point, point));
  return {point * scale, r * (scale - 1.)};
}
Point chart(const Plan &p, D up) {
  auto local = glm::transpose(p.frame.axes) * up;
  if (!(local.z > 0.))
    throw std::invalid_argument("position beyond metropolitan chart");
  return Point(local) * (p.world.radius / local.z);
}
size_t meshBytes(const Mesh &m) {
  return m.vertices.size() * sizeof(Vertex) +
         m.indices.size() * sizeof(uint32_t);
}

namespace {
Point left(Point axis) { return {-axis.y, axis.x}; }
float random01(Id id, Id tag) {
  return float(derive(id, 983, tag) >> 40) * 0x1p-24f;
}
Point uv(const Quad &q, double u, double v) {
  return glm::mix(glm::mix(q[0], q[1], u), glm::mix(q[3], q[2], u), v);
}
Quad patch(const Quad &q, double x, double y, double w, double h) {
  return {uv(q, x, y), uv(q, x + w, y), uv(q, x + w, y + h), uv(q, x, y + h)};
}
void finish(Mesh &m, const Plan &p) {
  if (m.indices.empty())
    return;
  for (auto &v : m.vertices) {
    auto point = Point(v.position);
    v.position = V(project(p, point, v.position.z));
    // Rotate the local vertical to the radial at the sample.
    glm::vec2 tilt = glm::vec2(point / p.world.radius);
    auto rotate = [&](V v0) {
      return glm::normalize(v0 +
                            V(tilt * v0.z, -glm::dot(tilt, glm::vec2(v0))));
    };
    v.normal = rotate(v.normal);
    v.tangent = glm::vec4(rotate(V(v.tangent)), v.tangent.w);
  }
  m.finalize();
}
void quad(Mesh &m, D a, D b, D c, D d, V color) {
  auto axis = b - a;
  auto normal = glm::cross(axis, c - a);
  if (glm::dot(normal, normal) < 1.e-14)
    return;
  V n = V(glm::normalize(normal)), t = V(glm::normalize(axis));
  unsigned i = m.vertices.size();
  for (auto q : {a, b, c, d})
    m.vertices.push_back({V(q), n, color, {0, .76f}, {}, {t, 1}});
  m.indices.insert(m.indices.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
}
void pavedQuad(Mesh &m, const Neighborhood &c, const Quad &q, V color,
               double offset = .12) {
  auto at = [&](Point a) { return D(a, ground(c, a) + offset); };
  quad(m, at(q[0]), at(q[1]), at(q[2]), at(q[3]), color);
}
void volume(Mesh &m, const Quad &q, double base, double top, V facade, V roof) {
  for (unsigned j = 0; j < 4; ++j) {
    auto a = q[j], b = q[(j + 1) % 4];
    quad(m, {a, base}, {b, base}, {b, top}, {a, top}, facade);
  }
  quad(m, {q[0], top}, {q[1], top}, {q[2], top}, {q[3], top}, roof);
}

void arterial(Mesh &m, const Plan &p, const Street &s) {
  auto &a = p.nodes[s.a], &b = p.nodes[s.b];
  auto u = glm::normalize(b.point - a.point), v = left(u) * (.5 * s.width);
  auto q = [&](const Node &n, Point d) {
    auto point = n.point + d;
    double z = n.elevation;
    if (s.crossing == Crossing::Surface)
      z = pavement(p, s.cell, point);
    if (s.crossing == Crossing::RiverBridge) {
      // The final station joins the full crossfall of the riverbank.
      auto k = unsigned(&s - p.streets.data());
      if ((&n == &a &&
           (!k || p.streets[k - 1].crossing != Crossing::RiverBridge ||
            p.streets[k - 1].b != s.a)) ||
          (&n == &b && (k + 1 == p.streets.size() ||
                        p.streets[k + 1].crossing != Crossing::RiverBridge ||
                        p.streets[k + 1].a != s.b)))
        z = pavement(p, s.cell, point);
    }
    return D(point, z + .16);
  };
  quad(m, q(a, -v), q(b, -v), q(b, v), q(a, v), s.farmTrack ? gravel : asphalt);
}
V coverColor(const Block &b) {
  if (b.space == Space::Plaza)
    return {.49, .408, .32};
  if (b.space == Space::Sports)
    return {.055, .35, .185};
  return glm::mix(V{.033, .154, .073}, V{.112, .258, .056}, random01(b.id, 1));
}
void aggregate(Mesh &m, const Plan &p, unsigned k) {
  auto &b = p.blocks[k];
  auto &c = p.cells[b.cell];
  if (b.space != Space::None) {
    pavedQuad(m, c, patch(p.outline(b), .046, .046, .908, .908), coverColor(b));
    return;
  }
  if (!b.buildings)
    return;
  auto outline = std::minmax_element(c.heights.begin(), c.heights.end());
  double base = *outline.first - 1.;
  auto roof =
      glm::mix(V{.245, .247, .227}, V{.57, .534, .47}, random01(b.id, 2));
  if (b.use == Zone::Industrial)
    roof = glm::mix(roof, V{.28, .45, .58}, .6f);
  if (b.use == Zone::Residential && b.meanHeight < 12.)
    roof = glm::mix(roof, V{.36, .126, .062}, random01(b.id, 3) * .72f);
  for (unsigned i = 0; i < b.rows.size(); ++i) {
    auto &r = b.rows[i];
    // A single mean volume erases towers on the approach to a district.
    // Resolve only the prominent rows. Reuse the district proxy and its
    // stepped roof for the peaks, and the actual footprint for each neighbor.
    if (r.peakHeight >= 125.f ||
        (r.peakHeight >= 65.f && r.peakHeight - r.meanHeight > 22.f)) {
      for (auto &house : rowBuildings(p, k, i)) {
        if (house.height >= 125. || house.height >= r.peakHeight * .95 ||
            house.height >= r.meanHeight + 22.) {
          appendBuildingProxy(m, house, false);
        } else {
          Quad footprint;
          std::ranges::copy(house.footprint, footprint.begin());
          volume(m, footprint, house.base - house.foundation,
                 house.base + house.height, house.facade, roof);
        }
      }
      continue;
    }
    auto row = rowOutline(p, b, i);
    double z = ground(c, uv(row, .5, .5)) + r.meanHeight;
    volume(m, row, base, z, r.facade,
           roof * (.86f + .27f * random01(b.id, 8 + i)));
  }
}
void arrival(Mesh &m, const Plan &p, const Lot &lot) {
  auto &b = lot.building;
  auto &s = p.streets[lot.street];
  auto &c = p.cells[p.blocks[lot.block].cell];
  auto u = glm::normalize(b.entrance - lot.access);
  auto end = lot.access + u * (s.width * .5 - .3);
  auto top = b.entrance + u * .08;
  auto side = left(u) * (b.use == Use::Factory ? 2.9 : 1.31);
  quad(m, {end - side, ground(c, end - side) + .31}, {top - side, b.base + .04},
       {top + side, b.base + .04}, {end + side, ground(c, end + side) + .31},
       {.54, .49, .407});
  if (!b.serviceBay.empty()) {
    Quad bay;
    std::ranges::copy(b.serviceBay, bay.begin());
    pavedQuad(m, c, bay, {.27, .255, .24}, .14);
  }
}
void append(Mesh &out, const Mesh &in) {
  unsigned first = out.vertices.size();
  out.vertices.insert(out.vertices.end(), in.vertices.begin(),
                      in.vertices.end());
  for (unsigned i : in.indices)
    out.indices.push_back(i + first);
}
} // namespace

CityModel::CityModel(Plan input, const std::filesystem::path &edits,
                     bool standalone)
    : plan(std::move(input)), index(plan), surface(plan),
      changes(edits.empty() ? Changes{plan.id, 0, {}}
                            : readChanges(edits, plan.id)),
      editKey(editId(changes)) {
  auto start = Clock::now();
  const auto edited = affectedBlocks(plan, changes);
  overview.reserve(index.chunks.size());
  for (auto &chunk : index.chunks) {
    auto &out = overview.emplace_back();
    auto &m = out.mesh;
    for (auto i : chunk.cells) {
      auto first = m.vertices.size();
      surface.append(m, plan, i);
      if (index.banks[i]) {
        // Approximate available rooting area with dry survey stations,
        // discounted by potential vegetation on sandy or rocky banks.
        auto patch = std::span(m.vertices).subspan(first);
        auto dry = std::ranges::count_if(
            patch, [](const Vertex &v) { return v.metalRough.x < .08f; });
        double fraction = double(dry) / patch.size();
        index.banks[i] = fraction >= .08 &&
                         fraction * plan.cells[i].vegetation >= .015 &&
                         std::ranges::any_of(patch, [](const Vertex &v) {
                           return v.metalRough.x >= .5f;
                         });
      }
    }
    for (auto i : chunk.cells) {
      auto &c = plan.cells[i];
      unsigned first = m.indices.size();
      if (c.pattern == Pattern::Farmland) {
        ++farms;
        for (auto &strip : farmLayout(plan, c))
          pavedQuad(m, c, strip.boundary,
                    cropTint(strip.crop, strip.suitability, strip.id), .16);
      }
      // Aggregate strips span multiple parcels. Replace a touched block
      // with its surviving proxies even when no page is resident.
      std::optional<Page> replacement;
      for (unsigned j = 0; j < c.blockCount; ++j) {
        auto k = c.firstBlock + j;
        if (edited.empty() || !std::ranges::binary_search(edited, k)) {
          aggregate(m, plan, k);
          continue;
        }
        if (!replacement)
          replacement.emplace(generate(plan, i, changes));
        for (auto &lot : replacement->lots)
          if (lot.block == k)
            appendBuildingProxy(m, lot.building, false);
      }
      for (auto s : index.streets[i])
        arterial(m, plan, plan.streets[s]);
      if (m.indices.size() != first)
        out.sections.push_back({i, first, unsigned(m.indices.size() - first)});
    }
    finish(m, plan);
    bytes += meshBytes(m);
  }
  if (standalone) {
    horizon = surface.surroundings(plan);
    finish(horizon, plan);
    bytes += meshBytes(horizon);
  }
  overviewMs = Milliseconds(Clock::now() - start).count();
}
GeometryPage geometry(const CityModel &city, const Selection &selection) {
  auto &p = city.plan;
  const auto &c = p.cells.at(selection.cell);
  // Outside the administrative area only continuous terrain has detail.
  auto page =
      c.pattern == Pattern::Outside
          ? Page{.id = c.id, .cell = selection.cell, .lots = {}, .fields = {}}
          : generate(p, selection.cell, city.changes);
  GeometryPage out;
  out.parcelMs = page.parcelMs;
  out.buildingMs = page.buildingMs;
  out.plots = page.fields.size();
  auto begin = Clock::now();
  auto &m = out.mesh;
  auto &streets = city.index.streets[page.cell];
  bool near = selection.lod == Lod::Building;
  bool district = selection.lod == Lod::District;
  Canopy canopy;
  if (!district)
    streetscape(m, p, page, streets, selection.focus, near ? 260. : 0., canopy);
  else {
    for (auto s : streets)
      arterial(m, p, p.streets[s]);
    for (unsigned k = c.firstBlock; k < c.firstBlock + c.blockCount; ++k)
      if (p.blocks[k].space != Space::None)
        aggregate(m, p, k);
  }
  groves(m, canopy, city, page, selection);
  yards(m, p, page, selection, canopy);
  out.trees = unsigned(canopy.trees.size());
  canopy.append(m);
  for (auto &lot : page.lots) {
    auto &b = lot.building;
    auto center = (b.footprint[0] + b.footprint[2]) * .5;
    double range = glm::distance(center, selection.focus);
    if (near && range < 195.) {
      append(m, buildingMesh(b, true));
      arrival(m, p, lot);
      ++out.facades;
    } else {
      appendBuildingProxy(m, b, !district);
      ++out.proxies;
    }
  }
  finish(m, p);
  out.meshMs = Milliseconds(Clock::now() - begin).count();
  return out;
}
} // namespace omg::city::metro
