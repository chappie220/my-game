#include "engine/settlement/land.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace omg::city {
using Quad = std::array<glm::dvec3, 4>;
double sphericalArea(const Quad &q) {
  auto triangle = [](auto a, auto b, auto c) {
    return 2 *
           std::atan2(std::abs(glm::dot(a, glm::cross(b - a, c - a))),
                      1. + glm::dot(a, b) + glm::dot(b, c) + glm::dot(c, a));
  };
  return triangle(q[0], q[1], q[2]) + triangle(q[2], q[3], q[0]);
}
std::string_view name(Land l) {
  static constexpr std::array labels{
      "urban",  "suburban", "rural",       "commercial", "industrial",
      "civic",  "green",    "agriculture", "transport",  "protected",
      "forest", "wetland",  "grassland",   "desert",     "glacier",
      "water",  "rock"};
  return labels.at(unsigned(l));
}
double LandUse::area(Land l) const {
  double sum = 0.;
  for (auto &z : zones)
    if (z.use == l)
      sum += z.area;
  return sum;
}
Designation designation(const Policy &a, const RegionProfile &p,
                        const LandUse &l) {
  auto &f = p.features;
  auto ratio = [&](Land use) {
    return l.urban > 0 ? l.area(use) / l.urban : 0.;
  };
  return {a.levels.back().id,
          a.demand,
          ratio(Land::Industrial),
          ratio(Land::Green),
          ratio(Land::Commercial),
          ratio(Land::Civic),
          .55 * f.resources + .45 * f.accessibility,
          f.water,
          f.accessibility};
}
namespace {
Land natural(const Features &f) {
  switch (f.cover) {
  case Cover::Ocean:
    return Land::Water;
  case Cover::Ice:
    return Land::Glacier;
  case Cover::Wetland:
    return Land::Wetland;
  case Cover::Forest:
    return Land::Forest;
  case Cover::Grass:
    return Land::Grassland;
  case Cover::Bare:
    return f.geology == Geology::Bedrock ? Land::Rock : Land::Desert;
  }
  throw std::logic_error("unknown land cover");
}
// Nest non-overlapping rings around the regional anchor. Homothetic squares
// in the cube face have great-circle edges once projected back to the sphere.
Quad inset(const Quad &outer, glm::dvec3 center, double fraction) {
  Quad q;
  const double target = fraction * sphericalArea(outer);
  const auto axis = glm::abs(center);
  const auto face = axis.x >= axis.y && axis.x >= axis.z ? 0
                    : axis.y >= axis.z                   ? 1
                                                         : 2;
  center /= std::abs(center[face]);
  Quad plane = outer;
  for (auto &v : plane)
    v /= std::abs(v[face]);
  double lo = 0., hi = 1.;
  for (int step = 0; step < 44; ++step) {
    double t = (lo + hi) * .5;
    for (unsigned i = 0; i < 4; ++i)
      q[i] = glm::normalize(glm::mix(center, plane[i], t));
    if (sphericalArea(q) < target)
      lo = t;
    else
      hi = t;
  }
  return q;
}
} // namespace
void partition(LandUse &l, const RegionProfile &p, const Policy &a) {
  auto &f = p.features;
  auto &d = a.demand;
  auto &level = a.levels.back();
  auto &q = level.boundary;
  l.zones.clear();
  // The urban envelope is allocated first. Individual uses can be vetoed.
  double jobs = (f.flood < .45 && f.water > .18 && f.accessibility > .22 &&
                 f.protection < .2 && f.geologicalRisk < .45)
                    ? std::min(.24, d.industry * .65)
                    : 0.;
  const double shops = .24 * d.commerce, parks = .06 + .19 * d.green,
               publicShare = .055 + .025 * d.housing;
  const double housing = l.urban * (1. - shops - parks - jobs - publicShare);
  double accumulated = 0;
  auto inner = q;
  bool first = true;
  auto add = [&](Land use, double area, std::string_view reason) {
    if (area <= 0)
      return;
    accumulated += area;
    bool last = accumulated >= f.area * (1. - 1.e-13);
    Quad outer = last ? q : inset(q, p.up, accumulated / f.area);
    auto emit = [&](Quad polygon, unsigned part) {
      l.zones.push_back(
          {derive(level.id, 700 + unsigned(use), part), level.id, use, polygon,
           sphericalArea(polygon) * f.area / sphericalArea(q), reason});
    };
    if (first)
      emit(outer, 0);
    else
      for (unsigned j = 0; j < 4; ++j) {
        unsigned k = (j + 1) % 4;
        emit({inner[j], outer[j], outer[k], inner[k]}, j + 1);
      }
    first = false;
    inner = outer;
  };
  add(Land::Commercial, l.urban * shops, "central access and service demand");
  add(Land::Civic, l.urban * publicShare, "residential catchment");
  add(Land::Urban, housing * .72, "central capacity and developable land");
  add(Land::Suburban, housing * .28, "graduated density");
  add(Land::Green, l.urban * parks, "park quota and separation");
  add(Land::Industrial, l.urban * jobs,
      "freight, water, energy and safe foundations");
  add(Land::Transport, l.transport, "regional right of way");
  add(Land::Rural, l.rural, "low density residents");
  add(Land::Agriculture, l.farmland, "soil, climate, water and nearby market");
  double protect = f.cover == Cover::Ocean || f.cover == Cover::Ice
                       ? 0.
                       : l.reserve * d.protection;
  add(Land::Protected, protect, "habitat and watershed setback");
  add(natural(f), l.reserve - protect, "observed land cover");
}
} // namespace omg::city
