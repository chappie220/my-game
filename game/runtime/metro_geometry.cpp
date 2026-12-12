#include "game/runtime/metro_geometry.hpp"
#include "game/runtime/metro_streetscape.hpp"
#include <algorithm>
#include <chrono>
#include <numeric>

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
void surface(Mesh &m, const Neighborhood &c, const Quad &q, V color,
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
void terrain(Mesh &m, const Plan &p, const Neighborhood &c) {
  // Quarter stations coincide with every possible cross-street on the cell.
  unsigned n = c.built() || c.node != none ? 4 : 1;
  if (c.terrain == GroundType::River || c.terrain == GroundType::Wetland)
    n = 6;
  auto first = unsigned(m.vertices.size());
  auto &h = c.heights;
  V base = substrate(c);
  for (unsigned j = 0; j <= n; ++j)
    for (unsigned k = 0; k <= n; ++k) {
      double u = double(k) / n, v = double(j) / n;
      auto xy = uv(c.corners, u, v);
      double z =
          std::lerp(std::lerp(h[0], h[1], u), std::lerp(h[3], h[2], u), v);
      V color = base;
      float water = c.terrain == GroundType::Ocean ? 1.f : 0.f;
      if (n == 6) {
        // The protected corridor is broader than the bed. Locate the bed
        // itself from the same incision field used by bridge alignment.
        auto s = planet::sample(p.world, p.up(xy));
        water = std::max(float(s.water),
                         float(glm::smoothstep(.92f, .98f, s.incision)));
        color = glm::mix(base, V{.025, .19, .215}, water);
      }
      auto ix =
          glm::mix(c.corners[1] - c.corners[0], c.corners[2] - c.corners[3], v);
      auto iy =
          glm::mix(c.corners[3] - c.corners[0], c.corners[2] - c.corners[1], u);
      D dx{ix, std::lerp(h[1] - h[0], h[2] - h[3], v)};
      D dy{iy, std::lerp(h[3] - h[0], h[2] - h[1], u)};
      if (c.terrain != GroundType::Ocean && !c.built()) {
        color *= float(.97 + .095 * std::sin(.00173 * xy.x + .00121 * xy.y) +
                       .055 * std::sin(.005 * xy.y - .002 * xy.x));
      }
      m.vertices.push_back({V(xy, std::max(0., z)),
                            V(glm::normalize(glm::cross(dx, dy))),
                            color,
                            {water, .78f},
                            {},
                            {V(glm::normalize(dx)), 1}});
      if (k < n && j < n) {
        auto a = first + j * (n + 1) + k, b = a + n + 1;
        m.indices.insert(m.indices.end(), {a, a + 1, b + 1, a, b + 1, b});
      }
    }
}

void arterial(Mesh &m, const Plan &p, const Street &s) {
  auto &a = p.nodes[s.a], &b = p.nodes[s.b];
  auto u = glm::normalize(b.point - a.point), v = left(u) * (.5 * s.width);
  auto q = [&](const Node &n, Point d) {
    return D(n.point + d, n.elevation + .19);
  };
  bool raised = a.elevated || b.elevated || s.crossing != Crossing::Surface;
  V color = raised ? V{.24, .255, .25} : V{.082, .092, .098};
  quad(m, q(a, -v), q(b, -v), q(b, v), q(a, v), color);
}
V coverColor(const Block &b) {
  if (b.space == Space::Plaza)
    return {.49, .408, .32};
  if (b.space == Space::Sports)
    return {.055, .35, .185};
  return glm::mix(V{.033, .154, .073}, V{.112, .258, .056}, random01(b.id, 1));
}
void aggregate(Mesh &m, const Plan &p, const Block &b) {
  auto q = p.outline(b);
  auto &c = p.cells[b.cell];
  if (b.space != Space::None) {
    surface(m, c, patch(q, .046, .046, .908, .908), coverColor(b));
    return;
  }
  if (!b.buildings)
    return;
  if (b.axis == 1)
    std::rotate(q.begin(), q.begin() + 1, q.end());
  auto outline = std::minmax_element(c.heights.begin(), c.heights.end());
  double base = *outline.first - 1.;
  auto roof =
      glm::mix(V{.245, .247, .227}, V{.57, .534, .47}, random01(b.id, 2));
  if (b.use == Zone::Industrial)
    roof = glm::mix(roof, V{.28, .45, .58}, .6f);
  if (b.use == Zone::Residential && b.meanHeight < 12.)
    roof = glm::mix(roof, V{.36, .126, .062}, random01(b.id, 3) * .72f);
  V facade = b.use == Zone::Commercial ? V(.27, .35, .389) : V(.51, .465, .412);
  // Preserve both frontage bands and measured roof coverage. No parcel,
  // floor, window or facade assets are retained by this representation.
  double span = std::clamp(.38 + .07 * b.buildings, .54, .85);
  double depth = std::clamp(.5 * b.coverage / span, .018, .37);
  double margin = std::min(.457 - depth, .062 + (.85 - span) * .17);
  for (unsigned i = 0; i < 2; ++i) {
    auto row = patch(q, .5 * (1. - span), i == 0 ? margin : 1. - margin - depth,
                     span, depth);
    double z = ground(c, uv(row, .5, .5)) +
               b.meanHeight * (.82 + .36 * random01(b.id, 5 + i));
    volume(m, row, base, z, facade,
           roof * (.86f + .27f * random01(b.id, 8 + i)));
  }
}
V cropTint(Id id) {
  return glm::mix(V{.087, .241, .055}, V{.47, .38, .112}, random01(id, 7));
}
void fields(Mesh &m, const Neighborhood &c, const Page &page, bool close) {
  for (auto &field : page.fields) {
    Quad q;
    std::ranges::copy(field.boundary, q.begin());
    auto color = cropTint(field.id);
    if (field.practice == Practice::Paddy)
      color = glm::mix(color, V{.047, .224, .184}, .68f);
    if (field.practice == Practice::Orchard)
      color = {.069, .192, .04};
    surface(m, c, q, color, .16);
    if (!close)
      continue;
    for (unsigned i = 0; i < 18; ++i)
      surface(m, c, patch(q, (i + .18) / 18., .022, .48 / 18., .956),
              color * .66f, .33);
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
    surface(m, c, bay, {.27, .255, .24}, .14);
  }
}
void mass(Mesh &m, const Building &b, bool medium) {
  Quad q;
  std::ranges::copy(b.footprint, q.begin());
  double top = b.base + b.height;
  auto color = b.facade;
  auto roof = glm::mix(color, V{.245, .25, .24}, .58f);
  auto glass = b.use == Use::Office ? V{.074, .18, .245} : V{.082, .128, .156};
  if (!medium)
    color = glm::mix(color, glass, b.use == Use::Office ? .58f : .27f);
  if (b.floors > 9 && medium) {
    // A compact podium and inset tower preserve the street wall at mid LOD.
    auto step = b.base + b.height * .21;
    volume(m, q, b.base - b.foundation, step, color, roof);
    q = patch(q, .045, .045, .91, .91);
    volume(m, q, step, top, color, roof);
  } else
    volume(m, q, b.base - b.foundation, top, color, roof);
  if (!medium)
    return;
  // Glazing bands remain readable at block distance. Individual mullions,
  // balconies and entrances are part of the full procedural envelope.
  for (unsigned j = 0; j < 4; ++j) {
    auto a = q[j], z = q[(j + 1) % 4];
    auto v = -left(glm::normalize(z - a)) * .1;
    auto start = glm::mix(a, z, .065) + v, end = glm::mix(a, z, .935) + v;
    double storey = (b.height - 1.) / b.floors;
    for (unsigned i = 0; i < b.floors; ++i) {
      double low = b.base + storey * (i + .23);
      if (b.floors > 9 && low < b.base + .21 * b.height)
        continue;
      double high = low + storey * (b.use == Use::Office ? .64 : .48);
      quad(m, {start, low}, {end, low}, {end, high}, {start, high}, glass);
    }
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

CityModel::CityModel(Plan input, const std::filesystem::path &edits)
    : plan(std::move(input)), index(plan),
      changes(edits.empty() ? Changes{plan.id, 0, {}}
                            : readChanges(edits, plan.id)),
      editKey(editId(changes)) {
  auto start = Clock::now();
  overview.reserve(index.chunks.size());
  for (auto &chunk : index.chunks) {
    auto &out = overview.emplace_back();
    auto &m = out.mesh;
    for (auto i : chunk.cells)
      terrain(m, plan, plan.cells[i]);
    for (auto i : chunk.cells) {
      auto &c = plan.cells[i];
      unsigned first = m.indices.size();
      if (c.pattern == Pattern::Farmland) {
        ++farms;
        double gap = c.node == none ? .025 : std::min(.09, 20. / plan.pitch);
        for (unsigned k = 0; k < 8; ++k)
          surface(m, c,
                  patch(c.corners, (k % 4) * .25 + gap, (k / 4) * .5 + gap,
                        .25 - 2 * gap, .5 - 2 * gap),
                  cropTint(derive(c.id, 973, k)), .16);
      }
      for (auto &b : plan.blocksOf(i))
        aggregate(m, plan, b);
      for (auto s : index.streets[i])
        arterial(m, plan, plan.streets[s]);
      if (m.indices.size() != first)
        out.sections.push_back({i, first, unsigned(m.indices.size() - first)});
    }
    finish(m, plan);
    bytes += meshBytes(m);
  }
  overviewMs = Milliseconds(Clock::now() - start).count();
}
GeometryPage geometry(const CityModel &city, const Selection &selection) {
  auto &p = city.plan;
  auto page = generate(p, selection.cell, city.changes);
  GeometryPage out;
  out.parcelMs = page.parcelMs;
  out.buildingMs = page.buildingMs;
  out.plots = page.fields.size();
  auto begin = Clock::now();
  auto &m = out.mesh;
  auto &c = p.cells[page.cell];
  auto &streets = city.index.streets[page.cell];
  bool near = selection.lod == Lod::Building;
  bool district = selection.lod == Lod::District;
  if (!district)
    streetscape(m, p, page, streets, selection.focus, near ? 260. : 0.);
  else {
    for (auto s : streets)
      arterial(m, p, p.streets[s]);
    for (auto &b : p.blocksOf(page.cell))
      if (b.space != Space::None)
        aggregate(m, p, b);
  }
  fields(m, c, page, near);
  for (auto &lot : page.lots) {
    auto &b = lot.building;
    auto center = (b.footprint[0] + b.footprint[2]) * .5;
    double range = glm::distance(center, selection.focus);
    if (near && range < 195.) {
      append(m, buildingMesh(b, true));
      arrival(m, p, lot);
      ++out.facades;
    } else {
      mass(m, b, !district);
      ++out.proxies;
    }
  }
  finish(m, p);
  out.meshMs = Milliseconds(Clock::now() - begin).count();
  return out;
}
} // namespace omg::city::metro
