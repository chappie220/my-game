#include "engine/settlement/utilities.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <stdexcept>

namespace omg::city {
namespace {
using D = glm::dvec3;
constexpr unsigned none = ~0u;

struct Station {
  Id id;
  Point p;
  Ground ground;
  std::vector<unsigned> neighbors;
};
struct ServiceLine {
  const Building &house;
  const Parcel &lot;
  unsigned station;
  Ground ground;
  double area;
};
struct Surveyed {
  std::vector<Station> stations;
  std::vector<ServiceLine> services;
  unsigned center{}, high{}, low{};
};

double area(const Polygon &points) {
  double sum = 0;
  for (unsigned i = 0; i < points.size(); ++i) {
    auto a = points[i], b = points[(i + 1) % points.size()];
    sum += a.x * b.y - a.y * b.x;
  }
  return std::abs(sum) * .5;
}

Surveyed trace(const Graph &g, std::span<const Parcel> parcels,
               std::span<const Building> buildings, const Survey &survey) {
  Surveyed t;
  auto add = [&](Id id, Point p) {
    unsigned i = t.stations.size();
    t.stations.push_back({id, p, survey(p), {}});
    auto &s = t.stations;
    if (glm::length(p) < glm::length(s[t.center].p))
      t.center = i;
    if (s[i].ground.height > s[t.high].ground.height)
      t.high = i;
    if (s[i].ground.height < s[t.low].ground.height)
      t.low = i;
    return i;
  };
  for (auto &n : g.nodes)
    add(n.id, n.p);
  std::vector<std::vector<unsigned>> routes;
  for (auto &e : g.edges) {
    if (e.line.size() < 2 || e.a >= g.nodes.size() || e.b >= g.nodes.size())
      throw std::invalid_argument("invalid utility route");
    auto &path = routes.emplace_back();
    path.push_back(e.a);
    for (unsigned j = 1; j < e.line.size(); ++j) {
      auto a = e.line[j - 1], b = e.line[j];
      unsigned count =
          std::max(1u, unsigned(std::ceil(glm::distance(a, b) / 6.)));
      for (unsigned k = 1; k <= count; ++k) {
        unsigned u = path.back();
        unsigned v = j + 1 == e.line.size() && k == count
                         ? e.b
                         : add(derive(e.id, 300, path.size()),
                               glm::mix(a, b, double(k) / count));
        t.stations[u].neighbors.push_back(v);
        t.stations[v].neighbors.push_back(u);
        path.push_back(v);
      }
    }
  }
  std::map<Id, const Parcel *> index;
  for (auto &p : parcels)
    index.emplace(p.id, &p);
  std::map<Id, const Building *> order;
  for (auto &b : buildings)
    if (!order.emplace(b.id, &b).second)
      throw std::invalid_argument("duplicate building");
  for (auto &[id, building] : order) {
    auto &b = *building;
    const Parcel &p = *index.at(b.parcel);
    auto &path = routes.at(p.edge);
    auto i = *std::ranges::min_element(path, {}, [&](unsigned j) {
      return glm::distance(t.stations[j].p, p.access);
    });
    double roof = area(b.footprint);
    if (!(roof > 0 && b.floors))
      throw std::invalid_argument("invalid utility consumer");
    t.services.push_back({b, p, i, survey(p.access), roof});
  }

  return t;
}

// The same surveyed corridors support separate depths and pipe/cable sizes.
struct Spec {
  double depth, radius, plant, main, lateral;
  Space kind;
};
constexpr Spec specs[] = {{1.58, .106, 24, 14, 2, Space::Pipeline},
                          {2.6, .16, 180, 70, 12, Space::Sewer},
                          {.65, .044, 700, 270, 80, Space::CableDuct},
                          {1., .04, 3200, 1400, 250, Space::CableDuct}};

double load(Utility kind, const ServiceLine &s, double rain, double supplied) {
  double floorArea = s.area * s.house.floors;
  bool factory = s.house.use == Use::Factory;
  switch (kind) {
  case Utility::Water:
    return floorArea * (factory ? .0014 : .00055);
  case Utility::Drain: {
    double runoff = std::clamp(.23 + .42 * s.ground.flood +
                                   1.6 * s.ground.slope - .12 * s.ground.soil,
                               .1, .95);
    return .85 * supplied +
           rain * .001 *
               (s.area * .96 + std::max(0., s.lot.area - s.area) * runoff);
  }
  case Utility::Power:
    return floorArea * (factory ? .10 : .025);
  case Utility::Data:
    return 4. + floorArea * .11;
  }
  throw std::invalid_argument("unknown utility");
}

void distribute(const Layout &layout, const Surveyed &t, Utilities &out,
                unsigned k) {
  auto &net = out.networks[k];
  auto &points = net.nodes;
  const Spec spec = specs[k];
  auto kind = net.kind = Utility(k);
  bool drain = kind == Utility::Drain;
  auto &stations = t.stations;
  unsigned root = drain ? t.low : kind == Utility::Water ? t.high : t.center;
  for (auto &s : stations) {
    Facility f = Facility::Junction;
    if (kind == Utility::Power && s.neighbors.size() >= 3)
      f = Facility::Transformer;
    points.push_back(
        {derive(s.id, 310 + k), s.p, s.ground.height - spec.depth, f});
  }
  auto connect = [&](unsigned i, unsigned j, double cap, bool lateral = false) {
    auto &a = points[i], &b = points[j];
    Id id = derive(a.id, 320 + k, b.id);
    net.links.push_back({id, i, j, cap, 0});
    if (glm::distance(a.p, b.p) > 1e-6) {
      Space space = spec.kind;
      // A dedicated enclosure replaces, rather than overlaps, a trunk segment.
      if (!lateral && kind == Utility::Power)
        space = Space::Corridor;
      if (!lateral && drain && layout.rings >= 3)
        space = Space::Tunnel;
      out.underground.push_back({derive(id, 330), space, D(a.p, a.elevation),
                                 D(b.p, b.elevation), spec.radius});
    }
    return unsigned(net.links.size() - 1);
  };
  auto plant = [&](Facility f) {
    unsigned i = points.size();
    auto &s = stations[root];
    points.push_back({derive(layout.id, 340 + k, unsigned(f)), s.p,
                      s.ground.height - spec.depth, f});
    return i;
  };
  // Resolve shortest distances once. The flat-drain tie breaker always
  // decreases distance, preventing cycles on exactly level ground.
  using Entry = std::pair<double, unsigned>;
  std::priority_queue<Entry, std::vector<Entry>, std::greater<>> q;
  std::vector<double> dist(stations.size(),
                           std::numeric_limits<double>::infinity());
  std::vector<unsigned> parent(stations.size(), none);
  dist[root] = 0;
  q.emplace(0, root);
  while (!q.empty()) {
    auto [cost, i] = q.top();
    q.pop();
    if (cost > dist[i])
      continue;
    for (unsigned j : stations[i].neighbors) {
      double next = cost + glm::distance(points[i].p, points[j].p);
      if (next < dist[j]) {
        parent[j] = i;
        dist[j] = next;
        q.emplace(next, j);
      }
    }
  }
  std::vector<unsigned> trunk(points.size(), none);
  std::vector<double> remaining(points.size());
  double scale = layout.rings;
  if (!drain) {
    unsigned source = plant(Facility::Source);
    net.capacity = spec.plant * scale;
    unsigned previous = source;
    auto stage = [&](Facility f) {
      unsigned i = plant(f);
      trunk.push_back(connect(previous, i, net.capacity));
      previous = i;
    };
    trunk.push_back(none);
    if (kind == Utility::Water) {
      stage(Facility::Reservoir);
      points.back().storage = net.capacity * 3.;
      stage(Facility::Pump);
    }
    if (kind == Utility::Power)
      stage(Facility::Substation);
    if (kind == Utility::Data)
      stage(Facility::Hub);
    trunk[root] = connect(previous, root, net.capacity);
  }
  for (unsigned i = 0; i < stations.size(); ++i) {
    if (!drain) {
      if (parent[i] != none)
        trunk[i] = connect(parent[i], i, spec.main * scale);
      continue;
    }
    unsigned down = none;
    double best = 0;
    for (auto j : stations[i].neighbors) {
      double length = glm::distance(points[i].p, points[j].p);
      if (length == 0)
        continue;
      double grade = (points[i].elevation - points[j].elevation) / length;
      if (grade > best || (down == none && grade == 0 && dist[j] < dist[i])) {
        down = j;
        best = grade;
      }
    }
    if (down != none)
      trunk[i] = connect(i, down, spec.main * scale);
    else {
      points[i].facility = i == root ? Facility::Outfall : Facility::Storage;
      remaining[i] = i == root ? spec.plant * scale : 9.;
      net.capacity += remaining[i];
    }
  }
  std::vector<unsigned> route;
  unsigned service = 0;
  for (auto &s : t.services) {
    unsigned i = s.station;
    unsigned consumer = points.size();
    double demand = load(kind, s, layout.rainfall,
                         drain ? out.networks[0]
                                     .nodes[out.networks[0].nodes.size() -
                                            t.services.size() + service]
                                     .served
                               : 0.);
    ++service;
    double z = s.ground.height - spec.depth;
    // Service inlets may be shallower than the sewer, but never rise to reach
    // it.
    if (drain)
      z = std::max(z, points[i].elevation);
    points.push_back({derive(s.house.id, 350 + k), s.lot.access, z,
                      Facility::Consumer, s.house.id, demand});
    net.demand += demand;
    route.clear();
    route.push_back(drain ? connect(consumer, i, spec.lateral, true)
                          : connect(i, consumer, spec.lateral, true));
    double length = dist[i] + glm::distance(points[i].p, s.lot.access);
    double limit = demand;
    if (!drain && !std::isfinite(length))
      limit = 0;
    if (kind == Utility::Data && length > 900.)
      limit = 0;
    if (kind == Utility::Water) {
      double head =
          32. + points[root].elevation - z - .026 * length - s.house.height;
      limit *= std::clamp(head / 9., 0., 1.);
    }
    while (trunk[i] != none) {
      unsigned edge = trunk[i];
      route.push_back(edge);
      i = drain ? net.links[edge].to : net.links[edge].from;
    }
    if (drain)
      limit = std::min(limit, remaining[i]);
    for (auto e : route)
      limit = std::min(limit, net.links[e].capacity - net.links[e].flow);
    limit = std::max(0., limit);
    for (auto e : route)
      net.links[e].flow += limit;
    if (drain) {
      remaining[i] -= limit;
      if (points[i].facility == Facility::Storage)
        points[i].storage += limit;
    }
    points.back().served = limit;
    net.served += limit;
  }
}

// Broad phase is deliberately conservative. A basement reserves the whole
// box plus a working margin and cannot displace an earlier buried run.
struct Clearance {
  std::map<std::pair<int, int>, std::vector<size_t>> bins;
  static int bin(double x) { return int(std::floor(x / 16.)); }
  template <class F> void visit(D a, D b, F func) {
    for (int y = bin(a.y); y <= bin(b.y); ++y)
      for (int x = bin(a.x); x <= bin(b.x); ++x)
        func(bins[{x, y}]);
  }
  void add(const std::vector<Excavation> &runs, size_t i) {
    auto &e = runs[i];
    visit(glm::min(e.a, e.b) - e.radius, glm::max(e.a, e.b) + e.radius,
          [&](auto &ids) { ids.push_back(i); });
  }
  bool clear(const std::vector<Excavation> &runs, D a, D b) {
    bool ok = true;
    visit(a, b, [&](auto &ids) {
      for (auto i : ids) {
        auto &e = runs[i];
        if (glm::all(glm::greaterThanEqual(glm::max(e.a, e.b) + e.radius, a)) &&
            glm::all(glm::lessThanEqual(glm::min(e.a, e.b) - e.radius, b)))
          ok = false;
      }
    });
    return ok;
  }
};

void rooms(Utilities &out, Clearance &space, const ServiceLine &s,
           const Survey &survey) {
  const auto &b = s.house;
  Interior home{b.id, {}, {}};
  for (unsigned i = 0; i < b.floors; ++i) {
    auto room = env::room(s.area * 2.8);
    room.glazing = .045 * s.area;
    room.conductance = s.area * 1.3;
    room.leakage = s.area * .00004;
    home.rooms.push_back(room);
    if (i)
      home.doors.push_back({i - 1, i, .035});
  }
  Point center{};
  for (auto p : b.footprint)
    center += p;
  center /= double(b.footprint.size());
  double radius = 4.;
  for (size_t i = 0; i < b.footprint.size(); ++i) {
    Point u = b.footprint[i], v = b.footprint[(i + 1) % b.footprint.size()];
    auto edge = glm::normalize(v - u);
    radius = std::min(radius,
                      std::abs(glm::dot(center - u, Point(-edge.y, edge.x))));
  }
  double half = (radius - .4) / std::sqrt(2.);
  D a(center - half, b.base - 3.2), z(center + half, b.base - .45);
  bool safe = half > 1.2 && b.foundation < 2.8;
  for (double x : {-half, 0., half})
    for (double y : {-half, 0., half}) {
      auto g = survey(center + Point(x, y));
      safe = safe && g.groundwater > g.height - a.z + .3 && g.stability > .5 &&
             g.slope < .12 && g.flood < .35 && g.rock < .75 && g.soil > .12 &&
             g.height >= z.z;
    }
  if (safe && space.clear(out.underground, a - .35, z + .35)) {
    out.underground.push_back({derive(b.id, 360), Space::Basement, a, z, 0});
    space.add(out.underground, out.underground.size() - 1);
    home.doors.push_back({0, home.rooms.size(), .015});
    home.rooms.push_back(env::room(4 * half * half * (z.z - a.z)));
  } else
    out.rejected.push_back(b.id);
  out.interiors.push_back(std::move(home));
}
} // namespace

const Provider *Utilities::nearby(Service type, Point p) const {
  const Provider *best = nullptr;
  double distance = std::numeric_limits<double>::infinity();
  for (auto &provider : services) {
    double d = glm::distance(provider.center, p);
    if (provider.service == type && d <= provider.radius && d < distance) {
      best = &provider;
      distance = d;
    }
  }
  return best;
}

Utilities infrastructure(const Layout &layout, const Graph &g,
                         std::span<const Parcel> lots,
                         std::span<const Building> homes,
                         const Survey &survey) {
  if (!(layout.rainfall >= 0 && layout.rainfall <= 1e5) || layout.rings == 0)
    throw std::invalid_argument("invalid service design");
  auto t = trace(g, lots, homes, survey);
  Utilities out;
  if (t.stations.empty())
    return out;
  for (unsigned k = 0; k < 4; ++k)
    distribute(layout, t, out, k);
  Clearance space;
  for (size_t i = 0; i < out.underground.size(); ++i)
    space.add(out.underground, i);
  for (auto &s : t.services) {
    rooms(out, space, s, survey);
    if (s.house.use == Use::Civic) {
      for (Service kind : {Service::Emergency, Service::Medical, Service::Fire,
                           Service::School}) {
        constexpr double reach[] = {550., 380., 440., 320.};
        out.services.push_back({derive(s.house.id, 370, unsigned(kind)), kind,
                                s.house.entrance, reach[unsigned(kind)]});
      }
    }
  }
  std::map<Id, Point> gardens;
  for (auto &p : lots)
    if (p.form == Form::Park)
      gardens.emplace(p.id, p.access);
  // Keep the planned public catchment for settlements without a separate
  // garden parcel. In a developed district use actual street entrances.
  if (gardens.empty())
    for (auto &d : layout.districts)
      if (d.zone == Zone::Public)
        gardens.emplace(d.id, d.center);
  for (auto [id, center] : gardens)
    out.services.push_back({derive(id, 371), Service::Park, center, 180.});
  return out;
}
} // namespace omg::city
