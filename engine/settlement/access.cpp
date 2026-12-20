#include "engine/settlement/access.hpp"
#include "engine/settlement/continental_highway.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/metro/plan.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <queue>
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
// Coarse clearance test along a real link, including its destination.
bool dry(const planet::Definition &world, D up) {
  auto s = planet::sample(world, glm::normalize(up));
  return s.water < .5 && s.ice < .65;
}
bool clear(const planet::Definition &world, D a, D b) {
  for (unsigned i = 1; i <= 4; ++i)
    if (!dry(world, glm::mix(a, b, i * .25)))
      return false;
  return true;
}
} // namespace
// Shared by the graph search and access construction. The centre chord does
// not generally intersect the exact middle of a curved cube-face seam.
namespace detail {
std::optional<glm::dvec3> accessPort(const planet::Definition &world,
                                     const RegionProfile &a,
                                     const RegionProfile &b) {
  constexpr int k = planet::cells, mid = k / 2;
  for (auto edge : {planet::Left, planet::Right, planet::Bottom, planet::Top}) {
    if (planet::neighbor(a.tile, edge) != b.tile)
      continue;
    // Move both ends of a regional connection together, alternating along
    // the shared edge. A rejected port never enters the spanning forest.
    auto at = [&](int m) {
      return planet::direction(a.tile,
                               edge == planet::Left    ? 0
                               : edge == planet::Right ? k
                                                       : m,
                               edge == planet::Bottom ? 0
                               : edge == planet::Top  ? k
                                                      : m);
    };
    for (int i = 0; i < 2 * k - 1; ++i) {
      int delta = ((i % 2) ? -(i + 1) / 2 : i / 2);
      int m = (2 * mid + delta) / 2;
      auto up = delta % 2 == 0 ? at(m) : glm::normalize(at(m) + at(m + 1));
      if (!a.worldKey || (clear(world, a.up, up) && clear(world, b.up, up)))
        return up;
    }
    return {};
  }
  throw std::invalid_argument("non-adjacent access port");
}
} // namespace detail
namespace {
template <class T> auto sorted(const std::vector<T> &items) {
  std::vector<const T *> order;
  order.reserve(items.size());
  for (auto &item : items)
    order.push_back(&item);
  std::ranges::sort(order, {}, &T::id);
  return order;
}
void validate(const AccessNetwork &n) {
  // A flat scratch list bounds the cost of validating a large import.
  std::vector<Id> ids;
  ids.reserve(n.nodes.size() + n.links.size());
  for (auto &v : n.nodes)
    ids.push_back(v.id);
  for (auto &e : n.links) {
    ids.push_back(e.id);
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
  std::ranges::sort(ids);
  if (std::ranges::adjacent_find(ids) != ids.end())
    throw std::invalid_argument("duplicate access identity");
}
} // namespace
AccessNetwork buildAccess(const GlobalPlan &plan) {
  if (!plan.transport.highways)
    return reservationAccess(plan);
  const auto &roads = *plan.transport.highways;
  AccessNetwork n;
  n.radius = plan.config.world.radius;
  n.source = plan.id;
  n.worldKey = plan.config.world.key();
  for (auto &t : roads.towns)
    node(n, t.id, t.up, AccessKind::Settlement);
  // Store distances along the surveyed centreline. The routing graph
  // contracts the interior of each page, never the ramp or a change of
  // structure. The geometry itself remains in the immutable route.
  for (auto &r : roads.routes) {
    const auto &e = r.edge;
    const bool trunk = e.road == Road::Highway;
    const auto road = trunk                      ? Motorway
                      : e.road == Road::Arterial ? Primary
                                                 : Secondary;
    unsigned prev = e.a, start = 0;
    const unsigned end = unsigned(r.nodes.size() - 1);
    for (unsigned k = 1; k <= end; ++k) {
      const auto &station = r.nodes[k];
      const bool terminal = trunk && (k == 1 || k == end - 1);
      if (k != end && !terminal && k % 32 &&
          station.incoming == r.nodes[k + 1].incoming)
        continue;
      const auto kind =
          terminal ? AccessKind::Interchange : AccessKind::Boundary;
      unsigned next =
          k == end ? e.b : node(n, derive(e.id, 870, k), station.up, kind);
      double length = station.distance - r.nodes[start].distance;
      bool ramp = trunk && (!start || k == end);
      n.links.push_back({derive(e.id, 871, k), e.id, prev, next,
                         ramp ? Secondary : road, length,
                         e.cost * (length / e.meters), ramp, false,
                         station.incoming});
      prev = next;
      start = k;
    }
  }
  validate(n);
  return n;
}

AccessNetwork reservationAccess(const GlobalPlan &plan) {
  plan.config.world.validate();
  AccessNetwork n;
  n.radius = plan.config.world.radius;
  n.source = plan.id;
  n.worldKey = plan.config.world.key();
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
    auto &world = plan.config.world;
    auto portUp = detail::accessPort(world, a, b);
    if (!portUp)
      throw std::invalid_argument("no dry shared port");
    D gate = *portUp;
    auto port = node(n, derive(e->id, 821), gate, AccessKind::Boundary);
    RoadClass road =
        e->road == Road::Highway
            ? (std::max(residents[i], residents[j]) >= 1000000 ? Motorway
                                                               : Expressway)
        : e->road == Road::Arterial  ? Primary
        : e->road == Road::Collector ? Secondary
                                     : Tertiary;
    // A non-residential survey is keyed by its landscape ID so an
    // agricultural destination can be routed to without creating a city.
    auto farm = [&](unsigned k) {
      return residents[k] == 0 && k < plan.land.size() &&
             plan.land[k].farmland > 0.;
    };
    if (road == Tertiary && (farm(i) || farm(j)))
      road = Agricultural;
    for (unsigned region : {i, j}) {
      auto &r = plan.regions[region];
      auto &v = hub[region];
      if (v == none)
        v = node(n, derive(r.id, farm(region) ? 719 : 822), r.up,
                 AccessKind::Junction);
      auto start = v;
      Id side = derive(e->id, 823, r.id);
      if (standard(road).controlled) {
        // One shared interchange per region, offset towards the first
        // canonical trunk. Other trunks continue without leaving the motorway.
        auto &ix = interchange[region];
        auto facilities = [&](D up) -> std::optional<unsigned> {
          unsigned stops =
              unsigned(planet::arcDistance(up, gate, n.radius) / 75000.);
          if (!r.worldKey)
            return stops;
          D prev = up;
          for (unsigned k = 0; k < stops; ++k) {
            auto next =
                glm::normalize(glm::mix(up, gate, double(k + 1) / (stops + 1)));
            if (!clear(world, prev, next))
              return {};
            prev = next;
          }
          if (!clear(world, prev, gate))
            return {};
          return stops;
        };
        // If a shared interchange cuts across the sea, try a separate ramp
        // towards this port. Keep shortening its offset until the road is
        // dry. As a last resort omit the optional intermediate facilities.
        std::optional<unsigned> count;
        if (ix != none) {
          start = ix;
          count = facilities(n.nodes[ix].up);
        }
        if (!count) {
          double urban =
              region < plan.land.size() ? plan.land[region].urban : 0.;
          double setback = std::clamp(std::sqrt(urban) * .6, 500., 20000.);
          double fraction = std::min(
              .25, setback / planet::arcDistance(r.up, gate, n.radius));
          D up{};
          for (unsigned trial = 0; trial < 20; ++trial, fraction *= .5) {
            up = glm::normalize(glm::mix(r.up, gate, fraction));
            D toll = glm::normalize(r.up + up);
            if (r.worldKey &&
                (!clear(world, r.up, toll) || !clear(world, toll, up) ||
                 !clear(world, r.up, up)))
              continue;
            count = facilities(up);
            if (count)
              break;
            if (trial >= 4 && clear(world, up, gate)) {
              count = 0;
              break;
            }
          }
          if (!count)
            throw std::invalid_argument("no dry interchange ramp");
          Id owner = ix == none ? r.id : side;
          start = node(n, derive(owner, 824), up, AccessKind::Interchange);
          if (ix == none)
            ix = start;
          auto approach = v;
          if (road == Motorway) {
            approach = node(n, derive(owner, 825), r.up + up, AccessKind::Toll);
            join(n, derive(owner, 826), 0, v, approach, Secondary, true);
          }
          join(n, derive(owner, 827), 0, approach, start, Secondary, true);
        }
        D up = n.nodes[start].up;
        unsigned stops = *count;
        for (unsigned k = 0; k < stops; ++k) {
          D along =
              glm::normalize(glm::mix(up, gate, double(k + 1) / (stops + 1)));
          D offset = glm::normalize(glm::cross(up, gate)) * 120. / n.radius;
          unsigned exit =
              node(n, derive(side, 828, k), along, AccessKind::Interchange);
          bool usable = !r.worldKey ||
                        clear(world, along, glm::normalize(along + offset));
          if (!usable) {
            offset = -offset;
            usable = clear(world, along, glm::normalize(along + offset));
          }
          if (usable) {
            unsigned layby =
                node(n, derive(side, 829, k), along + offset,
                     k % 2 ? AccessKind::Rest : AccessKind::Service);
            join(n, derive(side, 830, k), e->id, exit, layby, Local, true);
          }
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

namespace {
// Temporary, index-only connectivity checks. In particular, a pair of ramps
// cannot repair a severed pedestrian connection between surface streets.
struct Groups {
  std::vector<unsigned> parent;
  explicit Groups(size_t n) : parent(n) {
    std::iota(parent.begin(), parent.end(), 0);
  }
  unsigned root(unsigned i) {
    while (i != parent[i]) {
      parent[i] = parent[parent[i]];
      i = parent[i];
    }
    return i;
  }
  void unite(unsigned i, unsigned j) {
    auto a = root(i), b = root(j);
    parent[std::max(a, b)] = std::min(a, b);
  }
};
} // namespace

Id AccessNetwork::attach(const metro::Plan &p) {
  using Class = metro::StreetClass;
  auto it = std::ranges::find(nodes, p.place.id, &AccessNode::id);
  if (it == nodes.end() || it->kind != AccessKind::Settlement)
    throw std::out_of_range("unknown metropolitan settlement");
  if (!source || source != p.source || radius != p.world.radius ||
      worldKey != p.world.key() || p.generator != metro::version ||
      p.profile != p.policy.levels.back().id ||
      p.id != metro::identity(p.place.id, p.profile))
    throw std::invalid_argument("foreign metropolitan plan");
  auto frame = planet::Tangent::at(planet::unitDirection(p.place.up) * radius);
  if (frame.origin != p.frame.origin || frame.axes != p.frame.axes ||
      !(glm::distance(it->up, p.place.up) < 1.e-10))
    throw std::invalid_argument("inconsistent metropolitan chart");
  auto hub = unsigned(it - nodes.begin());
  auto transferId = derive(p.place.id, 833);
  if (std::ranges::contains(links, transferId, &AccessLink::id))
    throw std::invalid_argument("place already has a street network");
  if (p.core >= p.cells.size() || p.centers.empty() ||
      p.centers.front().cell != p.core || p.streets.empty() ||
      p.nodes.size() + nodes.size() > std::numeric_limits<unsigned>::max() ||
      p.streets.size() + links.size() >= std::numeric_limits<unsigned>::max())
    throw std::invalid_argument("incomplete metropolitan street network");
  for (auto &center : p.centers) {
    const auto &cell = p.cells.at(center.cell);
    if (!cell.built() || cell.node >= p.nodes.size() ||
        p.nodes[cell.node].elevated ||
        !(glm::distance(p.nodes[cell.node].point, cell.center) < .001))
      throw std::invalid_argument("invalid metropolitan center");
  }
  auto gate = p.cells[p.core].node;
  unsigned base = unsigned(nodes.size());
  const size_t oldLinks = links.size();
  try {
    nodes.reserve(base + p.nodes.size());
    links.reserve(oldLinks + p.streets.size() + 1);
    for (auto &v : p.nodes) {
      if (v.cell >= p.cells.size() ||
          p.cells[v.cell].terrain != metro::GroundType::Land ||
          p.cells[v.cell].pattern == metro::Pattern::Outside ||
          !std::isfinite(v.elevation))
        throw std::invalid_argument("invalid metropolitan junction");
      node(*this, v.id, p.frame.planet(D(v.point, 0.)),
           v.elevated ? AccessKind::Interchange : AccessKind::Street);
    }
    Groups vehicles(p.nodes.size()), walking(p.nodes.size());
    for (auto &s : p.streets) {
      auto &a = p.nodes.at(s.a), &b = p.nodes.at(s.b);
      // Keep the finer metropolitan classification alongside the intercity
      // travel standard so that residential lanes remain identifiable.
      auto road = std::array{Motorway, Expressway, Primary, Secondary,
                             Tertiary, Local,      Local,   Secondary}
                      .at(unsigned(s.kind));
      if (s.farmTrack) {
        if (s.kind != Class::Local || !s.freight || s.transit || s.railReserve ||
            s.width != standard(Agricultural).width ||
            s.crossing != Crossing::Surface)
          throw std::invalid_argument("inconsistent agricultural track");
        road = Agricultural;
      }
      bool ramp = s.kind == Class::Ramp, trunk = standard(road).controlled;
      if (s.cell >= p.cells.size() ||
          p.cells[s.cell].terrain != metro::GroundType::Land ||
          p.cells[s.cell].pattern == metro::Pattern::Outside ||
          !(s.width > 0. && std::isfinite(s.width)) ||
          (trunk && !(a.elevated && b.elevated)) ||
          (a.elevated || b.elevated) != (ramp || trunk) ||
          (s.crossing == Crossing::Viaduct) != (ramp || trunk) ||
          (!ramp && !trunk && s.crossing != Crossing::Surface &&
           s.crossing != Crossing::RiverBridge))
        throw std::invalid_argument("inconsistent metropolitan road class");
      double grade = trunk ? .07 : ramp ? .10 : .12;
      double run = glm::distance(a.point, b.point);
      double rise = std::abs(b.elevation - a.elevation);
      if (!(run > .01 && std::isfinite(run) && rise <= grade * run + .0001))
        throw std::invalid_argument("invalid metropolitan grade");
      auto u = base + s.a, v = base + s.b;
      double arc = planet::arcDistance(nodes[u].up, nodes[v].up, radius);
      join(*this, s.id, 0, u, v, road, ramp, 1., std::hypot(arc, rise));
      links.back().crossing = s.crossing;
      links.back().street = s.kind;
      vehicles.unite(s.a, s.b);
      if (!trunk && !ramp)
        walking.unite(s.a, s.b);
    }
    for (unsigned i = 0; i < p.nodes.size(); ++i)
      if (vehicles.root(i) != vehicles.root(gate) ||
          (!p.nodes[i].elevated && walking.root(i) != walking.root(gate)))
        throw std::invalid_argument("disconnected metropolitan streets");
    // The regional settlement denotes the entire catchment. Its nominal
    // position need not coincide with the buildable terrace selected later.
    // This is a zero-cost address change, never an unsurveyed shortcut.
    links.push_back(
        {transferId, 0, hub, base + gate, Local, 0., 0., false, true});
    validate(*this);
    return nodes[base + gate].id;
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
  if (start == finish)
    return {0., {start}, {}};
  // Keep adjacency contiguous and transient. Fill backwards so the final
  // spans visit roads in input order without a separate cursor per node.
  std::vector<size_t> offsets(nodes.size() + 1);
  for (auto &e : links) {
    if (e.a >= nodes.size() || e.b >= nodes.size())
      throw std::out_of_range("invalid routing link");
    ++offsets[e.a];
    ++offsets[e.b];
  }
  std::partial_sum(offsets.begin(), offsets.end(), offsets.begin());
  std::vector<unsigned> edges(offsets.back());
  for (unsigned k = unsigned(links.size()); k-- > 0;) {
    auto &e = links[k];
    edges[--offsets[e.a]] = k;
    edges[--offsets[e.b]] = k;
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
    for (size_t pos = offsets[i]; pos < offsets[i + 1]; ++pos) {
      auto k = edges[pos];
      auto &e = links[k];
      if (mode == Mode::Pedestrian ? (e.ramp || standard(e.road).controlled)
                                   : e.road == Pedestrian)
        continue;
      unsigned j = e.a == i ? e.b : e.a;
      double speed = mode == Mode::Pedestrian
                         ? 1.4
                         : (e.ramp ? 35. : standard(e.road).speedKmh) / 3.6;
      double next =
          t + e.meters / speed + (nodes[j].kind == AccessKind::Toll ? 20. : 0.);
      // A zero-length address transfer must never replace its own predecessor.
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
