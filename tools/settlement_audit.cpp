#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <set>
#include <tuple>

namespace {
using namespace omg::city;
double edgeDistance(Point p, Point a, Point b) {
  auto d = b - a;
  return glm::distance(
      p, a + d * std::clamp(glm::dot(d, p - a) / glm::dot(d, d), 0., 1.));
}
// Test both sets of separating axes. Then measure the distance between
// disjoint convex sets, including corner/edge pairs.
double distance(const Polygon &a, const Polygon &b) {
  bool apart = false;
  double best = 1e9;
  auto test = [&](const Polygon &x, const Polygon &y) {
    for (size_t i = 0; i < x.size(); ++i) {
      auto p = x[i], q = x[(i + 1) % x.size()];
      bool outside = true;
      for (auto t : y) {
        outside &= glm::dot(t - p, Point(p.y - q.y, q.x - p.x)) < 0;
        best = std::min(best, edgeDistance(t, p, q));
      }
      apart |= outside;
    }
  };
  test(a, b);
  test(b, a);
  return apart ? best : 0.;
}
// Count directed nearest neighbours. Equal height in storeys and both
// dimensions within 2 m, deliberately ignoring colour, use and detailing.
unsigned similarNeighbours(std::span<const Building> buildings) {
  auto centre = [](auto &b) { return (b.footprint[0] + b.footprint[2]) * .5; };
  auto size = [](auto &b) {
    auto &p = b.footprint;
    return Point(glm::distance(p[0], p[1]), glm::distance(p[0], p[3]));
  };
  unsigned similar = 0;
  for (auto &b : buildings) {
    const Building *nearest = nullptr;
    double best = std::numeric_limits<double>::infinity();
    for (auto &other : buildings) {
      if (other.id == b.id)
        continue;
      double d = glm::distance(centre(b), centre(other));
      if (d < best) {
        nearest = &other;
        best = d;
      }
    }
    if (nearest && b.floors == nearest->floors &&
        glm::all(
            glm::lessThanEqual(glm::abs(size(b) - size(*nearest)), Point(2.))))
      ++similar;
  }
  return similar;
}
struct Totals {
  unsigned lots{}, homes{};
  double land{}, roof{}, floor{};
};
void audit(const Snapshot &s) {
  auto &g = s.graph;
  auto &site = s.site.candidates.at(s.site.chosen.value());
  std::cout.precision(13);
  std::cout << "center " << site.up.x << " " << site.up.y << " " << site.up.z
            << "\n";
  std::vector<double> areas;
  std::set<Id> outside;
  for (auto &b : s.blocks.blocks)
    if (b.openFrontage)
      outside.insert(b.id);
    else
      areas.push_back(b.area);
  std::ranges::sort(areas);
  std::cout << "blocks " << areas.size() << " area_p10_p50_p90";
  for (auto p : {.1, .5, .9})
    std::cout << " " << areas.at(size_t(std::ceil(areas.size() * p)) - 1);
  std::cout << "\nroads " << g.edges.size()
            << " highway_arterial_collector_local_service_path";
  for (unsigned i = 0; i < 6; i++)
    std::cout << " " << std::ranges::count(g.edges, Road(i), &Edge::road);
  std::cout << "\ntees "
            << std::ranges::count(g.intersections, Junction::Tee,
                                  &Intersection::kind)
            << " crosses "
            << std::ranges::count(g.intersections, Junction::Cross,
                                  &Intersection::kind)
            << "\n";
  std::array<Totals, 9> forms{};
  std::map<Id, const Parcel *> lots;
  for (auto &p : s.parcels) {
    auto &f = forms.at(unsigned(p.form));
    ++f.lots;
    f.land += p.area;
    lots.emplace(p.id, &p);
  }
  unsigned conflicts = 0, intrusions = 0, retries = 0, high = 0;
  unsigned outerBuildings = 0, interior = 0, nearCross = 0, midStreet = 0;
  double closest = 1e9, extra = 1e9;
  std::set<std::tuple<Use, unsigned, int, int>> signatures;
  for (auto &b : s.buildings) {
    const auto &p = *lots.at(b.parcel);
    outerBuildings += outside.contains(p.block);
    auto center = (b.footprint[0] + b.footprint[2]) * .5;
    double street = 1e9;
    for (auto &e : g.edges)
      for (size_t i = 1; i < e.line.size(); ++i)
        street =
            std::min(street, edgeDistance(center, e.line[i - 1], e.line[i]) -
                                 e.width * .5);
    interior += street >= 16.;
    auto &line = g.edges.at(p.edge).line;
    double length = 0., along = 0., nearest = 1e9;
    for (size_t i = 1; i < line.size(); ++i) {
      auto a = line[i - 1], v = line[i] - a;
      double d = edgeDistance(p.access, a, line[i]);
      if (d < nearest) {
        nearest = d;
        along = length + std::clamp(glm::dot(p.access - a, v) / glm::length(v),
                                    0., glm::length(v));
      }
      length += glm::length(v);
    }
    midStreet += along >= .3 * length && along <= .7 * length;
    nearCross += std::ranges::any_of(g.intersections, [&](auto &hub) {
      return (hub.kind == Junction::Cross ||
              hub.kind == Junction::Roundabout) &&
             glm::distance(g.nodes[hub.node].p, center) <= 25.;
    });
    double gap = 1e9;
    for (auto &hub : g.intersections) {
      if (hub.exclusion.empty())
        throw std::runtime_error("missing exclusion");
      gap = std::min(gap, distance(b.footprint, hub.exclusion));
    }
    intrusions += gap < 1e-6;
    conflicts += gap + 1e-6 < p.setback;
    closest = std::min(closest, gap);
    extra = std::min(extra, gap - p.setback);
    retries += b.attempt != 0;
    high += b.floors >= 12;
    double w = glm::distance(b.footprint[0], b.footprint[1]);
    double d = glm::distance(b.footprint[0], b.footprint[3]);
    signatures.emplace(b.use, b.floors, std::lround(w), std::lround(d));
    auto &f = forms.at(unsigned(p.form));
    ++f.homes;
    f.roof += w * d;
    f.floor += w * d * b.floors;
  }
  std::cout << "lots " << s.parcels.size() << " buildings "
            << s.buildings.size() << " tall " << high << " retries " << retries
            << " distinct_program_floor_width_depth " << signatures.size()
            << " similar_neighbours " << similarNeighbours(s.buildings) << "\n"
            << "intrusions " << intrusions << " violations_including_setback "
            << conflicts << " min_gap_m " << closest << " min_after_setback_m "
            << extra << "\n";
  std::cout << "outer_strips " << outside.size() << " outer_buildings "
            << outerBuildings << " interior_16m " << interior << " mid_street "
            << midStreet << " near_cross_25m " << nearCross << "\n";
  std::cout << "form,lots,buildings,parcel_m2,footprint_m2,envelope_floor_m2\n";
  constexpr const char *names[] = {"standard", "old",   "housing",
                                   "retail",   "tower", "shore",
                                   "slope",    "park",  "civic"};
  for (size_t i = 0; i < forms.size(); i++) {
    auto &f = forms[i];
    if (f.lots)
      std::cout << names[i] << "," << f.lots << "," << f.homes << "," << f.land
                << "," << f.roof << "," << f.floor << "\n";
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc != 2)
      throw std::invalid_argument("usage: omg_settlement_audit terrain");
    omg::city::Request r{};
    r.config = omg::city::scenario(argv[1]);
    r.config.rings = 4;
    r.config.kind = omg::city::Kind::Urban;
    r.deferPavement = true;
    auto s = omg::city::generate(r);
    if (!s.site.chosen || s.buildings.empty())
      throw std::runtime_error("no viable urban site");
    audit(s);
  } catch (const std::exception &e) {
    std::cerr << e.what() << "\n";
    return 1;
  }
}
