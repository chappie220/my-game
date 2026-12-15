#include "engine/physics/interior_motion.hpp"
#include "engine/settlement/site.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <future>
#include <gtest/gtest.h>
#include <limits>

namespace {
using omg::city::Point;
using namespace omg::city::home;

Plan flat() {
  Plan plan;
  plan.surfaces.push_back({{-100, -100, -.2}, {100, 100, 0}});
  return plan;
}

TEST(InteriorMotion, SweepsThinWallsAndPreservesTangentialTravel) {
  Plan plan = flat();
  plan.barriers.push_back({{5, -10, 0}, {5.00001, 10, 3}});
  Collision c{plan, {}, {}, {}};
  Vec feet = walk(c, {}, {90, 3});
  EXPECT_NEAR(feet.x, 5 - bodyRadius, 1.e-9);
  EXPECT_NEAR(feet.y, 3, 1.e-9);
  EXPECT_TRUE(canStand(c, feet));
  for (int i = 0; i < 100; ++i)
    feet = walk(c, feet, {.05, .03});
  EXPECT_NEAR(feet.x, 5 - bodyRadius, 1.e-9);
  EXPECT_NEAR(feet.y, 6, 1.e-9);
  EXPECT_NEAR(walk(c, {8, 0, 0}, {-40, 0}).x, 5.00001 + bodyRadius, 1.e-9);

  plan.barriers.push_back({{-1, 7, 0}, {7, 7.01, 2}});
  auto corner = walk(c, {}, {10, 14});
  EXPECT_NEAR(corner.x, 5 - bodyRadius, 1.e-9);
  EXPECT_NEAR(corner.y, 7 - bodyRadius, 1.e-9);
  std::ranges::reverse(plan.barriers);
  EXPECT_EQ(walk(c, {}, {10, 14}), corner);
}

TEST(InteriorMotion, RoundedFurnitureCornerAndLowObstacles) {
  auto plan = flat();
  std::array<Box, 1> furniture{{{{1, 1, 0}, {2, 2, .1}}}};
  Collision c{plan, furniture, {}, {}};
  const double hit = 1. - bodyRadius / std::sqrt(2.);
  auto corner = walk(c, {}, {5, 5});
  EXPECT_NEAR(corner.x, hit, 1.e-9);
  EXPECT_NEAR(corner.y, hit, 1.e-9);
  EXPECT_TRUE(canStand(c, {.80, .80, 0}));
  EXPECT_FALSE(canStand(c, {.82, .82, 0}));
  EXPECT_NEAR(walk(c, {0, 1 - bodyRadius, 0}, {3, 0}).x, 3, 1.e-9);
  Vec invalid{1.5, 1.5, 0};
  EXPECT_FALSE(canStand(c, invalid));
  EXPECT_EQ(walk(c, invalid, {3, 0}), invalid);
}

Door entry() {
  return {1, 0, 2, {{-.5, -.028, 0}, {.5, .028, 2.17}}, {-.494, .036}};
}

TEST(InteriorMotion, DoorChecksEntireSweepIncludingBetweenEndpoints) {
  Door door = entry();
  for (double side : {-1., 1.}) {
    door.sweep = side * std::numbers::pi / 2.;
    Vec inside{door.hinge + Point(.58, side * .55), 0.};
    EXPECT_TRUE(doorClear(door, 0, 0, inside));
    EXPECT_TRUE(doorClear(door, 1, 1, inside));
    EXPECT_TRUE(doorClear(door, 0, .11, inside)); // lever release only
    EXPECT_FALSE(doorClear(door, 0, 1, inside));
    EXPECT_FALSE(doorClear(door, 1, 0, inside));
    EXPECT_TRUE(doorClear(door, 0, 1, inside + Vec{0., 0., 3.}));
    EXPECT_FALSE(doorClear(door, -.1, 1, inside));
    EXPECT_FALSE(doorClear(door, 0, 1.1, inside));
    EXPECT_FALSE(doorClear(door, 0, 1, inside - Vec{0., 0., .5}));

    // An almost tangent pass at a non-grid angle only touches a corner
    // between the endpoints. Both directions must give the same decision.
    const double radius = std::hypot(.988, .064) + bodyRadius;
    Point ray{std::cos(.717283), side * std::sin(.717283)};
    Vec tangent{door.hinge + radius * ray, 0.};
    EXPECT_TRUE(doorClear(door, 0, 1, tangent));
    auto clipped = tangent - Vec(ray * 1.e-8, 0.);
    EXPECT_FALSE(doorClear(door, 0, 1, clipped));
    EXPECT_FALSE(doorClear(door, 1, 0, clipped));
    EXPECT_TRUE(doorClear(door, .9, 1, clipped));
  }
}

TEST(InteriorMotion, HandleStopsTheBodyButDoesNotThickenTheWholePanel) {
  auto plan = flat();
  auto &door = plan.doors.emplace_back(entry());
  std::array<double, 1> doors{};
  Collision c{plan, {}, doors, {}};
  auto x = door.spindle().x;
  auto y = door.bodies()[1].lo.y - bodyRadius;
  auto touch = walk(c, {x, -4., 0.}, {0., 50.});
  EXPECT_NEAR(touch.y, y, 1.e-9);
  EXPECT_TRUE(canStand(c, touch));
  EXPECT_TRUE(doorClear(door, 0, 1, touch));
  auto embedded = touch + Vec(0., .02, 0.);
  EXPECT_FALSE(canStand(c, embedded));
  EXPECT_FALSE(doorClear(door, 0, .1, embedded));
  EXPECT_EQ(walk(c, embedded, {1., 0.}), embedded);
  EXPECT_NEAR(walk(c, {0., -4., 0.}, {0., 50.}).y,
              door.panel().lo.y - bodyRadius, 1.e-9);
  EXPECT_TRUE(doorClear(door, 0, .1, embedded + Vec(0., 0., 1.15)));
}

TEST(InteriorMotion, ObliqueDoorUsesItsOwnNormalForSlidingAndHighSpeedCasts) {
  auto plan = flat();
  auto &door = plan.doors.emplace_back(entry());
  std::array<double, 1> doors{};
  Collision c{plan, {}, doors, {}};
  for (double f : {0., .11, .25, .4625, .6, .95, 1.}) {
    SCOPED_TRACE(f);
    doors[0] = f;
    auto place = [&](double x, double y) {
      return Vec(door.rotate({x, y}, f), 0.);
    };
    auto delta = [&](double x, double y) {
      return Point(place(x, y) - place(0., 0.));
    };
    auto p = walk(c, place(-.31, -3.), delta(.22, 65.));
    EXPECT_TRUE(canStand(c, p));
    EXPECT_LT(glm::distance(p, place(-.09, -.028 - bodyRadius)), 1.e-8);
    p = walk(c, p, delta(-.2, 0.));
    EXPECT_LT(glm::distance(p, place(-.29, -.028 - bodyRadius)), 1.e-8);
    auto handle = walk(c, place(door.spindle().x, 3.), delta(0., -55.));
    EXPECT_LT(glm::distance(handle, place(door.spindle().x, .094 + bodyRadius)),
              1.e-8);
    EXPECT_TRUE(canStand(c, handle));
  }
}

TEST(InteriorMotion, ParallelMotionOnSeamsAndTouchingDoorFaces) {
  Plan plan;
  plan.surfaces = {{{0, 0, -.2}, {1, 10, 0}}, {{1, 0, -.2}, {4, 10, 0}}};
  Collision c{plan, {}, {}, {}};
  EXPECT_NEAR(walk(c, {1, 1, 0}, {1.e-16, 6}).y, 7., 1.e-9);
  for (double y : {-11., -4., -.1, 0., 5., 7., 14.}) {
    auto door = entry();
    door.closed = door.closed.translated({0., y, 0.});
    door.hinge.y += y;
    EXPECT_TRUE(doorClear(door, 0, 1, {0., door.closed.lo.y - bodyRadius, 0}));
    EXPECT_FALSE(
        doorClear(door, 0, 1, {0., door.closed.lo.y - bodyRadius + .001, 0}));
  }
}

TEST(InteriorMotion, OpensOnlyWhenJambClearanceAllows) {
  auto plan = flat();
  plan.barriers = {{{-10, -.1, 0}, {-.5, .1, 3}}, {{.5, -.1, 0}, {10, .1, 3}}};
  plan.doors.push_back(entry());
  std::array<double, 1> doors{};
  Collision c{plan, {}, doors, {}};
  EXPECT_NEAR(walk(c, {0, -5, 0}, {0, 10}).y, -.028 - bodyRadius, 1.e-9);
  doors[0] = .5;
  EXPECT_LT(walk(c, {-.25, -5, 0}, {0, 10}).y, 1.);
  doors[0] = 1.;
  EXPECT_NEAR(walk(c, {0, -5, 0}, {0, 10}).y, 5, 1.e-9);
  doors[0] = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(canStand(c, {0, -5, 0}));
  c.doors = {};
  EXPECT_FALSE(canStand(c, {0, -5, 0}));
}

TEST(InteriorMotion, StreetThresholdIgnoresSurveyUnderBuilding) {
  Plan plan;
  plan.thickness = .2;
  plan.levels.push_back({1, {{.2, .2, 0}, {5.8, 7.8, 2.9}}});
  plan.surfaces = {{{0, 0, -.2}, {6, 8, 0}}, {{2, -.4, -.3}, {4, 0, -.16}}};
  unsigned calls = 0;
  Collision c{plan, {}, {}, [&](Point p) {
                ++calls;
                EXPECT_LT(p.y, 0.);
                return p.y >= 0 ? 4. : -.32;
              }};
  Vec street{3, -3, -.32};
  auto feet = walk(c, street, {0, 6});
  EXPECT_GT(calls, 0u);
  EXPECT_NEAR(feet.y, 3., 1.e-8);
  EXPECT_DOUBLE_EQ(feet.z, 0.);
  EXPECT_LT(glm::distance(walk(c, feet, {0, -6}), street), 1.e-8);
  EXPECT_FALSE(canStand(c, {3, 1, 4}));
  EXPECT_LT(walk(c, {1, -3, -.32}, {0, 6}).y, 0);
}

TEST(InteriorMotion, NoDropThroughVoidOrRisingThroughLowBeams) {
  Plan plan;
  plan.surfaces = {{{-4, -4, -.2}, {1, 4, 0}}, {{1.001, -4, -.2}, {4, 4, 0}}};
  Collision c{plan, {}, {}, {}};
  auto atEdge = walk(c, {}, {3, 1});
  EXPECT_NEAR(atEdge.x, 1., 1.e-6);
  EXPECT_NEAR(atEdge.y, 1., 1.e-6);
  EXPECT_TRUE(canStand(c, atEdge));
  plan.surfaces[1].lo.x = 1.;
  plan.surfaces[1].hi.z = stepHeight;
  plan.barriers.push_back(
      {{.5, -.5, bodyHeight + .1}, {2, .5, bodyHeight + .4}});
  EXPECT_LE(walk(c, {}, {3, 0}).x, 1.);
  plan.barriers.clear();
  EXPECT_DOUBLE_EQ(walk(c, {}, {3, 0}).z, stepHeight);
  plan.surfaces[1].hi.z += .001;
  EXPECT_NEAR(walk(c, {}, {3, 0}).x, 1. - bodyRadius, 1.e-6);
  auto down = walk(c, {2, 0, stepHeight + .001}, {-3, 0});
  EXPECT_GE(down.x, 1.);
  EXPECT_TRUE(canStand(c, down));
}

// Two successive switchbacks crossing the same XY at three heights.
constexpr double rise = .17, pitch = .27, level = 18 * rise,
                 landing = 3 + 9 * pitch;
Plan stairwell() {
  Plan plan;
  plan.origin = {8.e6, -4.e6, 1500.};
  plan.x = {.6, .8};
  plan.y = {-.8, .6};
  plan.surfaces.push_back({{0, 0, -.2}, {6, 8, 0}});
  for (int k = 0; k < 2; ++k) {
    double base = k * level, z = base + level;
    plan.surfaces.push_back({{0, 0, z - .2}, {6, 3, z}});
    plan.surfaces.push_back({{2, landing, base + 9 * rise - .2},
                             {4, landing + 1, base + 9 * rise}});
    for (int i = 0; i < 9; ++i) {
      double start = 3 + i * pitch, end = 3 + (i + 1) * pitch;
      double right = base + (i + 1) * rise, left = z - i * rise;
      plan.surfaces.push_back({{3, start, right - .14}, {4, end, right}});
      plan.surfaces.push_back({{2, start, left - .14}, {3, end, left}});
    }
  }
  plan.barriers.push_back({{2.95, 3, 0}, {3.05, landing, 2 * level + 1}});
  return plan;
}

Vec route(const Plan &plan, unsigned slices) {
  Collision c{plan, {}, {}, {}};
  Vec feet{3.5, 2, 0};
  double run = landing + .5 - 2;
  auto move = [&](Point d) {
    for (unsigned i = 0; i < slices; ++i) {
      auto next = walk(c, feet, d / double(slices));
      EXPECT_TRUE(canStand(c, next));
      if (slices >= 100) {
        EXPECT_LE(std::abs(next.z - feet.z), stepHeight);
      }
      feet = next;
    }
  };
  for (int k = 0; k < 2; ++k) {
    move({0, run});
    EXPECT_NEAR(feet.z, level * (k + .5), 1.e-9);
    move({-1, 0});
    move({0, -run});
    EXPECT_NEAR(feet.z, level * (k + 1), 1.e-9);
    if (k == 0)
      move({1, 0});
  }
  for (int k = 1; k >= 0; --k) {
    move({0, run});
    EXPECT_NEAR(feet.z, level * (k + .5), 1.e-9);
    move({1, 0});
    move({0, -run});
    EXPECT_NEAR(feet.z, level * k, 1.e-9);
    if (k == 1)
      move({-1, 0});
  }
  return feet;
}

TEST(InteriorMotion, StackedStairsLargeAndFixedTicksRepeatAfterReorder) {
  auto plan = stairwell();
  auto local = plan.local(plan.world({3.5, 2, 0}));
  EXPECT_LT(glm::distance(local, Vec(3.5, 2, 0)), 1.e-8);
  auto one = route(plan, 1);
  auto fixed = std::async(std::launch::async, route, plan, 120);
  std::ranges::reverse(plan.surfaces);
  auto result = route(plan, 120);
  EXPECT_EQ(result, fixed.get());
  EXPECT_LT(glm::distance(one, Vec(3.5, 2, 0)), 1.e-8);
  EXPECT_LT(glm::distance(one, result), 1.e-8);
}

TEST(InteriorMotion, SurveyedHillsidePorchesToSecondFloorAndBack) {
  omg::city::Request request{};
  request.config = omg::city::scenario("hills");
  request.config.world.seed = 74821;
  auto s = generate(request);
  ASSERT_TRUE(s.grid);
  unsigned tall = 0, steep = 0;
  for (auto &building : s.buildings) {
    auto plan = layout(building, s.utilities, std::cref(*s.grid));
    if (!plan)
      continue;
    SCOPED_TRACE(building.id);
    std::vector<double> doors(plan->doors.size());
    Collision c{*plan, {}, doors, [&](Point p) {
                  auto survey = Point(plan->world(Vec(p, 0)));
                  return (*s.grid)(survey).height + approachLift -
                         building.base;
                }};
    const auto &door = plan->doors.front();
    const double x = door.closed.center().x;
    Vec street{x, -3., c.outside({x, -3.})};
    steep += street.z < -.6;
    auto feet = walk(c, street, {0, 4});
    ASSERT_NEAR(feet.y, door.closed.lo.y - bodyRadius, 1.e-8);
    ASSERT_TRUE(doorClear(door, 0, 1, feet));
    doors.front() = 1.;
    auto to = [&](double tx, double ty) {
      Point target{tx, ty};
      feet = walk(c, feet, target - Point(feet));
      EXPECT_LT(glm::distance(Point(feet), target), 1.e-8);
      EXPECT_TRUE(canStand(c, feet));
    };
    to(x, .8);
    ASSERT_EQ(roomAt(*plan, feet), door.to);
    if (!plan->stairs.empty()) {
      ++tall;
      // The fully open entrance parks to the right. Move out of its arc
      // and close it before turning right onto the lower flight.
      to(x - .42, 1.15);
      ASSERT_TRUE(doorClear(door, 1., 0., feet));
      doors.front() = 0.;
      to(x, .8);
      auto &stair = plan->stairs.front();
      const double mid = stair.well.center().x;
      const double offset = stair.well.size().x * .25;
      const double turn = (stair.landing + stair.well.hi.y) * .5;
      const double lobby = stair.well.lo.y - .55;
      to(mid + offset, .8);
      to(mid + offset, turn);
      to(mid - offset, turn);
      to(mid - offset, lobby);
      ASSERT_EQ(roomAt(*plan, feet), stair.upper);
      to(mid - offset, turn);
      to(mid + offset, turn);
      to(mid + offset, lobby);
      ASSERT_EQ(roomAt(*plan, feet), stair.lower);
      to(x, lobby);
      to(x - .42, 1.15);
      ASSERT_TRUE(doorClear(door, 0., 1., feet));
      doors.front() = 1.;
      to(x, .8);
    }
    to(x, -3.);
    EXPECT_LT(glm::distance(feet, street), 1.e-8);
  }
  EXPECT_GT(tall, 0u);
  EXPECT_GT(steep, 0u);
}
} // namespace
