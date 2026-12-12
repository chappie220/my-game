#include "engine/settlement/access.hpp"
#include "tools/metropolitan_export.hpp"
#include <algorithm>
#include <limits>

namespace omg::city::metro {
namespace {
std::string_view label(const AccessLink &e) {
  if (e.transfer)
    return "AddressTransfer";
  if (e.street)
    return name(*e.street);
  constexpr std::array road{"Motorway",  "Expressway",   "Primary",
                            "Secondary", "Tertiary",     "Local",
                            "Rural",     "Agricultural", "Pedestrian"};
  return road.at(unsigned(e.road));
}
} // namespace

Journey externalRoute(const GlobalPlan &g, const Plan &p) {
  // Only test an actual outgoing corridor. A disconnected island has no
  // implied road to a neighboring catchment just because it is close.
  auto region = p.place.region;
  auto best = std::pair{std::numeric_limits<double>::infinity(), none};
  for (auto &c : g.transport.corridors)
    if (region == c.a || region == c.b)
      best = std::min(best, std::pair{c.meters, c.a == region ? c.b : c.a});
  if (best.second == none)
    return {};
  auto to = std::ranges::find(g.centers, best.second, &city::Center::region);
  if (to == g.centers.end())
    throw std::logic_error("corridor missing a settlement endpoint");
  auto access = buildAccess(g);
  access.attach(p);
  auto it = std::ranges::find(p.centers, true, &Center::secondary);
  auto &start = it != p.centers.end() ? *it : p.centers.front();
  auto from = p.nodes.at(p.cells.at(start.cell).node).id;
  auto route = access.route(from, to->id);
  if (route.nodes.empty())
    throw std::logic_error("no vehicle path to adjacent corridor endpoint");
  Journey result{start.id, from, to->id, best.second, 0., route.seconds, {}};
  result.legs.reserve(route.edges.size());
  for (size_t i = 0; i < route.edges.size(); ++i) {
    auto &e = access.links.at(route.edges[i]);
    auto a = access.nodes.at(route.nodes[i]).id;
    auto b = access.nodes.at(route.nodes[i + 1]).id;
    result.legs.push_back(
        {e.id, a, b, e.corridor, label(e), e.meters, e.ramp, e.transfer});
    if (!e.transfer)
      result.meters += e.meters;
  }
  return result;
}
} // namespace omg::city::metro
