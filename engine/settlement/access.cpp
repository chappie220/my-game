#include "engine/settlement/access.hpp"
#include "engine/planet/coordinates.hpp"
#include <algorithm>
#include <cmath>
#include <queue>
#include <set>
#include <tuple>

namespace omg::city {
RoadStandard standard(RoadClass road) {
  // Right of way (m), speed (km/h), flow (/h), grade, radius (m), cost units/m.
  static constexpr std::array<RoadStandard, 9> specifications{
      {{38, 110, 5400, .07, 450, 12, true},
       {32, 90, 4000, .07, 300, 9, true},
       {26, 70, 2800, .10, 145, 6, false},
       {18, 55, 1800, .11, 80, 4, false},
       {12, 45, 1100, .12, 50, 3, false},
       {8, 30, 650, .12, 20, 2, false},
       {7, 35, 350, .14, 25, 1.4, false},
       {6, 18, 140, .14, 9, 1, false},
       {3, 5, 900, .09, 2, .4, false}}};
  return specifications.at(unsigned(road));
}
namespace {
using enum RoadClass;
using D = glm::dvec3;
unsigned node(AccessNetwork &n, Id id, D up, AccessKind kind) {
  n.nodes.push_back({id, planet::unitDirection(up), kind});
  return unsigned(n.nodes.size() - 1);
}
void join(AccessNetwork &n, Id id, Id corridor, unsigned a, unsigned b,
          RoadClass road, bool ramp = false, double factor = 1.,
          double length = 0.) {
  if (!length)
    length = planet::arcDistance(n.nodes.at(a).up, n.nodes.at(b).up, n.radius);
  double cost = length * standard(road).costPerMeter * factor;
  if (!(length > 0 && cost > 0 && std::isfinite(cost)))
    throw std::invalid_argument("invalid access link");
  n.links.push_back({id, corridor, a, b, road, length, cost, ramp});
}
D sharedPort(const RegionProfile &a, const RegionProfile &b) {
  // Use the canonical face edge, even where a normalized chord midpoint
  // would land strictly inside one tile.
  constexpr unsigned k = planet::cells, m = k / 2;
  for (auto edge : {planet::Left, planet::Right, planet::Bottom, planet::Top})
    if (planet::neighbor(a.tile, edge) == b.tile)
      return planet::direction(a.tile,
                               edge == planet::Left    ? 0
                               : edge == planet::Right ? k
                                                       : m,
                               edge == planet::Bottom ? 0
                               : edge == planet::Top  ? k
                                                      : m);
  throw std::invalid_argument("non-adjacent access port");
}
template <class T> auto sorted(const std::vector<T> &items) {
  std::vector<const T *> order;
  order.reserve(items.size());
  for (auto &item : items)
    order.push_back(&item);
  std::ranges::sort(order, {}, &T::id);
  return order;
}
void validate(const AccessNetwork &n) {
  std::set<Id> ids;
  for (auto &v : n.nodes)
    if (!ids.insert(v.id).second)
      throw std::invalid_argument("duplicate access node");
  for (auto &e : n.links) {
    if (!ids.insert(e.id).second)
      throw std::invalid_argument("duplicate access link");
    for (unsigned i : {e.a, e.b}) {
      auto kind = n.nodes.at(i).kind;
      bool restricted =
          kind == AccessKind::Interchange || kind == AccessKind::Toll;
      if ((standard(e.road).controlled && !restricted &&
           kind != AccessKind::Boundary) ||
          (restricted && !standard(e.road).controlled && !e.ramp))
        throw std::invalid_argument("uncontrolled motorway connection");
    }
  }
}
} // namespace
AccessNetwork buildAccess(const GlobalPlan &plan) {
  plan.config.world.validate();
  AccessNetwork n;
  n.radius = plan.config.world.radius;
  constexpr unsigned none = ~0u;
  std::map<Id, unsigned> places;
  std::vector<unsigned> hub(plan.regions.size(), none), interchange(hub);
  std::vector<Id> residents(hub.size());
  auto addPlace = [&](Id id, unsigned i, D up) {
    if (!places.emplace(id, node(n, id, up, AccessKind::Settlement)).second)
      throw std::invalid_argument("duplicate place");
    if (hub.at(i) != none)
      throw std::invalid_argument("duplicate catchment");
    hub[i] = places.at(id);
  };
  for (auto c : sorted(plan.centers)) {
    addPlace(c->id, c->region, plan.regions.at(c->region).up);
    residents[c->region] = c->population;
  }
  auto order = sorted(plan.places);
  for (auto p : order)
    if (p->parent) {
      if (!places.emplace(p->id, node(n, p->id, p->up, AccessKind::Settlement))
               .second)
        throw std::invalid_argument("duplicate satellite");
    }
  for (auto p : order)
    if (p->parent) {
      RoadClass road = p->type == SettlementType::Farmstead ? Agricultural
                       : p->type >= SettlementType::Village ? Rural
                                                            : Tertiary;
      join(n, derive(p->id, 820), 0, places.at(p->parent), places.at(p->id),
           road);
    }
  for (auto e : sorted(plan.transport.corridors)) {
    auto i = std::min(e->a, e->b), j = std::max(e->a, e->b);
    auto &a = plan.regions.at(i), &b = plan.regions.at(j);
    D gate = sharedPort(a, b);
    auto port = node(n, derive(e->id, 821), gate, AccessKind::Boundary);
    RoadClass road =
        e->road == Road::Highway
            ? (std::max(residents[i], residents[j]) >= 1000000 ? Motorway
                                                               : Expressway)
        : e->road == Road::Arterial  ? Primary
        : e->road == Road::Collector ? Secondary
                                     : Tertiary;
    for (unsigned region : {i, j}) {
      auto &r = plan.regions[region];
      auto &v = hub[region];
      if (v == none)
        v = node(n, derive(r.id, 822), r.up, AccessKind::Junction);
      auto start = v;
      Id side = derive(e->id, 823, r.id);
      if (standard(road).controlled) {
        // One shared interchange per region, offset towards the first
        // canonical trunk. Other trunks continue without leaving the motorway.
        auto &ix = interchange[region];
        if (ix == none) {
          double urban =
              region < plan.land.size() ? plan.land[region].urban : 0.;
          double setback = std::clamp(std::sqrt(urban) * .6, 500., 20000.);
          auto up = glm::normalize(
              glm::mix(r.up, gate,
                       std::min(.25, setback / planet::arcDistance(r.up, gate,
                                                                   n.radius))));
          ix = node(n, derive(r.id, 824), up, AccessKind::Interchange);
          auto approach = v;
          if (road == Motorway) {
            approach = node(n, derive(r.id, 825), r.up + up, AccessKind::Toll);
            join(n, derive(r.id, 826), 0, v, approach, Secondary, true);
          }
          join(n, derive(r.id, 827), 0, approach, ix, Secondary, true);
        }
        start = ix;
        D up = n.nodes[ix].up;
        double meters = planet::arcDistance(up, gate, n.radius);
        // Each facility lies off the mainline, with an access ramp.
        unsigned stops = unsigned(meters / 75000.);
        for (unsigned k = 0; k < stops; ++k) {
          D along =
              glm::normalize(glm::mix(up, gate, double(k + 1) / (stops + 1)));
          D offset = glm::normalize(glm::cross(up, gate)) * 120. / n.radius;
          unsigned exit =
              node(n, derive(side, 828, k), along, AccessKind::Interchange);
          unsigned layby = node(n, derive(side, 829, k), along + offset,
                                k % 2 ? AccessKind::Rest : AccessKind::Service);
          join(n, derive(side, 830, k), e->id, exit, layby, Local, true);
          join(n, derive(side, 831, k), e->id, start, exit, road, false,
               e->cost / e->meters);
          start = exit;
        }
      }
      join(n, derive(side, 832), e->id, start, port, road, false,
           e->cost / e->meters);
    }
  }
  validate(n);
  return n;
}

Id AccessNetwork::attach(Id place, const Graph &graph, D surveyUp) {
  auto it = std::ranges::find(nodes, place, &AccessNode::id);
  if (it == nodes.end() || it->kind != AccessKind::Settlement)
    throw std::out_of_range("unknown access settlement");
  unsigned hub = unsigned(it - nodes.begin()), base = unsigned(nodes.size());
  auto frame = planet::Tangent::at(planet::unitDirection(surveyUp) * radius);
  const size_t oldLinks = links.size();
  // The caller may retry after any malformed or duplicate street graph.
  try {
    for (auto &v : graph.nodes)
      node(*this, v.id, frame.planet(D(v.p, 0.)), AccessKind::Street);
    std::optional<std::tuple<Road, double, Id, unsigned>> best;
    for (auto &e : graph.edges) {
      if (e.line.size() < 2 || e.line.front() != graph.nodes.at(e.a).p ||
          e.line.back() != graph.nodes.at(e.b).p)
        throw std::invalid_argument("invalid local link");
      double meters = 0;
      for (unsigned k = 1; k < e.line.size(); ++k)
        meters += glm::distance(e.line[k - 1], e.line[k]);
      // Legacy urban perimeter streets have at-grade intersections, not
      // controlled access. Never import them as a motorway.
      auto road = std::array{Primary, Secondary,    Tertiary,
                             Local,   Agricultural, Pedestrian}
                      .at(unsigned(e.road));
      join(*this, e.id, 0, base + e.a, base + e.b, road, false, 1., meters);
      if (road == Pedestrian)
        continue;
      for (auto j : {e.a, e.b}) {
        auto &v = graph.nodes.at(j);
        auto candidate = std::tuple{e.road, -glm::length(v.p), v.id, base + j};
        if (!best || candidate < *best)
          best = candidate;
      }
    }
    if (!best)
      throw std::invalid_argument("no vehicle gateway");
    unsigned gate = std::get<3>(*best);
    join(*this, derive(place, 833), 0, hub, gate, Local);
    validate(*this);
    return nodes[gate].id;
  } catch (...) {
    nodes.resize(base);
    links.resize(oldLinks);
    throw;
  }
}

Route AccessNetwork::route(Id from, Id to, Mode mode) const {
  auto index = [&](Id id) {
    auto it = std::ranges::find(nodes, id, &AccessNode::id);
    if (it == nodes.end())
      throw std::out_of_range("unknown routing endpoint");
    return unsigned(it - nodes.begin());
  };
  auto start = index(from), finish = index(to);
  std::vector<std::vector<unsigned>> adj(nodes.size());
  for (unsigned k = 0; k < links.size(); ++k) {
    auto &e = links[k];
    if (mode == Mode::Pedestrian ? (e.ramp || standard(e.road).controlled)
                                 : e.road == Pedestrian)
      continue;
    adj.at(e.a).push_back(k);
    adj.at(e.b).push_back(k);
  }
  std::vector<double> time(nodes.size(),
                           std::numeric_limits<double>::infinity());
  std::vector<unsigned> prev(nodes.size());
  using Item = std::tuple<double, Id, unsigned>;
  std::priority_queue<Item, std::vector<Item>, std::greater<>> pending;
  time[start] = 0;
  pending.emplace(0., from, start);
  while (!pending.empty()) {
    auto [t, id, i] = pending.top();
    pending.pop();
    if (t != time[i])
      continue;
    if (i == finish) {
      Route path{t, {i}, {}};
      while (i != start) {
        auto k = prev[i];
        auto &e = links[k];
        i = e.a == i ? e.b : e.a;
        path.nodes.push_back(i);
        path.edges.push_back(k);
      }
      std::ranges::reverse(path.nodes);
      std::ranges::reverse(path.edges);
      return path;
    }
    for (unsigned k : adj[i]) {
      auto &e = links[k];
      unsigned j = e.a == i ? e.b : e.a;
      double speed = mode == Mode::Pedestrian
                         ? 1.4
                         : (e.ramp ? 35. : standard(e.road).speedKmh) / 3.6;
      double next =
          t + e.meters / speed + (nodes[j].kind == AccessKind::Toll ? 20. : 0.);
      if (next < time[j]) {
        time[j] = next;
        prev[j] = k;
        pending.emplace(next, nodes[j].id, j);
      }
    }
  }
  return {};
}
} // namespace omg::city
