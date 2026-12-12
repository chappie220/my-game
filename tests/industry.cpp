#include "engine/settlement/industry.hpp"
#include <algorithm>
#include <gtest/gtest.h>
namespace omg::city {
namespace {
Polygon box(double x, double y, double w, double h) {
  return {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
}
struct Works {
  Graph graph;
  std::vector<LocalZone> zones;
  std::vector<Parcel> lots;
  std::vector<Building> buildings;
  Utilities networks;
  Works() {
    graph.nodes = {{11, {0, 0}}, {12, {60, 0}}, {13, {80, 0}}};
    graph.edges = {{20, 0, 1, Road::Collector, 10., .10, {{0, 0}, {60, 0}}},
                   {21, 1, 2, Road::Arterial, 16., .08, {{60, 0}, {80, 0}}}};
    zones = {{31, 41, 0, Land::Industrial, "", box(0, 5, 60, 26), 1560,
              "light industry"},
             {32, 42, 0, Land::Urban, "", box(0, 61, 60, 26), 1560, "housing"}};
    for (unsigned i = 0; i < 2; ++i) {
      auto &p = lots.emplace_back();
      double x = 15. + 30 * i;
      p.id = 51 + i;
      p.block = 41;
      p.zone = Zone::Industrial;
      p.boundary = box(x - 15, 5, 30, 26);
      p.frontage = 30;
      p.area = 780;
      p.access = {x, 5};
      auto &b = buildings.emplace_back();
      b.id = 61 + i;
      b.parcel = p.id;
      b.apron = 6;
      b.use = Use::Factory;
      b.footprint = box(x - 9, 11, 18, 18);
      b.floors = 1;
      b.base = 100;
      b.entrance = {x, 11};
      b.height = 7;
      b.serviceBay = box(x + 2, 5.5, 7, 3);
    }
    networks = infrastructure(Layout{}, graph, lots, buildings, [](Point p) {
      Ground g;
      g.height = 100. - p.x * .01;
      return g;
    });
  }
  std::vector<Plant> run(Point wind = {}) const {
    return commission(graph, zones, lots, buildings, networks, wind);
  }
};
TEST(Industry, RealMetersAndStableIndustrialIdentity) {
  Works w;
  auto p = w.run();
  ASSERT_EQ(p.size(), 2u);
  EXPECT_NE(p.front().treatment, p.back().treatment);
  for (auto &a : p) {
    EXPECT_TRUE(a.operational) << a.reason;
    EXPECT_EQ(a.zone, 31u);
    EXPECT_EQ(a.freight, 20u);
    EXPECT_EQ(a.loading.size(), 4u);
    EXPECT_GT(a.drain.demand, a.wastewater);
    EXPECT_NEAR(a.treated, .85 * a.water.served, 1.e-9);
    EXPECT_GT(a.power.served, 0.);
    EXPECT_DOUBLE_EQ(a.buffer, 30.);
    EXPECT_NEAR(a.captured + a.residual, .3 * a.treated, 1.e-9);
    EXPECT_GT(a.captured, a.residual);
    EXPECT_GT(a.residual, 0.);
  }
  std::ranges::reverse(w.zones);
  std::ranges::reverse(w.lots);
  std::ranges::reverse(w.buildings);
  for (auto &n : w.networks.networks)
    std::ranges::reverse(n.nodes);
  auto q = w.run();
  for (unsigned i = 0; i < 2; ++i) {
    EXPECT_EQ(q[i].id, p[i].id);
    EXPECT_EQ(q[i].treatment, p[i].treatment);
    EXPECT_EQ(q[i].water.terminal, p[i].water.terminal);
    EXPECT_EQ(q[i].treated, p[i].treated);
  }
  w.buildings.push_back(w.buildings.front());
  EXPECT_THROW(w.run(), std::invalid_argument);
}
TEST(Industry, DisconnectedFreightBlockedLoadingAndExposedHousing) {
  Works w;
  for (auto &p : w.run({0, 1})) {
    EXPECT_FALSE(p.operational);
    EXPECT_FALSE(p.separated);
  }
  w.zones[0].subtype = "heavy industry";
  for (auto &p : w.run())
    EXPECT_EQ(p.reason, "insufficient separation");
  w.zones[0].subtype = "light industry";
  w.graph.edges.back().road = Road::Path;
  for (auto &p : w.run())
    EXPECT_EQ(p.reason, "no freight route");
  w.graph.edges.back().road = Road::Arterial;
  w.buildings[0].serviceBay = box(11, 12, 7, 3);
  w.buildings[1].serviceBay = box(80, 5, 7, 3);
  for (auto &p : w.run())
    EXPECT_EQ(p.reason, "missing loading bay");
}
TEST(Industry, WaterAndProcessPowerLimitsVetoCommissioning) {
  Works w;
  for (auto &n : w.networks.networks[0].nodes)
    if (n.facility == Facility::Consumer)
      n.served /= 2.;
  for (auto &p : w.run()) {
    EXPECT_EQ(p.reason, "water shortage");
    EXPECT_GT(p.water.shortage(), 0.);
    EXPECT_EQ(p.residual, 0.);
  }
  Works smallTransformer;
  for (auto &n : smallTransformer.networks.networks[2].nodes)
    if (n.facility == Facility::Consumer)
      n.served = n.demand = 1.;
  for (auto &p : smallTransformer.run()) {
    EXPECT_EQ(p.reason, "pretreatment shortage");
    EXPECT_DOUBLE_EQ(p.capacity, .025);
    EXPECT_EQ(p.captured, 0.);
    EXPECT_EQ(p.residual, 0.);
  }
}
TEST(Industry, ScarceStormCapacityDoesNotDischargeUntreatedWater) {
  Works w;
  for (auto &n : w.networks.networks[1].nodes)
    if (n.facility == Facility::Consumer)
      n.served = .1;
  for (auto &p : w.run()) {
    EXPECT_GT(p.drain.shortage(), 0.);
    EXPECT_EQ(p.reason, "drainage shortage");
    EXPECT_DOUBLE_EQ(p.treated, 0.);
    EXPECT_GT(p.wastewater, 0.);
  }
  w.networks.networks[2].nodes.clear();
  for (auto &p : w.run()) {
    EXPECT_FALSE(p.operational);
    EXPECT_EQ(p.reason, "power shortage");
    EXPECT_EQ(p.power.terminal, 0u);
  }
}
} // namespace
} // namespace omg::city
