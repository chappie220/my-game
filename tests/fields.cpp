#include "engine/settlement/fields.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>

namespace omg::city {
namespace {
Snapshot survey(std::string_view name) {
  Request r{};
  r.config = scenario(name);
  r.layers = Streets | Lots;
  r.deferPavement = true;
  return generate(r);
}

TEST(Cultivation, SurveyLimitsAllocationAndOrderIndependentReplay) {
  auto s = survey("plain");
  ASSERT_TRUE(s.grid);
  ASSERT_FALSE(s.parcels.empty());
  auto &g = *s.grid;
  auto farm = [&](double share) {
    return cultivate(s.site.layout, g, s.graph, s.parcels,
                     {share, .55, {1., .7, .8, .4}});
  };
  auto fields = farm(.2);
  ASSERT_FALSE(fields.empty());
  EXPECT_GT(farm(1).size(), fields.size());
  double total = 0;
  std::set<Id> ids;
  for (auto &f : fields) {
    EXPECT_TRUE(ids.insert(f.id).second);
    ASSERT_EQ(f.boundary.size(), 4u);
    const auto lo = f.boundary[0], hi = f.boundary[2];
    EXPECT_EQ(f.boundary[1], Point(hi.x, lo.y));
    EXPECT_EQ(f.boundary[3], Point(lo.x, hi.y));
    ASSERT_GT(hi.x, lo.x);
    ASSERT_GT(hi.y, lo.y);
    EXPECT_DOUBLE_EQ(f.area, (hi.x - lo.x) * (hi.y - lo.y));
    total += f.area;
    EXPECT_GT(f.suitability, 0.);
    EXPECT_LE(f.suitability, 1.);
    EXPECT_GE(f.irrigation, 0.);
    EXPECT_LE(f.irrigation, 6. * .55 * f.area);
    for (auto &other : fields)
      if (other.id != f.id) {
        auto a = other.boundary[0], b = other.boundary[2];
        EXPECT_TRUE(b.x < lo.x || b.y < lo.y || hi.x < a.x || hi.y < a.y);
      }
    for (double y = lo.y; y <= hi.y; y += Grid::pitch)
      for (double x = lo.x; x <= hi.x; x += Grid::pitch) {
        auto ground = g(Point{x, y});
        EXPECT_LT(ground.flood, .6);
        EXPECT_LT(ground.river, .5);
        EXPECT_LE(ground.slope, .12);
        EXPECT_LE(ground.water, .1);
        EXPECT_GE(ground.soil, .2);
      }
  }
  EXPECT_LE(total, .2 * 4 * g.extent() * g.extent());
  std::ranges::reverse(s.parcels);
  std::ranges::reverse(s.graph.edges);
  std::ranges::reverse(s.graph.intersections);
  auto replay = farm(.2);
  ASSERT_EQ(fields.size(), replay.size());
  for (size_t i = 0; i < fields.size(); ++i) {
    EXPECT_EQ(fields[i].id, replay[i].id);
    EXPECT_EQ(fields[i].boundary, replay[i].boundary);
    EXPECT_EQ(fields[i].crop, replay[i].crop);
    EXPECT_EQ(fields[i].irrigation, replay[i].irrigation);
  }
}

TEST(Cultivation, ProtectLotsCurvedStreetsAndSightLines) {
  auto s = survey("valley");
  ASSERT_TRUE(s.grid);
  auto farm = [&] {
    return cultivate(s.site.layout, *s.grid, s.graph, s.parcels,
                     {1., .55, {1., 1., 1., 1.}});
  };
  auto before = farm();
  ASSERT_GE(before.size(), 3u);
  auto center = [&](unsigned i) {
    auto &b = before[i].boundary;
    return (b[0] + b[2]) * .5;
  };
  Parcel p{};
  p.boundary = before[0].boundary;
  s.parcels.push_back(p);
  auto mid = center(1);
  s.graph.edges.push_back({1,
                           0,
                           1,
                           Road::Local,
                           6,
                           .1,
                           {mid + Point{-12, -12}, mid, mid + Point{12, -12}}});
  Intersection j{};
  j.exclusion = before[2].boundary;
  s.graph.intersections.push_back(j);
  auto after = farm();
  ASSERT_FALSE(after.empty());
  for (auto &field : after)
    for (unsigned i = 0; i < 3; ++i) {
      auto lo = field.boundary.front(), hi = field.boundary[2], q = center(i);
      EXPECT_TRUE(q.x < lo.x || q.y < lo.y || q.x > hi.x || q.y > hi.y);
    }
}

TEST(Cultivation, CropWaterAndExclusions) {
  auto s = survey("plain");
  ASSERT_TRUE(s.grid);
  auto farm = [&](Farming allocation) {
    return cultivate(s.site.layout, *s.grid, s.graph, s.parcels, allocation);
  };
  const Blend rice{0, 1, 0, 0};
  auto fields = farm({1., 1., rice});
  ASSERT_FALSE(fields.empty());
  for (auto &f : fields) {
    EXPECT_EQ(f.crop, Crop::Rice);
    EXPECT_GT(f.irrigation, 0.);
  }
  EXPECT_TRUE(farm({1., .1, rice}).empty());
  EXPECT_TRUE(farm({0., 1., rice}).empty());
  EXPECT_TRUE(farm({1.e-8, 1., rice}).empty());
  EXPECT_TRUE(farm({1., 0., rice}).empty());
  EXPECT_TRUE(farm({1., 1., {}}).empty());
  EXPECT_THROW(farm({1.1, 1., rice}), std::invalid_argument);
  EXPECT_THROW(farm({1., NAN, rice}), std::invalid_argument);
  EXPECT_THROW(farm({1., 1., {-1., 0., 0., 0.}}), std::invalid_argument);
  ASSERT_FALSE(s.graph.edges.empty());
  s.graph.edges.front().width = NAN;
  EXPECT_THROW(farm({1., 1., rice}), std::invalid_argument);
}

TEST(Cultivation, UnsuitableCoastalSoilRemainsOpen) {
  auto s = survey("coast");
  ASSERT_TRUE(s.grid);
  auto fields = cultivate(s.site.layout, *s.grid, s.graph, s.parcels,
                          {1., 1., {1., 1., 1., 1.}});
  EXPECT_TRUE(fields.empty());
}
} // namespace
} // namespace omg::city
