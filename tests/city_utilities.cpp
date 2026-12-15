#include "engine/settlement/utilities.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>
namespace omg::city {
namespace {
struct Sample {
  Layout l;
  Graph g;
  std::vector<Parcel> lots;
  std::vector<Building> houses;
  Sample() {
    l.districts.push_back({4, Zone::Public, {20, 12}, 40});
    g.nodes = {{11, {0, 0}}, {12, {60, 0}}};
    g.edges.push_back({21, 0, 1, Road::Local, 8, .1, {{0, 0}, {60, 0}}});
    for (unsigned i = 0; i < 3; ++i) {
      double x = i * 18 + 10;
      Parcel p{};
      p.id = i + 100;
      p.access = {x, 5};
      p.area = 360;
      lots.push_back(p);
      Building b{};
      b.id = i + 81;
      b.parcel = p.id;
      b.entrance = {x, 8};
      b.use = i == 0 ? Use::Civic : Use::House;
      b.floors = 2;
      b.height = 7;
      b.base = 100 - x * .02 + .14;
      b.foundation = .7;
      b.footprint = {{x - 5, 8}, {x + 5, 8}, {x + 5, 18}, {x - 5, 18}};
      houses.push_back(b);
    }
  }
  Utilities run(double groundwater = 6) {
    return infrastructure(l, g, lots, houses, [=](Point p) {
      Ground s;
      s.height = 100 - p.x * .02;
      s.groundwater = groundwater;
      return s;
    });
  }
};
TEST(CityUtilities, BalanceRoutingAndServices) {
  Sample v;
  auto result = v.run();
  std::set<Id> ids;
  for (auto &net : result.networks) {
    EXPECT_GT(net.served, 0);
    EXPECT_NEAR(net.served, net.demand, 1e-9);
    std::vector<double> balance(net.nodes.size());
    for (auto &edge : net.links) {
      EXPECT_TRUE(ids.insert(edge.id).second);
      ASSERT_LT(edge.from, net.nodes.size());
      ASSERT_LT(edge.to, net.nodes.size());
      EXPECT_GE(edge.flow, 0);
      EXPECT_LE(edge.flow, edge.capacity);
      balance[edge.from] -= edge.flow;
      balance[edge.to] += edge.flow;
      if (net.kind == Utility::Drain) {
        EXPECT_GE(net.nodes[edge.from].elevation, net.nodes[edge.to].elevation);
      }
    }
    unsigned customers = 0;
    for (size_t i = 0; i < net.nodes.size(); ++i) {
      auto &n = net.nodes[i];
      EXPECT_TRUE(ids.insert(n.id).second);
      double expected = 0.;
      if (n.facility == Facility::Source)
        expected = -net.served;
      if (n.facility == Facility::Outfall)
        expected = net.served;
      if (n.facility == Facility::Consumer) {
        expected = n.served * (net.kind == Utility::Drain ? -1. : 1.);
        ++customers;
      }
      EXPECT_NEAR(balance[i], expected, 1e-9);
    }
    EXPECT_EQ(customers, 3u);
  }
  for (auto &e : result.underground)
    EXPECT_TRUE(ids.insert(e.id).second);
  for (auto type : {Service::Medical, Service::School, Service::Fire,
                    Service::Emergency, Service::Park}) {
    EXPECT_NE(result.nearby(type, {0, 0}), nullptr);
    EXPECT_EQ(result.nearby(type, {1200, 0}), nullptr);
  }
}
TEST(CityUtilities, PressureFloodAndReplay) {
  Sample v;
  auto base = v.run();
  v.houses.front().height = 100.;
  v.l.rainfall = 350;
  auto overloaded = v.run();
  EXPECT_LT(overloaded.networks[0].served, base.networks[0].served);
  EXPECT_LT(overloaded.networks[1].served, overloaded.networks[1].demand);
  std::reverse(v.houses.begin(), v.houses.end());
  auto reverse = v.run();
  for (size_t i = 0; i < 4; ++i) {
    auto &a = overloaded.networks[i], &b = reverse.networks[i];
    ASSERT_EQ(a.links.size(), b.links.size());
    for (size_t j = 0; j < a.links.size(); ++j) {
      EXPECT_EQ(a.links[j].id, b.links[j].id);
      EXPECT_EQ(a.links[j].flow, b.links[j].flow);
    }
  }
}
TEST(CityUtilities, IndoorBoundaryAndClearance) {
  Sample v;
  auto dry = v.run();
  ASSERT_TRUE(dry.rejected.empty());
  EXPECT_EQ(v.run(2).rejected.size(), 3u);
  auto &home = dry.interiors.at(0);
  ASSERT_EQ(home.rooms.size(), 3u);
  home.rooms[0].occupants = 3;
  env::indoorStep(home.rooms, home.doors, {}, 1800.);
  EXPECT_GT(home.rooms[2].co2Ppm(), 420.);
  v.houses[1].footprint = v.houses.front().footprint;
  auto overlap = v.run();
  ASSERT_EQ(overlap.rejected.size(), 1u);
  EXPECT_EQ(overlap.rejected.front(), v.houses[1].id);
}
TEST(CityUtilities, SeparatedTrenches) {
  Sample v;
  auto result = v.run();
  auto &runs = result.underground;
  for (size_t i = 0; i < runs.size(); ++i) {
    for (size_t j = 0; j < i; ++j) {
      auto &a = runs[i], &b = runs[j];
      if (a.a == b.a || a.a == b.b || a.b == b.a || a.b == b.b)
        continue; // intentional junction
      auto hi = glm::min(glm::max(a.a, a.b) + a.radius,
                         glm::max(b.a, b.b) + b.radius);
      auto lo = glm::max(glm::min(a.a, a.b) - a.radius,
                         glm::min(b.a, b.b) - b.radius);
      EXPECT_TRUE(glm::any(glm::lessThan(hi, lo))) << i << " vs " << j;
    }
  }
}
TEST(CityUtilities, StorageAtLocalMinimum) {
  Sample v;
  auto result = infrastructure(v.l, v.g, v.lots, v.houses, [](Point p) {
    Ground s;
    s.height = p.x < 30 ? 100 + .02 * p.x : 101.2 - .03 * p.x;
    return s;
  });
  auto &net = result.networks[1];
  double stored = 0.;
  for (auto &n : net.nodes)
    if (n.facility == Facility::Storage) {
      EXPECT_LE(n.storage, 9.);
      stored += n.storage;
    }
  EXPECT_GT(stored, 0.);
  EXPECT_LT(stored, net.served);
}
} // namespace
} // namespace omg::city
