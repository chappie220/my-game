#include "engine/planet/coordinates.hpp"
#include "engine/settlement/continental_highway.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numeric>
#include <queue>
#include <tuple>

namespace omg::city {
namespace {
using D = glm::dvec3;
using Path = std::vector<D>;
constexpr unsigned none = ~0u;
constexpr double infinity = std::numeric_limits<double>::infinity();

// Coarse probes are for route finding only. The sea veto is checked again
// before committing an edge, with a shorter step in the coastal fringe.
bool dry(const planet::Definition &world, D a, D b, double step) {
  const auto count =
      unsigned(std::ceil(planet::arcDistance(a, b, world.radius) / step));
  for (unsigned i = 1; i < count; ++i)
    if (planet::roadSample(world,
                           glm::normalize(glm::mix(a, b, double(i) / count)))
            .water >= .5f)
      return false;
  return true;
}

struct Probe {
  D up;
  planet::RoadSample terrain;
};
Probe probe(const planet::Definition &world, D up) {
  return {up, planet::roadSample(world, up)};
}
struct Link {
  unsigned a, b;
  double meters, cost;
  bool blocked{};
  unsigned other(unsigned i) const { return a == i ? b : a; }
};
struct Vertex {
  Probe site;
  std::vector<unsigned> edges;
};
struct GraphSurvey {
  std::vector<Vertex> vertices;
  std::vector<Link> links;
  // The same point on either side of a face seam has the same direction.
  // Sub-mm quantisation also joins a town coincident with a survey probe.
  std::map<std::array<std::int64_t, 3>, unsigned> lookup;
  unsigned add(Probe p) {
    auto key = glm::round(p.up * 1.e12);
    auto [it, inserted] =
        lookup.emplace(std::array{std::int64_t(key.x), std::int64_t(key.y),
                                  std::int64_t(key.z)},
                       unsigned(vertices.size()));
    if (inserted)
      vertices.push_back({p, {}});
    return it->second;
  }
  void link(unsigned a, unsigned b, double radius) {
    if (a == b)
      return; // shared town/grid node
    auto &u = vertices[a], &v = vertices[b];
    if (std::ranges::any_of(u.edges,
                            [&](unsigned i) { return links[i].other(a) == b; }))
      return;
    auto &s = u.site.terrain, &t = v.site.terrain;
    auto length = planet::arcDistance(u.site.up, v.site.up, radius);
    auto rise = std::abs(s.height - t.height);
    // Penalise passes, incised highlands and coastal earthworks. Neither steep
    // nor excluded regions are holes in the terrestrial connectivity graph.
    auto factor = 1. + .00011 * (s.height + t.height) +
                  .11 * (s.incision + t.incision) +
                  .32 * (std::min(s.height, t.height) < 40.);
    u.edges.push_back(unsigned(links.size()));
    v.edges.push_back(unsigned(links.size()));
    links.push_back({a, b, length, length * factor + 13. * rise});
  }
};

// Cells are owned by their canonical cube address, never by the first
// streamed neighbour. Adaptive coastal probes share corners across LODs.
constexpr unsigned baseLevel = 7, side = 1u << baseLevel,
                   tiles = 6 * side * side;
unsigned tileIndex(planet::Tile t) {
  return (t.face * side + t.y) * side + t.x;
}
struct Cell {
  std::array<Probe, 4> corners;
};
void survey(const planet::Definition &w, planet::Tile tile,
            std::vector<Cell> &out) {
  Cell cell;
  unsigned dryCount = 0;
  for (unsigned i = 0; i < 4; ++i) {
    auto &c = cell.corners[i];
    c = probe(w, planet::direction(tile, (i & 1) * planet::cells,
                                   (i >> 1) * planet::cells));
    dryCount += c.terrain.water < .5f;
  }
  const auto mid = probe(w, planet::direction(tile));
  if (tile.level < 10 && (dryCount != 0 || mid.terrain.water < .5f) &&
      (dryCount != 4 || mid.terrain.water >= .5f)) {
    for (unsigned k = 0; k < 4; ++k)
      survey(w,
             {tile.face, tile.level + 1, tile.x * 2 + (k & 1),
              tile.y * 2 + (k >> 1)},
             out);
  } else if (dryCount >= 2)
    out.push_back(cell);
}

GraphSurvey surveyWorld(const planet::Definition &w,
                        std::span<const HighwayTown> towns,
                        GenerationQueue &queue) {
  std::vector<std::vector<unsigned>> local(tiles);
  GraphSurvey graph;
  for (unsigned i = 0; i < towns.size(); ++i) {
    auto site = probe(w, towns[i].up);
    if (site.terrain.water >= .5f || graph.add(site) != i)
      throw std::logic_error("coincident or submerged settlement anchor");
    local[tileIndex(planet::locate(site.up, baseLevel))].push_back(i);
  }
  std::vector<std::vector<Cell>> cells(tiles);
  queue.run(Stage::Scan, 0, [&](unsigned job) {
    for (unsigned i = job; i < tiles; i += unsigned(queue.size())) {
      auto &batch = cells[i];
      batch.clear();
      survey(w, {i / (side * side), baseLevel, i % side, i / side % side},
             batch);
    }
  });
  for (unsigned i = 0; i < tiles; ++i) {
    std::vector<unsigned> corners;
    for (auto &cell : cells[i]) {
      std::array<unsigned, 4> ids{};
      unsigned used = 0;
      for (auto &c : cell.corners)
        if (c.terrain.water < .5f) {
          auto v = graph.add(c);
          for (unsigned k = 0; k < used; ++k)
            graph.link(v, ids[k], w.radius);
          ids[used++] = v;
          if (!local[i].empty())
            corners.push_back(v);
        }
    }
    for (auto a : local[i]) {
      auto up = towns[a].up;
      // Nearest probes in four local quadrants avoid isolating a recovered
      // coastal port on the wrong side of the first sampled headland.
      auto frame = planet::Tangent::at(up);
      std::array<unsigned, 4> taps{none, none, none, none};
      std::array<double, 4> nearest{infinity, infinity, infinity, infinity};
      for (auto b : corners)
        if (a != b) {
          auto q = frame.local(graph.vertices[b].site.up);
          unsigned k = (q.x > 0) + 2 * (q.y > 0);
          auto d = glm::dot(q, q);
          if (d < nearest[k]) {
            nearest[k] = d;
            taps[k] = b;
          }
        }
      for (auto b : taps)
        if (b != none)
          graph.link(a, b, w.radius);
      for (auto b : local[i])
        if (a < b)
          graph.link(a, b, w.radius);
    }
  }
  graph.lookup.clear();
  return graph;
}

struct Forest {
  std::vector<unsigned> parent;
  explicit Forest(unsigned n) : parent(n) {
    std::iota(parent.begin(), parent.end(), 0);
  }
  unsigned root(unsigned a) {
    while (parent[a] != a) {
      parent[a] = parent[parent[a]];
      a = parent[a];
    }
    return a;
  }
  bool join(unsigned a, unsigned b) {
    a = root(a);
    b = root(b);
    if (a == b)
      return false;
    parent[std::max(a, b)] = std::min(a, b);
    return true;
  }
};
struct Label {
  double cost{infinity};
  unsigned source{none}, via{none};
};
struct Connection {
  unsigned a, b;
  double cost;
  std::vector<unsigned> vertices;
  double meters{};
  bool loop{};
};

// One least-cost crossing per adjacent pair of terrestrial Voronoi
// cells. A complete distance matrix would scale quadratically in places.
std::vector<Connection> candidates(const GraphSurvey &g,
                                   std::span<const HighwayTown> towns,
                                   bool primary) {
  using Step = std::tuple<double, unsigned, unsigned>;
  std::priority_queue<Step, std::vector<Step>, std::greater<>> work;
  std::vector<Label> best(g.vertices.size());
  for (unsigned i = 0; i < towns.size(); ++i)
    if (!primary || towns[i].major) {
      best[i] = {0., i, none};
      work.emplace(0., i, i);
    }
  while (!work.empty()) {
    auto [d, source, v] = work.top();
    work.pop();
    if (best[v].cost != d || best[v].source != source)
      continue;
    for (auto k : g.vertices[v].edges) {
      auto &e = g.links[k];
      if (e.blocked)
        continue;
      auto b = e.other(v);
      auto &next = best[b];
      if (std::pair{d + e.cost, source} < std::pair{next.cost, next.source}) {
        next = {d + e.cost, source, k};
        work.emplace(next.cost, source, b);
      }
    }
  }
  using Pair = std::pair<unsigned, unsigned>;
  std::map<Pair, std::pair<double, unsigned>> meets;
  for (unsigned i = 0; i < g.links.size(); ++i) {
    const auto &e = g.links[i];
    const auto &a = best[e.a], &b = best[e.b];
    if (e.blocked || a.source == b.source)
      continue;
    auto key = std::minmax(a.source, b.source);
    auto value = std::pair{a.cost + b.cost + e.cost, i};
    auto [it, newPair] = meets.emplace(key, value);
    if (!newPair && value < it->second)
      it->second = value;
  }
  std::vector<Connection> out;
  for (auto &[pair, cross] : meets) {
    auto &[cost, k] = cross;
    auto &e = g.links[k];
    Connection c{pair.first, pair.second, cost, {}, e.meters};
    auto trace = [&](unsigned i) {
      c.vertices.push_back(i);
      while (best[i].via != none) {
        const auto &link = g.links[best[i].via];
        c.meters += link.meters;
        i = link.other(i);
        c.vertices.push_back(i);
      }
    };
    trace(e.a);
    std::ranges::reverse(c.vertices);
    trace(e.b);
    if (c.vertices.front() != c.a)
      std::ranges::reverse(c.vertices);
    out.push_back(std::move(c));
  }
  std::ranges::stable_sort(out, {}, &Connection::cost);
  return out;
}

// Bounded Dijkstra on the growing motorway graph. No relief road is
// admitted if a previously admitted shortcut already removed the detour.
using Traffic = std::vector<std::vector<std::pair<unsigned, double>>>;
bool detour(const Traffic &roads, unsigned start, unsigned goal, double limit) {
  std::vector<double> ds(roads.size(), infinity);
  using State = std::pair<double, unsigned>;
  std::priority_queue<State, std::vector<State>, std::greater<>> work;
  ds[start] = 0.;
  work.emplace(0., start);
  while (!work.empty()) {
    auto [d, a] = work.top();
    work.pop();
    if (a == goal)
      return false;
    if (ds[a] != d)
      continue;
    for (auto [b, w] : roads[a])
      if (d + w <= limit && d + w < ds[b]) {
        ds[b] = d + w;
        work.emplace(ds[b], b);
      }
  }
  return true;
}

std::vector<Connection> selectRoutes(const GraphSurvey &g,
                                     std::span<const HighwayTown> towns,
                                     std::span<const Place *const> places,
                                     double radius) {
  Forest land(unsigned(towns.size()));
  Traffic roads(towns.size());
  std::vector<Connection> selected, spares;
  auto connect = [&](Connection &c) {
    roads[c.a].emplace_back(c.b, c.meters);
    roads[c.b].emplace_back(c.a, c.meters);
    selected.push_back(std::move(c));
  };
  for (auto &c : candidates(g, towns, true)) {
    if (land.join(c.a, c.b))
      connect(c);
    else
      spares.push_back(std::move(c));
  }
  // Larger short-haul markets have priority. Limit lateral construction
  // to one added link per four hubs (rounded up) in each landmass.
  std::vector<unsigned> quotas(towns.size()), load(towns.size());
  for (unsigned i = 0; i < towns.size(); ++i)
    if (towns[i].major)
      ++quotas[land.root(i)];
  std::ranges::stable_sort(spares, {}, [&](auto &c) {
    return c.cost / std::sqrt(double(std::min(places[c.a]->residents,
                                              places[c.b]->residents)));
  });
  for (auto &c : spares) {
    auto r = land.root(c.a);
    if (4 * load[r] >= quotas[r] || roads[c.a].size() >= 5 ||
        roads[c.b].size() >= 5)
      continue;
    auto direct = planet::arcDistance(towns[c.a].up, towns[c.b].up, radius);
    if (c.meters > 2. * direct || direct > radius * .24 ||
        !detour(roads, c.a, c.b, 1.45 * direct))
      continue;
    c.loop = true;
    ++load[r];
    connect(c);
  }
  // Kruskal with a contracted backbone: every satellite joins its closest
  // available terrestrial neighbour. Parentage alone cannot prove dry access.
  for (auto &c : candidates(g, towns, false))
    if (land.join(c.a, c.b))
      selected.push_back(std::move(c));

  return selected;
}

// Metric controls limit subdivision error and bound the profile's
// secondary detour search. Extra checks catch narrow inlets near sea level.
bool appendDry(const planet::Definition &w, D a, D b, Path &out) {
  auto n = unsigned(std::ceil(planet::arcDistance(a, b, w.radius) / 1800.));
  assert(n > 0);
  auto before = probe(w, a);
  auto restore = out.size();
  for (unsigned i = 1; i <= n; ++i) {
    auto next =
        probe(w, i == n ? b : glm::normalize(glm::mix(a, b, double(i) / n)));
    if (next.terrain.water >= .5f ||
        !dry(w, before.up, next.up,
             std::min(before.terrain.height, next.terrain.height) < 120.
                 ? 70.
                 : 475.)) {
      out.resize(restore);
      return false;
    }
    out.push_back(next.up);
    before = next;
  }
  return true;
}

std::optional<unsigned> traceRoute(const planet::Definition &w,
                                   const GraphSurvey &g, const Connection &c,
                                   Path &out) {
  // Remove lattice zigzags without cutting across the pass chosen by the
  // search. If a chord is wet, retain the intervening dry control vertices.
  auto &vs = c.vertices;
  auto point = [&](size_t j) { return g.vertices[vs[j]].site.up; };
  out.push_back(point(0));
  for (size_t i = 0; i + 1 < vs.size();) {
    auto end = std::min(i + 4, vs.size() - 1);
    for (; end > i + 1; --end) {
      auto plane = glm::normalize(glm::cross(point(i), point(end)));
      bool inside = true;
      for (size_t k = i + 1; k < end; ++k)
        if (std::abs(glm::dot(point(k), plane)) * w.radius > 22000.)
          inside = false;
      if (inside && appendDry(w, point(i), point(end), out))
        break;
    }
    if (end == i + 1 && !appendDry(w, point(i), point(end), out)) {
      for (auto e : g.vertices[vs[i]].edges)
        if (g.links[e].other(vs[i]) == vs[end])
          return e;
      throw std::logic_error("missing terrestrial predecessor");
    }
    i = end;
  }
  return {};
}
} // namespace

ContinentalNetwork routeContinents(const GlobalPlan &plan,
                                   GenerationQueue &queue) {
  ContinentalNetwork out;
  auto &towns = out.towns;
  const auto &w = plan.config.world;
  std::vector<const Place *> places;
  for (auto &p : plan.places)
    places.push_back(&p);
  std::ranges::sort(places, {}, &Place::id);
  for (auto p : places)
    towns.push_back(
        {p->id, p->up, 0, !p->parent || p->type <= SettlementType::SmallCity});
  if (towns.empty())
    return out;
  assert(queue.size() > 0);
  auto g = surveyWorld(w, towns, queue);
  for (unsigned i = 0; i < places.size(); ++i)
    if (auto parent = places[i]->parent) {
      auto dest = std::ranges::lower_bound(towns, parent, {}, &HighwayTown::id);
      if (dest == towns.end() || dest->id != parent)
        throw std::logic_error("absent parent place");
      g.link(i, unsigned(dest - towns.begin()), w.radius);
    }
  // Lazy edge validation: a failed survey permanently cuts a graph edge.
  // Recompute the forest, never splitting land on slope or settlement vetoes.
  std::map<std::vector<unsigned>, Path> cache;
  for (unsigned round = 0;; ++round) {
    auto choices = selectRoutes(g, towns, places, w.radius);
    std::vector<std::optional<unsigned>> failures(choices.size());
    std::vector<Path> paths(choices.size());
    auto check = [&](unsigned job) {
      for (unsigned i = job; i < choices.size(); i += unsigned(queue.size())) {
        auto &c = choices[i];
        if (auto it = cache.find(c.vertices); it != cache.end())
          paths[i] = it->second;
        else {
          paths[i].clear();
          failures[i] = traceRoute(w, g, c, paths[i]);
        }
      }
    };
    if (!round)
      queue.run(Stage::Roads, dependency(Stage::Scan), check);
    else
      for (unsigned i = 0; i < queue.size(); ++i)
        check(i);
    if (std::ranges::any_of(failures, [](auto &e) { return e.has_value(); })) {
      // Check the surrounding cells together: removing one wet link at a
      // time forces the same bay to be rediscovered at each forest rebuild.
      std::vector<unsigned> nearby;
      for (auto failed : failures)
        if (failed) {
          auto &e = g.links[*failed];
          for (auto u : {e.a, e.b})
            for (auto j : g.vertices[u].edges) {
              auto &next = g.vertices[g.links[j].other(u)].edges;
              nearby.insert(nearby.end(), next.begin(), next.end());
            }
        }
      std::ranges::sort(nearby);
      for (auto k : std::ranges::subrange(
               nearby.begin(), std::ranges::unique(nearby).begin())) {
        auto &e = g.links[k];
        if (!e.blocked)
          e.blocked =
              !dry(w, g.vertices[e.a].site.up, g.vertices[e.b].site.up, 2000.);
      }
      cache.clear();
      for (unsigned i = 0; i < choices.size(); ++i)
        if (failures[i])
          g.links[*failures[i]].blocked = true;
        else
          cache.emplace(std::move(choices[i].vertices), std::move(paths[i]));
      continue;
    }
    // Independent terrestrial components and network connectivity check.
    // Canonical roots are the lowest place ID in each dry component.
    Forest continents(unsigned(g.vertices.size())),
        routed(unsigned(towns.size()));
    for (auto &e : g.links)
      if (!e.blocked)
        continents.join(e.a, e.b);
    for (auto &c : choices)
      routed.join(c.a, c.b);
    for (unsigned i = 0; i < towns.size(); ++i) {
      auto root = continents.root(i);
      if (root != routed.root(i))
        throw std::logic_error("disconnected highway component");
      towns[i].continent = derive(towns[root].id, 0x434f4e54);
    }
    for (unsigned i = 0; i < choices.size(); ++i) {
      auto &c = choices[i];
      auto a = places[c.a], b = places[c.b];
      Road road = towns[c.a].major && towns[c.b].major ? Road::Highway
                  : std::min(a->residents, b->residents) >= 250
                      ? Road::Arterial
                      : Road::Collector;
      auto &route = out.routes.emplace_back();
      route.edge = {
          derive(a->id, 0x42515244, b->id), c.a, c.b, road, c.meters, c.cost};
      route.path = std::move(paths[i]);
      route.reliefLink = c.loop;
    }
    auto id = [](auto &r) { return r.edge.id; };
    std::ranges::sort(out.routes, {}, id);
    if (std::ranges::adjacent_find(out.routes, std::ranges::equal_to{}, id) !=
        out.routes.end())
      throw std::logic_error("continental corridor ID collision");
    return out;
  }
}

// Nearshore routing for a sub-kilometre wet notch encountered during
// detailed engineering. Search a tangent chart aligned with the chord.
// Exact dry endpoints and a bounded domain make failure explicit.
std::optional<Path> coastalDetour(const planet::Definition &w, D a, D b) {
  const auto length = planet::arcDistance(a, b, w.radius);
  if (!(length > 0. && length < .5 * w.radius))
    throw std::invalid_argument("invalid coastal chord");
  auto axis = glm::normalize(b - a), across = glm::normalize(glm::cross(a, b));
  for (auto target : {500., 250.}) {
    auto n = std::max(2, int(std::ceil(length / target)));
    const auto pitch = glm::distance(a, b) / n;
    constexpr int margin = 14, rows = 2 * margin + 1;
    const int cols = n + rows;
    auto point = [&](int i) {
      int x = i % cols - margin, y = i / cols - margin;
      if (!y && (x == 0 || x == n))
        return x ? b : a;
      return glm::normalize(a +
                            pitch * (double(x) * axis + double(y) * across));
    };
    const int start = margin * (cols + 1), goal = start + n;
    std::vector<double> best(cols * rows, infinity);
    std::vector<int> parent(cols * rows);
    using Step = std::pair<double, int>;
    std::priority_queue<Step, std::vector<Step>, std::greater<>> work;
    best[start] = 0.;
    work.emplace(0., start);
    while (!work.empty()) {
      auto [d, i] = work.top();
      work.pop();
      if (i == goal)
        break;
      if (best[i] != d)
        continue;
      auto p = point(i);
      for (int x : {-1, 0, 1})
        for (int y : {-1, 0, 1}) {
          if (i % cols + x < 0 || i % cols + x >= cols || i / cols + y < 0 ||
              i / cols + y >= rows)
            continue;
          auto j = i + y * cols + x;
          auto cost = d + std::hypot(x, y);
          if (cost >= best[j])
            continue;
          auto q = point(j);
          if (planet::roadSample(w, q).water >= .5f || !dry(w, p, q, 40.))
            continue;
          best[j] = cost;
          parent[j] = i;
          work.emplace(cost, j);
        }
    }
    if (!std::isfinite(best[goal]))
      continue;
    Path out{b};
    for (int i = goal; i != start;) {
      auto next = parent[i];
      for (int j = next; j != start; j = parent[j])
        if (dry(w, point(i), point(parent[j]), 40.))
          next = parent[j];
      out.push_back(point(next));
      i = next;
    }
    std::ranges::reverse(out);
    return out;
  }
  return {};
}
} // namespace omg::city
