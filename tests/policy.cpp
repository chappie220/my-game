#include "engine/settlement/policy.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <numeric>
#include <set>

namespace omg::city {
namespace {
TEST(Policy, SharedSphericalParentsAndStableAddresses) {
  auto regions = classifyRegions({}, 3);
  std::set<Id> leaves;
  for (const auto &r : regions) {
    auto a = policy(r);
    ASSERT_TRUE(leaves.insert(a.levels.back().id).second);
    Id parent{};
    for (auto &l : a.levels) {
      EXPECT_EQ(l.parent, parent);
      EXPECT_NE(l.id, parent);
      EXPECT_EQ(planet::locate(r.up, l.tile.level), l.tile);
      parent = l.id;
    }
    auto alias = r;
    ++alias.worldKey;
    EXPECT_NE(policy(alias).levels[0].id, a.levels[0].id);
    EXPECT_EQ(a.levels.back().demand, a.demand);
    EXPECT_EQ(policy(r).demand, a.demand);
    EXPECT_TRUE(a.confidence > 0. && a.confidence < 1.);
    for (auto weights : {a.density, a.blockSize, a.architecture.height,
                         a.architecture.footprint}) {
      EXPECT_NEAR(std::accumulate(weights.begin(), weights.end(), 0.), 1.,
                  1e-12);
      EXPECT_GE(std::ranges::min(weights), 0.);
    }
  }
  auto a = policy(regions.at(0)), b = policy(regions.at(1));
  EXPECT_EQ(a.levels[2].id, b.levels[2].id);
  EXPECT_EQ(a.levels[3].boundary[1], b.levels[3].boundary[0]);
  EXPECT_EQ(a.levels[3].boundary[2], b.levels[3].boundary[3]);
}

TEST(Policy, MatchedSiteRespondsToInheritanceAndWaterVeto) {
  auto regions = classifyRegions({}, 3);
  auto r = *std::ranges::max_element(regions, {}, &RegionProfile::agriculture);
  ASSERT_GT(r.agriculture, 0.);
  auto gd = policy(r, Identity::Guangdong), gx = policy(r, Identity::Guangxi);
  EXPECT_GT(gd.demand.urban, gx.demand.urban);
  EXPECT_GT(gx.demand.agriculture, gd.demand.agriculture);
  EXPECT_GT(gx.demand.commerce, 0.);
  EXPECT_GT(gd.demand.agriculture, 0.);
  auto nn = policy(r, Identity::Nanning), lz = policy(r, Identity::Liuzhou),
       gl = policy(r, Identity::Guilin);
  EXPECT_GT(nn.demand.commerce, lz.demand.commerce);
  EXPECT_GT(lz.demand.industry, gl.demand.industry);
  EXPECT_GT(gl.demand.protection, nn.demand.protection);
  auto north = policy(r, Identity::North), delta = policy(r, Identity::Delta);
  EXPECT_GT(north.demand.green, delta.demand.green);
  EXPECT_GT(delta.architecture.height[2], north.architecture.height[2]);
  auto zh = policy(r, Identity::Zhuhai), xz = policy(r, Identity::Xiangzhou);
  EXPECT_EQ(xz.levels[0].id, gd.levels[0].id);
  EXPECT_EQ(xz.levels[1].id, zh.levels[1].id);
  EXPECT_EQ(xz.levels[1].demand, zh.levels[1].demand);
  EXPECT_GT(xz.demand.green, zh.demand.green);
  EXPECT_NE(xz.blockSize, zh.blockSize);
  r.features.water = 0;
  r.agriculture = 0;
  EXPECT_EQ(policy(r, Identity::Foshan).demand.industry, 0.);
  EXPECT_EQ(policy(r, Identity::Guangxi).demand.agriculture, 0.);
  r.excluded = "habitat";
  for (unsigned i = 0; i <= unsigned(Identity::North); ++i) {
    EXPECT_FALSE(name(Identity(i)).empty());
    EXPECT_EQ(policy(r, Identity(i)).demand,
              (Preferences{0, 0, 0, 0, 0, 0, 1}));
  }
  EXPECT_THROW(policy(r, Identity(255)), std::out_of_range);
}
TEST(Policy, AggregatesParentsInSpatialOrderAcrossResolutions) {
  for (unsigned level : {1u, 2u, 4u}) {
    auto r = classifyRegions({}, level);
    auto a = policies(r, {{0, Identity::Xiangzhou}, {1, Identity::Zhuhai}});
    EXPECT_EQ(a[0].levels[1].id, a[1].levels[1].id);
    EXPECT_EQ(a[0].levels[1].demand, a[1].levels[1].demand);
    std::ranges::reverse(r);
    auto b = policies(r, {{unsigned(r.size() - 1), Identity::Xiangzhou},
                          {unsigned(r.size() - 2), Identity::Zhuhai}});
    std::map<Id, Preferences> shared;
    for (unsigned i = 0; i < a.size(); ++i) {
      const auto &other = b[a.size() - 1 - i];
      EXPECT_EQ(a[i].demand, other.demand);
      EXPECT_EQ(a[i].architecture.height, other.architecture.height);
      for (auto &l : a[i].levels) {
        auto [it, inserted] = shared.emplace(l.id, l.demand);
        if (!inserted) {
          EXPECT_EQ(it->second, l.demand);
        }
      }
    }
    EXPECT_THROW(policies(r, {{unsigned(r.size()), Identity::Delta}}),
                 std::out_of_range);
  }
}
} // namespace
} // namespace omg::city
