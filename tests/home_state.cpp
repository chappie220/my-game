#include "engine/settlement/home_state.hpp"
#include <gtest/gtest.h>

namespace omg::city::home {
namespace {
Plan samplePlan(Id id = 100) {
  Plan p;
  p.building = id;
  p.powered = true;
  p.thickness = .25;
  p.levels = {{1, {{.25, .25, 0}, {6, 6, 3}}},
              {2, {{.25, .25, 3.2}, {6, 6, 6.2}}}};
  p.rooms = {{3, 0, Purpose::Hall, {{.25, .25, 0}, {3, 6, 3}}},
             {4, 0, Purpose::Living, {{3.1, .25, 0}, {6, 6, 3}}},
             {5, 1, Purpose::Hall, p.levels[1].inside}};
  p.doors = {{6, 0, 3, {{1, .1, 0}, {2, .15, 2}}, {1, 0}},
             {7, 3, 4, {{3, 1, 0}, {3.1, 2, 2}}, {0, 1}}};
  p.windows = {{8, 4, 1, {{6, 2, 1}, {6.25, 4, 2.2}}, true}};
  p.stairs = {{3, 5, {{.25, 2, 0}, {3, 6, 3.2}}, 5., 9}};
  return p;
}

TEST(HomeAir, VolumesForcingAndOccupancyMatchActualCompartments) {
  auto p = samplePlan();
  auto s = initial(p, {});
  ASSERT_EQ(s.air.size(), 3u);
  EXPECT_NEAR(s.air[1].volume, 2.9 * 5.75 * 3., 1e-12);
  EXPECT_NEAR(s.air[1].glazing, 2.4 * .28, 1e-12);
  EXPECT_EQ(s.air[0].glazing, 0.);
  EXPECT_EQ(s.doors, (std::vector<double>{0, 1}));
  s.doors[1] = 0;
  auto dark = s;
  dark.lights[1] = false;
  ventilate(p, dark, {}, 1800, 0);
  auto occupied = s;
  ventilate(p, occupied, {}, 1800, 4);
  ventilate(p, s, {}, 1800, 0);
  EXPECT_GT(occupied.air[1].co2Ppm(), s.air[1].co2Ppm());
  EXPECT_GT(occupied.air[1].vapor, s.air[1].vapor);
  EXPECT_GT(occupied.air[1].kelvin, s.air[1].kelvin);
  EXPECT_GT(s.air[1].kelvin, dark.air[1].kelvin);
  EXPECT_EQ(occupied.air[0], s.air[0]);
  EXPECT_EQ(occupied.air[2], s.air[2]);
  p.powered = false;
  auto off = initial(p, {});
  off.doors[1] = 0;
  EXPECT_FALSE(off.lights[1]);
  ventilate(p, off, {.solar = 300.}, 1800, 0);
  EXPECT_EQ(off.air[1].equipment, 0.);
  EXPECT_GT(off.air[1].kelvin, s.air[1].kelvin);
  EXPECT_DOUBLE_EQ(off.air[2].kelvin, 293.15);
}

TEST(HomeAir, OutdoorAirFollowsEntryFractionAndOperableWindow) {
  auto p = samplePlan();
  auto sealed = initial(p, {});
  sealed.doors[1] = 0;
  auto half = sealed, full = sealed;
  half.doors[0] = .5;
  full.doors[0] = 1.;
  full.windows[0] = true;
  env::Outdoor weather{.kelvin = 284., .humidity = .2, .tracerDensity = 1.};
  for (auto s : {&sealed, &half, &full})
    for (int tick = 0; tick < 300; ++tick)
      ventilate(p, *s, weather, 1, 0);
  EXPECT_LT(sealed.air[0].tracer, half.air[0].tracer);
  EXPECT_LT(half.air[0].tracer, full.air[0].tracer);
  EXPECT_EQ(half.air[1], sealed.air[1]);
  EXPECT_GT(full.air[1].tracer, sealed.air[1].tracer);
  EXPECT_LT(full.air[1].kelvin, sealed.air[1].kelvin);
  EXPECT_LT(full.air[1].vapor, sealed.air[1].vapor);
}

TEST(HomeAir, StairAndOpenDoorExchangeWithAdjacentZonesOnly) {
  auto p = samplePlan();
  auto opened = initial(p, {});
  opened.air[1].tracer = 120;
  auto closed = opened;
  closed.doors[1] = 0;
  ventilate(p, closed, {}, 600, 0);
  EXPECT_EQ(closed.air[0].tracer, 0.);
  EXPECT_EQ(closed.air[2].tracer, 0.);
  ventilate(p, opened, {}, 1, 0);
  EXPECT_GT(opened.air[0].tracer, 0.);
  EXPECT_EQ(opened.air[2].tracer, 0.);
  ventilate(p, opened, {}, 1, 0);
  EXPECT_GT(opened.air[2].tracer, 0.);
}

TEST(HomeAir, InvalidTopologyAndDeferredFailuresLeaveAirUnchanged) {
  auto p = samplePlan();
  auto s = initial(p, {});
  const auto before = s;
  ventilate(p, s, {}, 0, 3);
  EXPECT_EQ(s, before);
  EXPECT_THROW(ventilate(p, s, {}, 1, 999), std::invalid_argument);
  EXPECT_THROW(ventilate(p, s, {}, 86401, 3), std::invalid_argument);
  EXPECT_THROW(ventilate(p, s, {.humidity = 2.}, 1, 3), std::invalid_argument);
  EXPECT_EQ(s, before);
  s.doors[0] = 1.01;
  EXPECT_THROW(ventilate(p, s, {}, 1, 0), std::invalid_argument);
  s = before;
  s.windows[0] = true;
  p.windows[0].operable = false;
  EXPECT_THROW(ventilate(p, s, {}, 1, 0), std::invalid_argument);
  EXPECT_EQ(s.air, before.air);
  p.stairs[0].upper = 12345;
  EXPECT_THROW(initial(p, {}), std::invalid_argument);
  p = samplePlan();
  p.rooms[1].id = p.rooms[0].id;
  EXPECT_THROW(initial(p, {}), std::invalid_argument);
}
} // namespace
} // namespace omg::city::home
