#include "engine/planet/coordinates.hpp"
#include "engine/settlement/global.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <queue>
#include <set>
#include <tuple>

namespace omg::city {
namespace detail {
std::optional<glm::dvec3> accessPort(const planet::Definition &,
                                     const RegionProfile &,
                                     const RegionProfile &);
} // namespace detail
namespace {
constexpr unsigned none = ~0u;
struct Link {
  Corridor edge;
  double grade{};
  bool selected{};
};
struct Vertex {
  std::vector<unsigned> incident;
  double distance{std::numeric_limits<double>::infinity()};
  unsigned source{none}, previous{none};
  double population{};
};
unsigned other(const Link &link, unsigned vertex) {
  return link.edge.a == vertex ? link.edge.b : link.edge.a;
}

// Pre-population surface right-of-way reservation only. These eligibility
// limits affect land budgets, never continental connectivity or structures.
bool blocked(const RegionProfile &r) {
  const auto &f = r.features;
  return !r.excluded.empty() || f.cover == Cover::Ocean ||
         f.cover == Cover::Ice || f.protection > .85 || f.flood >= .8 ||
         f.slope > .11;
}

// Check coarse grades along the great circle, including both landings.
// A bridge designation reserves a river crossing for a later local survey.
std::optional<Link> surveyLink(const planet::Definition &world,
                               const RegionProfile &a, const RegionProfile &b) {
  const auto &p = a.features;
  const auto &q = b.features;
  double slope = std::max(p.slope, q.slope);
  double river = std::max(p.river, q.river);
  double grade = 0;
  auto prev = a.up;
  double height = p.elevation;
  for (unsigned i = 1; i <= 4; ++i) {
    auto up = planet::unitDirection(glm::mix(a.up, b.up, .25 * i));
    double h = q.elevation;
    if (i < 4) {
      auto sample = planet::sample(world, up);
      if (sample.water >= .5 || sample.ice >= .65)
        return {};
      h = sample.height;
      double cosine = std::clamp(glm::dot(up, sample.normal), .001, 1.);
      slope = std::max(slope, std::sqrt(1. - cosine * cosine) / cosine);
      river = std::max(river, sample.incision *
                                  (.4 + .6 * std::max(p.river, q.river)));
    }
    double length = planet::arcDistance(prev, up, world.radius);
    if (!(length > 0))
      throw std::invalid_argument("coincident region centers");
    grade = std::max(grade, std::abs(height - h) / length);
    if (grade > .12 || slope >= .22)
      return {};
    prev = up;
    height = h;
  }
  // Local fixture graphs without planetary tile addresses have no seam.
  if (a.worldKey && !detail::accessPort(world, a, b))
    return {};
  bool bridge = river >= .5;
  if (bridge && (slope > .14 || grade > .07))
    return {};
  double meters = planet::arcDistance(a.up, b.up, world.radius);
  double factor = 1 + 6 * slope + 60 * grade * grade +
                  .5 * (p.protection + q.protection) + p.flood + q.flood +
                  river * .6 + (bridge ? .4 : 0.);
  Id id = derive(std::min(a.id, b.id), 0x524f555445, std::max(a.id, b.id));
  return Link{{id, 0, 0, Road::Local, meters, meters * factor, bridge}, grade};
}

struct Meeting {
  double cost;
  unsigned index;
  auto operator<=>(const Meeting &) const = default;
};

// Multi-source Dijkstra partitions the graph. Edges between two partitions
// are candidate joins of their shortest paths, without an all-pairs matrix.
unsigned expand(std::vector<Vertex> &vertices, const std::vector<Link> &links) {
  using State = std::tuple<double, unsigned, unsigned>;
  std::priority_queue<State, std::vector<State>, std::greater<>> queue;
  for (unsigned i = 0; i < vertices.size(); ++i)
    if (vertices[i].source == i)
      queue.emplace(0., i, i);
  unsigned expanded = 0;
  while (!queue.empty()) {
    auto [distance, source, i] = queue.top();
    queue.pop();
    const auto &v = vertices[i];
    if (distance != v.distance || source != v.source)
      continue;
    ++expanded;
    for (auto index : v.incident) {
      const auto &link = links[index];
      auto j = other(link, i);
      auto &dest = vertices[j];
      const double d = distance + link.edge.cost;
      if (std::tie(d, source) < std::tie(dest.distance, dest.source)) {
        dest.distance = d;
        dest.source = source;
        dest.previous = index;
        queue.emplace(d, source, j);
      }
    }
  }
  return expanded;
}

unsigned join(const std::vector<Vertex> &vertices, std::vector<Link> &links) {
  std::vector<Meeting> meetings;
  for (unsigned i = 0; i < links.size(); ++i) {
    const auto &e = links[i].edge;
    const auto &a = vertices[e.a], &b = vertices[e.b];
    if (a.source != b.source)
      meetings.push_back({a.distance + e.cost + b.distance, i});
  }
  std::ranges::sort(meetings);
  std::vector<unsigned> parent(vertices.size());
  std::iota(parent.begin(), parent.end(), 0);
  auto root = [&](unsigned i) {
    while (i != parent[i]) {
      parent[i] = parent[parent[i]];
      i = parent[i];
    }
    return i;
  };
  auto trace = [&](unsigned i) {
    while (vertices[i].previous != none) {
      auto &link = links[vertices[i].previous];
      if (link.selected)
        break;
      link.selected = true;
      i = other(link, i);
    }
  };
  unsigned joined = 0;
  for (const auto &meeting : meetings) {
    auto &link = links[meeting.index];
    unsigned a = link.edge.a, b = link.edge.b;
    auto x = root(vertices[a].source), y = root(vertices[b].source);
    if (x == y)
      continue;
    parent[y] = x;
    ++joined;
    link.selected = true;
    trace(a);
    trace(b);
  }
  return joined;
}

// Traffic proxy: removing a tree edge separates two populations. The smaller
// catchment limits through demand. Compute all cuts in one postorder per tree.
void assignRoads(std::span<const RegionProfile> regions,
                 std::vector<Vertex> &vertices, std::vector<Link> &links) {
  std::vector<unsigned> predecessor(vertices.size(), none);
  for (unsigned root = 0; root < vertices.size(); ++root) {
    if (vertices[root].source != root || predecessor[root] != none)
      continue;
    std::vector<unsigned> order{root};
    for (size_t k = 0; k < order.size(); ++k) {
      auto i = order[k];
      for (auto e : vertices[i].incident) {
        if (!links[e].selected || e == predecessor[i])
          continue;
        unsigned j = other(links[e], i);
        predecessor[j] = e;
        order.push_back(j);
      }
    }
    for (size_t k = order.size(); k > 1; --k) {
      auto i = order[k - 1];
      auto j = other(links[predecessor[i]], i);
      vertices[j].population += vertices[i].population;
    }
    for (size_t k = 1; k < order.size(); ++k) {
      auto i = order[k];
      auto &link = links[predecessor[i]];
      auto &e = link.edge;
      double part = vertices[i].population;
      double demand = std::min(part, vertices[root].population - part);
      auto prefers = [&](unsigned r) {
        const auto &w = regions[r].roads;
        return w[0] + .5 * w[1] - .5 * w[2] - w[3];
      };
      demand *= 1. + .25 * (prefers(e.a) + prefers(e.b));
      e.road = demand >= 1000000 && link.grade <= .07  ? Road::Highway
               : demand >= 100000 && link.grade <= .10 ? Road::Arterial
               : demand >= 10000 && link.grade <= .11  ? Road::Collector
                                                       : Road::Local;
    }
  }
}
} // namespace

TransportNetwork connectRegions(const planet::Definition &world,
                                std::span<const RegionProfile> regions,
                                std::span<const Center> centers,
                                std::span<const LandUse> land,
                                GenerationQueue *queue) {
  if (queue && queue->size() != regions.size())
    throw std::invalid_argument("mismatched transport queue");
  if (!land.empty() && land.size() != regions.size())
    throw std::invalid_argument("missing land use");
  world.validate();
  if (regions.size() > 6u * 64 * 64)
    throw std::invalid_argument("regional graph exceeds level 6");
  TransportNetwork network;
  std::vector<Vertex> vertices(regions.size());
  for (auto &c : centers) {
    if (c.region >= regions.size() || vertices[c.region].source != none ||
        !c.population || !regions[c.region].excluded.empty())
      throw std::invalid_argument("invalid transport anchor");
    auto &v = vertices[c.region];
    v.source = c.region;
    v.distance = 0;
    v.population = static_cast<double>(c.population);
  }
  std::vector<Link> links;
  std::set<Id> ids;
  for (const auto &r : regions) {
    if (!ids.insert(r.id).second)
      throw std::invalid_argument("duplicate region ID");
    const auto &f = r.features;
    auto fraction = [](double x) { return x >= 0 && x <= 1.; };
    if (!(std::abs(glm::length(r.up) - 1.) < 1e-8 && f.slope >= 0 &&
          std::isfinite(f.slope) && std::isfinite(f.elevation) &&
          fraction(f.protection) && fraction(f.flood) && fraction(f.river) &&
          std::ranges::all_of(r.roads, fraction)))
      throw std::invalid_argument("invalid transport profile");
  }
  // Each job owns all outgoing surveys to higher addresses. Only the
  // canonical reduction mutates the shared adjacency and path search.
  std::vector<std::vector<Link>> staged(regions.size());
  auto survey = [&](unsigned i) {
    std::vector<Link> from;
    const auto &a = regions[i];
    auto neighbors = a.adjacent;
    std::ranges::sort(neighbors);
    auto last = std::ranges::unique(neighbors).begin();
    for (unsigned j : std::ranges::subrange(neighbors.begin(), last)) {
      if (j >= regions.size() || !std::ranges::contains(regions[j].adjacent, i))
        throw std::invalid_argument("invalid regional adjacency");
      if (i >= j || blocked(a) || blocked(regions[j]))
        continue;
      if (auto link = surveyLink(world, a, regions[j])) {
        if (!land.empty())
          for (auto k : {i, j}) {
            auto &l = land[k];
            auto &f = regions[k].features;
            double acquisition =
                (l.urban + .55 * l.rural + .35 * l.farmland) / f.area;
            double ecology = l.area(Land::Protected) / f.area;
            double freight = l.area(Land::Industrial) / f.area;
            link->edge.cost +=
                link->edge.meters * (.35 * f.geologicalRisk + .18 * ecology +
                                     std::max(0., acquisition - .5 * freight));
          }
        link->edge.a = i;
        link->edge.b = j;
        from.push_back(*link);
      }
    }
    staged[i] = std::move(from);
  };
  if (queue)
    queue->run(Stage::Roads, dependency(Stage::Land), survey);
  else
    for (unsigned i = 0; i < regions.size(); ++i)
      survey(i);
  for (const auto &from : staged)
    for (auto &link : from) {
      vertices[link.edge.a].incident.push_back(links.size());
      vertices[link.edge.b].incident.push_back(links.size());
      links.push_back(link);
    }
  network.expanded = expand(vertices, links);
  network.components = centers.size() - join(vertices, links);
  // Retain feeder paths from productive, unpopulated catchments to the
  // nearest reachable market. Every predecessor belongs to one Dijkstra
  // tree, so these branches cannot introduce cycles into the road forest.
  for (unsigned i = 0; i < land.size(); ++i) {
    if (land[i].farmland < 40000. || vertices[i].source == none)
      continue;
    for (unsigned j = i; vertices[j].previous != none;) {
      auto &link = links[vertices[j].previous];
      if (link.selected)
        break;
      link.selected = true;
      j = other(link, j);
    }
  }
  assignRoads(regions, vertices, links);
  for (const auto &link : links) {
    if (!link.selected)
      continue;
    if (!ids.insert(link.edge.id).second)
      throw std::runtime_error("corridor ID collision");
    network.corridors.push_back(link.edge);
  }
  return network;
}
} // namespace omg::city
