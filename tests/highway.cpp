#include "engine/settlement/highway.hpp"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <set>

namespace omg::city {
namespace {
constexpr Point start{-500, 0}, finish{500, 0};
Ground ridge(Point p) {
  Ground g;
  g.height = 80. + std::max(0., 100. - std::abs(p.x) * .28);
  g.slope = g.height > 80. ? .28 : 0.;
  return g;
}
TEST(Highway, TunnelHasNavigableStationsAndMatchingPages) {
  auto a = alignHighway(150, start, finish, ridge);
  auto b = alignHighway(150, start, finish, ridge);
  EXPECT_TRUE(a.failure.empty());
  EXPECT_LE(a.grade, .07 + 1e-10);
  ASSERT_EQ(a.structures.size(), 1u);
  auto &s = a.structures.front();
  EXPECT_EQ(s.kind, Crossing::Tunnel);
  EXPECT_GT(s.fans, 0u);
  EXPECT_GE(s.cover, 8.);
  EXPECT_GE(s.clearance, 5.);
  EXPECT_GT(s.drains, 0u);
  ASSERT_GT(s.exits.size(), 2u);
  EXPECT_LE(s.grade, .045 + 1e-10);
  EXPECT_EQ(a.cost, a.tunnelCost);
  EXPECT_LT(a.cost, a.surfaceCost);
  EXPECT_LT(a.cost, a.bridgeCost);
  ASSERT_EQ(b.structures.size(), 1u);
  EXPECT_EQ(s.id, b.structures.front().id);
  std::set<Id> ids{s.id};
  ASSERT_EQ(a.nodes.size(), b.nodes.size());
  for (unsigned i = 0; i < a.nodes.size(); ++i) {
    auto &n = a.nodes[i];
    EXPECT_TRUE(ids.insert(n.id).second);
    EXPECT_EQ(n.id, b.nodes[i].id);
    EXPECT_EQ(n.position, b.nodes[i].position);
    EXPECT_EQ(a.at(n.distance), n.position);
    if (i > 0) {
      auto &prev = a.nodes[i - 1];
      EXPECT_LT(prev.distance, n.distance);
      EXPECT_LT(glm::length(a.at(.5 * (prev.distance + n.distance)) -
                            (prev.position + n.position) * .5),
                1e-7);
    }
  }
  for (unsigned j = 1; j < s.exits.size(); ++j)
    EXPECT_LE(a.nodes[s.exits[j]].distance - a.nodes[s.exits[j - 1]].distance,
              250.);
  auto p3 = a.page(3), p2 = a.page(2);
  ASSERT_FALSE(p3.empty());
  ASSERT_FALSE(p2.empty());
  EXPECT_EQ(p2.back().id, p3.front().id);
  EXPECT_EQ(p2.back().position, p3.front().position);
  EXPECT_TRUE(a.page(4).empty());
  EXPECT_THROW(a.page(0, 0), std::invalid_argument);
  EXPECT_THROW(a.at(-1), std::out_of_range);
  EXPECT_THROW(a.at(a.meters + 1), std::out_of_range);
}
TEST(Highway, GradeSeparatedRiverAndValley) {
  for (auto crossing : {Crossing::RiverBridge, Crossing::ValleyBridge}) {
    auto a = alignHighway(
        123, start, finish,
        [&](Point p) {
          Ground g;
          if (crossing == Crossing::RiverBridge)
            g.river = std::abs(p.x) < 60 ? 1. : 0.;
          else
            g.height = -std::max(0., 34. - std::abs(p.x) * .25);
          return g;
        },
        Road::Arterial);
    ASSERT_TRUE(a.failure.empty());
    EXPECT_EQ(a.cost, a.bridgeCost);
    ASSERT_EQ(a.structures.size(), 1u);
    auto &s = a.structures.front();
    EXPECT_EQ(s.kind, crossing);
    EXPECT_LE(s.grade, .1 + 1.e-10);
    EXPECT_GE(s.clearance, 4. - 1e-9);
    if (crossing == Crossing::RiverBridge) {
      for (auto &n : a.nodes)
        if (std::abs(n.position.x) < 60) {
          EXPECT_GE(n.position.z - n.terrain, 4. - 1e-9);
        }
    }
    EXPECT_LE(s.span, 150.);
    EXPECT_NEAR(s.meters, s.spans * s.span, 1e-6);
    EXPECT_GT(s.first, 0u);
    EXPECT_LT(s.last, a.nodes.size() - 1);
    EXPECT_EQ(a.nodes[s.first].position.z, a.nodes[s.first].terrain);
    EXPECT_EQ(a.nodes[s.last].position.z, a.nodes[s.last].terrain);
  }
}
TEST(Highway, FeasibleBypassBeatsTunnelAndCurvesAroundRidge) {
  auto a = alignHighway(14, start, finish, [](Point p) {
    return std::abs(p.y) < 75 ? ridge(p) : Ground{.height = 80};
  });
  ASSERT_TRUE(a.failure.empty());
  EXPECT_TRUE(a.structures.empty());
  EXPECT_TRUE(std::isfinite(a.tunnelCost));
  EXPECT_LT(a.surfaceCost, a.tunnelCost);
  ASSERT_FALSE(a.nodes.empty());
  EXPECT_EQ(Point(a.nodes.front().position), start);
  EXPECT_EQ(Point(a.nodes.back().position), finish);
  EXPECT_GT(std::abs(a.nodes[a.nodes.size() / 2].position.y), 75.);
}
TEST(Highway, UnsafeFoundationAndWaterOrSteepApproachAreRejected) {
  for (int i = 0; i < 4; ++i) {
    auto a = alignHighway(14, start, finish, [=](Point p) {
      auto g = ridge(p);
      if (i == 0)
        g.groundwater = .1;
      if (i == 1 && std::abs(p.x) < 50)
        g.stability = .1;
      if (i == 2)
        g.height = p.x * .2;
      if (i == 3)
        g.water = 1.;
      return g;
    });
    EXPECT_TRUE(a.nodes.empty());
    EXPECT_FALSE(a.failure.empty());
    EXPECT_TRUE(a.page(0).empty());
    EXPECT_THROW(a.at(0), std::out_of_range);
  }
  EXPECT_THROW(alignHighway(1, start, start, ridge), std::invalid_argument);
  EXPECT_THROW(alignHighway(1, start, finish, ridge, Road::Path),
               std::invalid_argument);
  EXPECT_THROW(alignHighway(1, start, finish,
                            [](Point) { return Ground{.height = NAN}; }),
               std::invalid_argument);
}
} // namespace
} // namespace omg::city
