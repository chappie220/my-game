#include "engine/settlement/irrigation.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>

namespace omg::city {
namespace {
struct WaterSurvey {
  Config config{scenario("plain")};
  Site site{selectSite(config)};
  Grid grid{config, site};
  Irrigation run(std::vector<Field> &fields, double budget) const {
    return irrigate(site.layout, grid, fields, budget);
  }
};
Field plot(Id id, Point p, double daily = 200.) {
  Field f;
  f.id = id;
  f.area = 116.;
  f.boundary = {p, p + Point(12., 0.), p + Point(12., 8.), p + Point(8., 10.),
                p + Point(0., 10.)};
  f.irrigation = daily;
  f.practice = daily ? Practice::Paddy : Practice::Dryland;
  f.suitability = .6;
  return f;
}
TEST(Irrigation, DrawsDrainageAndLocalStorageBalance) {
  WaterSurvey s;
  auto fields =
      std::vector{plot(1, {10., 5.}), plot(2, {30., 5.}), plot(3, {-27., 12.})};
  auto n = s.run(fields, 1000.);
  ASSERT_NE(fields[0].farm, 0u);
  EXPECT_EQ(fields[0].farm, fields[1].farm);
  EXPECT_NE(fields[1].farm, fields[2].farm);
  ASSERT_EQ(n.delivered, 600.);
  EXPECT_GE(n.capacity, n.delivered);
  EXPECT_LE(n.capacity, 1000.);
  EXPECT_DOUBLE_EQ(n.drainage, 108.);
  std::set<Id> ids;
  double intake = 0., retained = 0., returnFlow = 0., storage = 0.;
  std::vector<double> balance(n.nodes.size());
  for (auto &link : n.links) {
    EXPECT_TRUE(ids.insert(link.id).second);
    EXPECT_GT(link.flow, 0.);
    EXPECT_LE(link.flow, link.capacity);
    ASSERT_LT(link.from, n.nodes.size());
    ASSERT_LT(link.to, n.nodes.size());
    balance[link.from] -= link.flow;
    balance[link.to] += link.flow;
    auto &from = n.nodes[link.from];
    auto &to = n.nodes[link.to];
    EXPECT_NE(from.p, to.p);
    EXPECT_EQ(from.farm, to.farm);
    if (link.kind == WaterLink::Canal || link.kind == WaterLink::Drainage) {
      EXPECT_GE(from.elevation, to.elevation);
    }
  }
  for (size_t i = 0; i < n.nodes.size(); ++i) {
    auto &v = n.nodes[i];
    EXPECT_TRUE(ids.insert(v.id).second);
    storage += v.storage;
    if (v.kind == WaterPoint::Intake || v.kind == WaterPoint::Well)
      intake -= balance[i];
    else if (v.kind == WaterPoint::Margin)
      retained += balance[i];
    else if (v.kind == WaterPoint::Drain)
      returnFlow += balance[i];
    else
      EXPECT_EQ(balance[i], 0.);
  }
  EXPECT_EQ(intake, n.delivered);
  EXPECT_EQ(returnFlow, n.drainage);
  EXPECT_EQ(retained + returnFlow, intake);
  EXPECT_EQ(storage, n.delivered * .25);
}
TEST(Irrigation, ShortageKeepsRainfedAndReplaysBySuitability) {
  WaterSurvey s;
  auto fields = std::vector{plot(9, {10., 5.}), plot(1, {30., 5.}),
                            plot(2, {50., 5.}, 0.)};
  fields.front().suitability = .8;
  auto reverse = fields;
  std::ranges::reverse(reverse);
  auto dry = fields;
  auto n = s.run(fields, 360.);
  auto m = s.run(reverse, 360.);
  EXPECT_EQ(n.demand, 400.);
  EXPECT_EQ(n.delivered, 200.);
  EXPECT_EQ(fields.front().irrigation, 200.);
  EXPECT_EQ(fields[1].practice, Practice::Fallow);
  EXPECT_EQ(fields[1].irrigation, 0.);
  EXPECT_EQ(fields.back().practice, Practice::Dryland);
  ASSERT_EQ(n.nodes.size(), m.nodes.size());
  ASSERT_EQ(n.links.size(), m.links.size());
  for (size_t i = 0; i < n.nodes.size(); ++i) {
    EXPECT_EQ(n.nodes[i].id, m.nodes[i].id);
    EXPECT_EQ(n.nodes[i].p, m.nodes[i].p);
  }
  for (size_t i = 0; i < n.links.size(); ++i) {
    EXPECT_EQ(n.links[i].id, m.links[i].id);
    EXPECT_EQ(n.links[i].flow, m.links[i].flow);
  }
  auto none = s.run(dry, 0.);
  EXPECT_TRUE(none.nodes.empty());
  EXPECT_EQ(none.delivered, 0.);
  EXPECT_EQ(dry[0].practice, Practice::Fallow);
  EXPECT_EQ(dry[1].practice, Practice::Fallow);
  EXPECT_EQ(dry[2].practice, Practice::Dryland);
}
TEST(Irrigation, RegionalQuotaCannotSubstituteForLocalSource) {
  Config c;
  c.anchor = planet::direction({0, 4, 0, 0});
  Site ocean{};
  ocean.chosen = 0;
  ocean.candidates.emplace_back().up = c.anchor;
  ocean.layout.id = c.key();
  ocean.layout.boundary = {{-25., -25.}, {25., -25.}, {25., 25.}, {-25., 25.}};
  Grid grid(c, ocean);
  ASSERT_GT(grid({0, 0}).water, .5);
  std::vector<Field> fields{plot(18, {1., 1.})};
  auto result = irrigate(ocean.layout, grid, fields, 1.e6);
  EXPECT_EQ(result.capacity, 0.);
  EXPECT_EQ(result.delivered, 0.);
  EXPECT_TRUE(result.nodes.empty());
  EXPECT_TRUE(result.links.empty());
  EXPECT_EQ(fields.front().practice, Practice::Fallow);
}
TEST(Irrigation, RejectsInvalidInputBeforeModifyingFields) {
  WaterSurvey s;
  std::vector<Field> fields{plot(1, {10., 5.}, 31000.), plot(1, {25., 5.})};
  EXPECT_THROW(s.run(fields, 0.), std::invalid_argument);
  fields[1].id = 2;
  EXPECT_THROW(s.run(fields, NAN), std::invalid_argument);
  EXPECT_THROW(s.run(fields, -1.), std::invalid_argument);
  fields[1].irrigation = NAN;
  EXPECT_THROW(s.run(fields, 500.), std::invalid_argument);
  EXPECT_EQ(fields[0].farm, 0u);
  EXPECT_EQ(fields[0].practice, Practice::Paddy);
  fields.pop_back();
  EXPECT_EQ(s.run(fields, 1.e6).delivered, 0.);
  EXPECT_EQ(fields[0].practice, Practice::Fallow);
}
} // namespace
} // namespace omg::city
