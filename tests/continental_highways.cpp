#include "engine/planet/coordinates.hpp"
#include "engine/settlement/access.hpp"
#include "engine/settlement/continental_highway.hpp"
#include "engine/settlement/regional_stream.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <gtest/gtest.h>
#include <iostream>
#include <numeric>
#include <set>

namespace omg::city {
namespace {
using D = glm::dvec3;
struct Components {
  std::vector<unsigned> parent;
  explicit Components(size_t n) : parent(n) {
    std::iota(parent.begin(), parent.end(), 0);
  }
  unsigned root(unsigned a) {
    while (parent[a] != a) {
      parent[a] = parent[parent[a]];
      a = parent[a];
    }
    return a;
  }
  void join(unsigned a, unsigned b) { parent[root(a)] = root(b); }
};

// Hash value bits only. GLM padding, vector capacity and pointer values are
// unrelated to the saved engineering record.
Id digest(const ContinentalNetwork &roads) {
  Id sum = 0;
  auto add = [&](Id n) { sum = (sum ^ n) * 1099511628211ull; };
  auto real = [&](double x) { add(std::bit_cast<Id>(x)); };
  for (auto &town : roads.towns) {
    add(town.id);
    add(town.continent);
    add(town.major);
  }
  for (auto &r : roads.routes) {
    auto &e = r.edge;
    add(e.id);
    add(e.a);
    add(e.b);
    add(unsigned(e.road));
    add(r.reliefLink);
    real(e.meters);
    real(e.cost);
    add(e.bridges);
    add(e.tunnels);
    for (auto &n : r.nodes) {
      for (auto v : {n.position, n.up, n.tangent}) {
        real(v.x);
        real(v.y);
        real(v.z);
      }
      real(n.grade);
      real(n.distance);
      real(n.halfWidth);
      real(n.terrain);
      add(unsigned(n.incoming));
    }
    for (auto &s : r.structures) {
      add(s.id);
      add(unsigned(s.kind));
      add(s.first);
      add(s.last);
      real(s.meters);
      real(s.grade);
      real(s.cover);
      real(s.clearance);
      real(s.span);
      add(s.spans);
      add(s.drains);
      add(s.fans);
      for (auto k : s.exits)
        add(k);
    }
  }
  return sum;
}

void audit(Id seed) {
  auto plan = planSettlements({.world = {.seed = seed}});
  planHighways(plan);
  auto &network = plan.transport.highways;
  auto &w = plan.config.world;
  auto &towns = network->towns;
  ASSERT_EQ(towns.size(), plan.places.size());
  std::map<Id, unsigned> groups;
  std::map<Id, const Place *> places;
  for (auto &p : plan.places)
    places.emplace(p.id, &p);
  std::map<Id, Id> surveyed;
  for (auto &center : plan.centers) {
    const auto &p = *places.at(center.id);
    ASSERT_EQ(p.parent, 0u);
    auto t = std::ranges::lower_bound(towns, p.id, {}, &HighwayTown::id);
    ASSERT_NE(t, towns.end());
    ASSERT_EQ(t->id, center.id);
    const auto mass = plan.survey[p.region].landmass;
    if (mass)
      ASSERT_EQ(surveyed.try_emplace(mass, t->continent).first->second,
                t->continent);
  }
  for (auto &t : towns) {
    const auto &p = *places.at(t.id);
    ASSERT_EQ(t.up, p.up);
    ASSERT_EQ(t.major, !p.parent || p.type <= SettlementType::SmallCity);
    ++groups[t.continent];
  }
  Components all(towns.size()), backbone(towns.size());
  std::set<Id> ids;
  std::array<unsigned, 3> byClass{};
  std::array<double, 3> lengths{};
  std::array<unsigned, 5> kinds{};
  unsigned seams = 0, loops = 0;
  double grade = 0., error = 0.;
  for (auto &r : network->routes) {
    const auto &e = r.edge;
    SCOPED_TRACE(e.id);
    ASSERT_TRUE(ids.insert(e.id).second);
    ASSERT_LT(e.a, e.b);
    ASSERT_EQ(towns.at(e.a).continent, towns.at(e.b).continent);
    ++byClass.at(unsigned(e.road));
    lengths.at(unsigned(e.road)) += e.meters;
    loops += r.reliefLink;
    all.join(e.a, e.b);
    if (e.road == Road::Highway)
      backbone.join(e.a, e.b);
    ASSERT_TRUE(std::isfinite(e.cost) && e.cost >= e.meters);
    ASSERT_GE(r.nodes.size(), 2u);
    ASSERT_LT(glm::distance(r.nodes.front().up, towns[e.a].up) * w.radius,
              .001);
    ASSERT_LT(glm::distance(r.nodes.back().up, towns[e.b].up) * w.radius, .001);
    ASSERT_DOUBLE_EQ(r.nodes.back().distance, e.meters);
    const auto origin = planet::Tangent::at(towns[e.b].up * 1.e7);
    unsigned tunnels = 0;
    for (auto &s : r.structures) {
      ++kinds.at(unsigned(s.kind));
      ASSERT_LT(s.first, s.last);
      ASSERT_DOUBLE_EQ(s.meters, r.nodes.at(s.last).distance -
                                     r.nodes.at(s.first).distance);
      if (s.kind == Crossing::Tunnel) {
        ++tunnels;
        ASSERT_GE(s.cover, 8.);
        ASSERT_GE(s.clearance, 5.);
        ASSERT_EQ(s.exits.front(), s.first);
        ASSERT_EQ(s.exits.back(), s.last);
        for (size_t k = 1; k < s.exits.size(); ++k)
          ASSERT_LE(r.nodes[s.exits[k]].distance -
                        r.nodes[s.exits[k - 1]].distance,
                    250.);
      } else {
        ASSERT_GT(s.spans, 0u);
        ASSERT_NEAR(s.span * s.spans, s.meters, 1.e-7);
      }
      for (unsigned k = s.first + 1; k <= s.last; ++k)
        ASSERT_EQ(r.nodes[k].incoming, s.kind);
    }
    ASSERT_EQ(tunnels, e.tunnels);
    ASSERT_EQ(r.structures.size() - tunnels, e.bridges);
    unsigned face = planet::locate(r.nodes.front().up, 0).face;
    for (unsigned i = 0; i < r.nodes.size(); ++i) {
      const auto &b = r.nodes[i];
      if (!(std::abs(glm::length(b.tangent) - 1.) < 1.e-9 &&
            std::abs(glm::length(b.up) - 1.) < 1.e-9 && b.halfWidth > 0))
        FAIL() << "invalid basis at " << i;
      const auto here = planet::locate(b.up, 0).face;
      if (i % 256 == 0 || here != face) {
        auto surface = planet::sample(w, b.up);
        ASSERT_LT(surface.water, .5f);
        ASSERT_NEAR(surface.height, b.terrain, 1.e-5);
        error = std::max(
            error,
            glm::distance(origin.planet(origin.local(b.position)), b.position));
      }
      seams += here != face;
      face = here;
      if (!i)
        continue;
      const auto &a = r.nodes[i - 1];
      double dx = planet::arcDistance(a.up, b.up, w.radius);
      double g = (glm::length(b.position) - glm::length(a.position)) / dx;
      if (!(dx > 0 && dx < 600 && b.distance > a.distance &&
            std::abs(g - b.grade) < 1.e-6 &&
            glm::dot(a.tangent, b.tangent) > .9 && std::abs(g) <= .0700001))
        FAIL() << "station " << i << " ds=" << dx << " grade=" << g
               << " dot=" << glm::dot(a.tangent, b.tangent);
      if (i > 1) {
        const D u = a.up - r.nodes[i - 2].up, v = b.up - a.up;
        const auto minimum = e.road == Road::Highway    ? 125.
                             : e.road == Road::Arterial ? 65.
                                                        : 40.;
        if (2. * minimum * glm::length(glm::cross(u, v)) >
            w.radius * glm::length(u) * glm::length(v) * glm::length(u + v))
          FAIL() << "bend radius at " << i;
      }
      grade = std::max(grade, std::abs(g));
      const auto ground = planet::roadSample(w, b.up);
      if (ground.channel() &&
          glm::length(b.position) - w.radius - b.terrain < channelHeadroom + girderDepth - 1.e-6)
        FAIL() << "channel headroom at " << i;
      if (ground.ocean() ||
          planet::roadSample(w, glm::normalize(a.up + b.up)).ocean())
        FAIL() << "wet alignment at station " << i;
    }
  }
  unsigned long long pairs = 0;
  for (unsigned i = 0; i < towns.size(); ++i) {
    const auto &t = towns[i];
    if (groups.at(t.continent) > 1)
      ASSERT_FALSE(network->connections(t.id).empty());
    for (unsigned j = 0; j < i; ++j)
      if (towns[j].continent == t.continent) {
        ++pairs;
        if (all.root(i) != all.root(j) ||
            (t.major && towns[j].major && backbone.root(i) != backbone.root(j)))
          FAIL() << "disconnected towns " << t.id << " and " << towns[j].id;
      }
  }
  auto access = buildAccess(plan);
  std::map<Id, double> meters;
  for (auto &link : access.links)
    meters[link.corridor] += link.meters;
  for (auto &r : network->routes)
    ASSERT_NEAR(meters.at(r.edge.id), r.edge.meters, .001);
  auto &sample = network->routes.front().edge;
  auto trip = access.route(towns[sample.a].id, towns[sample.b].id);
  ASSERT_TRUE(std::isfinite(trip.seconds));
  ASSERT_FALSE(trip.edges.empty());
  ASSERT_GT(loops, 0u);
  ASSERT_GT(seams, 0u);
  ASSERT_LT(error, .001);
  auto &pages = network->pages;
  std::vector<std::pair<D, std::vector<unsigned>>> probes;
  using Clock = std::chrono::steady_clock;
  double us = 0;
  for (unsigned i = 0; i < pages.size(); ++i) {
    auto p = network->stations(i);
    if (pages[i].first && &p.front() != &network->stations(i - 1).back())
      FAIL() << "page seam " << i;
    if (i % 113)
      continue;
    const D where = p[p.size() / 2].position;
    const auto start = Clock::now();
    auto hit = network->query(where, 2500.);
    us +=
        std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    ASSERT_TRUE(std::ranges::binary_search(hit, i));
    probes.emplace_back(where, std::move(hit));
  }
  std::ranges::reverse(probes);
  for (auto &[p, hits] : probes)
    ASSERT_EQ(network->query(p, 2500.), hits);
  const Id hash = digest(*network);
  std::cout << "seed=" << seed << " towns=" << towns.size()
            << " components=" << groups.size() << " sizes=";
  for (auto [id, count] : groups)
    std::cout << count << ",";
  std::cout << " pairs=" << pairs << " loops=" << loops << " seams=" << seams;
  for (unsigned k = 0; k < 3; ++k)
    std::cout << " class" << k << "=" << byClass[k] << "/" << lengths[k] * .001
              << "km";
  std::cout << " river=" << kinds[1] << " valley=" << kinds[2]
            << " viaduct=" << kinds[3] << " tunnels=" << kinds[4]
            << " grade=" << grade << " error_m=" << error
            << " pages=" << pages.size() << " query_us=" << us / probes.size()
            << " routing_ms=" << plan.ms.routing
            << " structures_ms=" << plan.ms.structures << " digest=" << hash
            << std::endl;
  {
    TaskSystem workers(2);
    ResourceManager catalog(workers);
    RegionalStream stream(catalog, std::make_shared<const GlobalPlan>(plan));
    const auto &anchor = *places.at(towns[sample.a].id);
    stream.request(anchor.region, RegionalStream::regionalMeters);
    auto regional = stream.wait();
    ASSERT_TRUE(regional.page->corridors.empty());
    std::set<Id> owners;
    for (auto i : regional.page->highwayRoutes)
      owners.insert(network->routes.at(i).edge.id);
    ASSERT_TRUE(owners.contains(sample.id));
    for (auto &link : regional.page->access.links)
      ASSERT_TRUE(owners.contains(link.corridor));
  }
  network.reset();
  std::ranges::reverse(plan.places);
  planHighways(plan, 1);
  EXPECT_EQ(hash, digest(*plan.transport.highways));
}
TEST(ContinentalHighways, DefaultPlanet) { audit(74821); }
TEST(ContinentalHighways, SecondPlanet) { audit(74822); }
TEST(ContinentalHighways, EmptyAndInvalidQueriesAreDistinct) {
  GlobalPlan p;
  planHighways(p, 1);
  const auto &n = *p.transport.highways;
  EXPECT_TRUE(n.query({0, 0, 1.e7}, 500.).empty());
  EXPECT_THROW(n.query({0, 0, 1.e7}, -1.), std::invalid_argument);
  EXPECT_THROW(n.connections(123), std::out_of_range);
  ContinentalRoute r;
  r.edge.road = Road::Highway;
  r.path = {{0, 0, 1}, {0, 0, 1}};
  EXPECT_THROW(engineerHighway(p.config.world, r), std::invalid_argument);
}
} // namespace
} // namespace omg::city
