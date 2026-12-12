#include "engine/settlement/industry.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <stdexcept>

namespace omg::city {
namespace {
// Reachability is shared by all plants. A collector without an arterial
// outlet cannot stand in for a freight corridor.
std::vector<bool> freightRoutes(const Graph &g) {
  std::vector<bool> reached(g.nodes.size());
  std::vector<std::vector<unsigned>> neighbors(g.nodes.size());
  std::queue<unsigned> queue;
  auto visit = [&](unsigned i) {
    if (!reached[i]) {
      reached[i] = true;
      queue.push(i);
    }
  };
  for (auto &e : g.edges) {
    if (e.width < 8. || (e.road != Road::Collector && e.road != Road::Arterial))
      continue;
    if (e.a >= g.nodes.size() || e.b >= g.nodes.size() || e.line.size() < 2 ||
        e.line.front() != g.nodes[e.a].p || e.line.back() != g.nodes[e.b].p)
      throw std::invalid_argument("broken freight route");
    neighbors[e.a].push_back(e.b);
    neighbors[e.b].push_back(e.a);
    if (e.road == Road::Arterial)
      visit(e.a);
  }
  while (!queue.empty()) {
    unsigned i = queue.front();
    queue.pop();
    for (auto j : neighbors[i])
      visit(j);
  }
  return reached;
}

bool inside(const Polygon &boundary, Point p) {
  // Parcel subdivision and service bays use convex CCW outlines.
  if (boundary.size() < 3)
    return false;
  for (size_t i = 0; i < boundary.size(); ++i) {
    auto a = boundary[i], d = boundary[(i + 1) % boundary.size()] - a;
    if (!(glm::dot(Point{-d.y, d.x}, p - a) >= -1.e-7))
      return false;
  }
  return true;
}
bool usableBay(const Parcel &p, const Building &b) {
  auto &pad = b.serviceBay;
  if (pad.size() != 4 || b.apron < 3.75 ||
      !std::ranges::all_of(pad, [&](Point q) { return inside(p.boundary, q); }))
    return false;
  auto u = pad[1] - pad[0], v = pad[3] - pad[0];
  return glm::length(u) >= 7. - 1.e-7 && glm::length(v) >= 3. - 1.e-7 &&
         std::abs(glm::dot(u, v)) < 1.e-7 &&
         glm::distance(pad[2], pad[1] + v) < 1.e-7 &&
         separation(pad, b.footprint) > 0;
}

void buffers(Plant &p, const LocalZone &source,
             std::span<const LocalZone> zones, Point wind,
             const Compatibility &matrix) {
  auto center = [](const LocalZone &z) {
    if (z.boundary.size() < 3)
      throw std::invalid_argument("missing zone boundary");
    return std::accumulate(z.boundary.begin(), z.boundary.end(), Point{}) /
           double(z.boundary.size());
  };
  auto origin = center(source);
  p.separated = true;
  for (auto &other : zones) {
    if (source.id == other.id)
      continue;
    double requirement = matrix.distance(Land::Industrial, other.use);
    if (!requirement)
      continue;
    if (source.subtype == "heavy industry")
      requirement *= matrix.heavyMultiplier;
    if (glm::dot(wind, center(other) - origin) > 0)
      requirement *= matrix.downwindMultiplier;
    double gap = separation(source.boundary, other.boundary);
    if (p.buffer < 0 || gap < p.buffer)
      p.buffer = gap;
    if (!(gap >= requirement))
      p.separated = false;
  }
}
Feed connection(const Utilities &u, Utility kind, Id building) {
  Feed f{};
  for (auto &net : u.networks) {
    if (net.kind != kind)
      continue;
    for (auto &t : net.nodes) {
      if (t.facility != Facility::Consumer || t.building != building)
        continue;
      if (f.terminal || !t.id || !std::isfinite(t.demand) ||
          !(t.demand >= t.served && t.served >= 0))
        throw std::invalid_argument("ambiguous or invalid industrial meter");
      f = {t.id, t.demand, t.served};
    }
  }
  return f;
}
void service(Plant &p, const Utilities &u) {
  p.water = connection(u, Utility::Water, p.building);
  p.drain = connection(u, Utility::Drain, p.building);
  p.power = connection(u, Utility::Power, p.building);
  // The municipal sewer load includes stormwater and 85% of supplied
  // process water. Preserve the rain share before sizing the pretreatment
  // stage. Its power is reserved within the factory's metered allocation.
  p.wastewater = .85 * p.water.served;
  const double storm = std::max(0., p.drain.demand - p.wastewater);
  const double discharge = std::max(0., p.drain.served - storm);
  const double treatmentPower = .05 * p.power.served;
  p.capacity = std::min(discharge, treatmentPower / 2.);
  p.treated = std::min(p.wastewater, p.capacity);
  if (!p.zone)
    p.reason = "not in industrial zone";
  else if (!p.separated)
    p.reason = "insufficient separation";
  else if (!p.freight)
    p.reason = "no freight route";
  else if (p.loading.empty())
    p.reason = "missing loading bay";
  else if (!(p.power.demand > 0) || p.power.shortage() > 1.e-8)
    p.reason = "power shortage";
  else if (!(p.water.demand > 0) || p.water.shortage() > 1.e-8)
    p.reason = "water shortage";
  else if (!p.drain.terminal || p.drain.shortage() > 1.e-8)
    p.reason = "drainage shortage";
  else if (p.treated + 1.e-8 < p.wastewater)
    p.reason = "pretreatment shortage";
  p.operational = p.reason.empty();
}
} // namespace
std::vector<Plant> commission(const Graph &graph,
                              std::span<const LocalZone> zones,
                              std::span<const Parcel> parcels,
                              std::span<const Building> buildings,
                              const Utilities &utilities, Point wind,
                              const Compatibility &matrix) {
  std::vector<Plant> result;
  if (std::ranges::none_of(buildings,
                           [](auto &b) { return b.use == Use::Factory; }))
    return result;
  auto reached = freightRoutes(graph);
  std::map<Id, const LocalZone *> owners;
  std::map<Id, const Parcel *> lots;
  std::set<Id> ids;
  for (auto &z : zones)
    if (!owners.emplace(z.block, &z).second || !ids.insert(z.id).second)
      throw std::invalid_argument("duplicate industrial zone");
  for (auto &lot : parcels)
    if (!lots.emplace(lot.id, &lot).second)
      throw std::invalid_argument("duplicate industrial parcel");
  for (auto &b : buildings) {
    if (b.use != Use::Factory)
      continue;
    auto &p = result.emplace_back();
    p.building = b.id;
    p.id = derive(b.id, 940);
    p.treatment = derive(p.id, 941);
    if (!ids.insert(p.id).second || !ids.insert(p.treatment).second)
      throw std::invalid_argument("duplicate industrial facility");
    auto &lot = *lots.at(b.parcel);
    auto zone = owners.find(lot.block);
    if (zone != owners.end() && zone->second->use == Land::Industrial &&
        lot.zone == Zone::Industrial) {
      p.zone = zone->second->id;
      buffers(p, *zone->second, zones, wind, matrix);
    }
    auto &e = graph.edges.at(lot.edge);
    if ((e.road == Road::Collector || e.road == Road::Arterial) &&
        e.width >= 8. && reached.at(e.a))
      p.freight = e.id;
    if (usableBay(lot, b))
      p.loading = b.serviceBay;
    service(p, utilities);
    if (p.operational) {
      // Game-scale proxy. Hold all production until the full process stream
      // can be pretreated. Only the residual load enters the municipal sewer.
      const bool heavy = zone->second->subtype == "heavy industry";
      const double load = p.treated * (heavy ? .9 : .3);
      p.captured = load * (heavy ? .95 : .9);
      p.residual = load - p.captured;
    }
  }
  std::ranges::sort(result, {}, &Plant::id);
  return result;
}
} // namespace omg::city
