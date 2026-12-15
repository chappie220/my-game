#include "game/runtime/planet_flight.hpp"
#include "game/runtime/metro_world.hpp"
#include <gtest/gtest.h>

namespace omg::planet {
namespace {
using D = glm::dvec3;
constexpr double radius = 6371000.;
D facing(FlightPose f) {
  return glm::cross(f.up, f.east) * std::cos(f.heading) +
         f.east * std::sin(f.heading);
}
void verify(Flight &trip, FlightPose start, D destination, double height) {
  auto last = trip.advance(0.);
  EXPECT_EQ(last.up, start.up);
  EXPECT_EQ(last.east, start.east);
  EXPECT_EQ(last.altitude, start.altitude);
  double total = 0.;
  for (unsigned i = 0; i < 1800 && !trip.arrived(); ++i) {
    auto pose = trip.advance(1. / 60.);
    ASSERT_NEAR(glm::length(pose.up), 1., 1.e-12);
    ASSERT_NEAR(glm::length(pose.east), 1., 1.e-12);
    ASSERT_NEAR(glm::dot(pose.east, pose.up), 0., 1.e-12);
    ASSERT_GE(pose.altitude, std::min(start.altitude, height) - 1.e-8);
    ASSERT_LE(std::abs(std::log(pose.altitude / last.altitude)), .08);
    ASSERT_GT(glm::dot(facing(last), facing(pose)), .99);
    double along = arcDistance(last.up, pose.up, radius);
    if (along > .01) {
      ASSERT_GT(pose.altitude, 10000.);
    }
    total += along;
    last = pose;
  }
  EXPECT_TRUE(trip.arrived());
  EXPECT_NEAR(total, arcDistance(start.up, destination, radius), .0001);
  EXPECT_NEAR(glm::distance(last.up, destination), 0., 1.e-12);
  EXPECT_EQ(last.altitude, height);
  EXPECT_EQ(last.heading, 0.);
  EXPECT_EQ(last.east, Tangent::at(last.up).axes[0]);
}
TEST(PlanetFlight, PoleToAntipodeAndShortArcAcrossMeridian) {
  const D pole{0., 1., 0.};
  for (auto goal : {-pole, unitDirection({1.e-10, -1., -1.e-8}), pole}) {
    FlightPose start{pole, Tangent::at(pole).axes[0], 1.75, 2.75, -.3};
    Flight trip(start, goal, radius);
    trip.land(goal, 975.);
    verify(trip, start, goal, 975.);
  }
  auto a = geographic(.3, 3.14), b = geographic(.3, -3.14);
  FlightPose start{a, Tangent::at(a).axes[0], 900., -2.11, .84};
  Flight trip(start, b, radius);
  trip.land(b, 1030.);
  verify(trip, start, b, 1030.);
}
TEST(PlanetFlight, WaitingForSurveyNeverMovesTowardUnverifiedMarker) {
  const D up{1., 0., 0.}, marker{0., 0., 1.};
  FlightPose start{up, Tangent::at(up).axes[0], 410., -.55, 1.02};
  Flight trip(start, marker, radius);
  for (unsigned i = 0; i < 700; ++i)
    EXPECT_EQ(trip.advance(.025).up, up);
  ASSERT_FALSE(trip.arrived());
  auto waiting = trip.advance(.01);
  ASSERT_GT(waiting.altitude, 1.e6);
  auto site = unitDirection(marker + D(.001, .0002, 0.));
  trip.land(site, 782.);
  EXPECT_EQ(trip.advance(0.).altitude, waiting.altitude);
  EXPECT_THROW(trip.land(site, 1092.), std::logic_error);
  verify(trip, waiting, site, 782.);
}
TEST(PlanetFlight, CanRedirectFromActualPoseAndCapClockStalls) {
  const D up{0., 0., 1.};
  FlightPose start{up, Tangent::at(up).axes[0], 700., .9, 1.04};
  Flight trip(start, -up, radius);
  trip.land(-up, 1480.);
  EXPECT_THROW(trip.advance(NAN), std::invalid_argument);
  EXPECT_THROW(trip.advance(-2.), std::invalid_argument);
  auto limited = trip;
  EXPECT_EQ(limited.advance(3.).altitude, trip.advance(.05).altitude);
  for (unsigned i = 0; i < 280; ++i)
    trip.advance(1. / 60.);
  auto mid = trip.advance(0.);
  ASSERT_GT(glm::distance(mid.up, up), .1);
  Flight redirect(mid, {0., 1., 0.}, radius);
  redirect.land({0., 1., 0.}, 1200.);
  verify(redirect, mid, {0., 1., 0.}, 1200.);
  Flight overview(mid, mid.up, radius, true);
  verify(overview, mid, mid.up, 1.e7);
}
TEST(PlanetFlight, ChoosingSameSurveyDoesNotLiftCameraAgain) {
  auto up = geographic(.22, -1.17);
  FlightPose pose{up, Tangent::at(up).axes[0], 1684., 0., 1.04};
  Flight trip(pose, geographic(.23, -1.2), radius);
  EXPECT_THROW(trip.land(up, 0.), std::logic_error);
  EXPECT_THROW(trip.land(D{}, 800.), std::invalid_argument);
  trip.land(up, pose.altitude);
  for (unsigned i = 0; i < 120; ++i) {
    auto current = trip.advance(1. / 60.);
    ASSERT_NEAR(current.altitude, pose.altitude, 1.e-9);
    ASSERT_NEAR(glm::distance(current.up, up), 0., 1.e-12);
  }
  EXPECT_TRUE(trip.arrived());
}
TEST(PlanetFlight, PoseDoesNotDependOnRenderRate) {
  auto up = geographic(-.78, 2.33), target = geographic(1.3, -.5);
  FlightPose pose{up, Tangent::at(up).axes[0], 128., 8., .19};
  Flight fast(pose, target, radius);
  fast.land(target, 2758.);
  auto slow = fast;
  for (unsigned i = 0; i < 400; ++i) {
    FlightPose a = slow.advance(1. / 30.);
    for (unsigned n = 0; n < 3; ++n)
      fast.advance(1. / 120.);
    FlightPose b = fast.advance(1. / 120.);
    ASSERT_NEAR(glm::distance(a.up, b.up), 0., 1.e-11);
    ASSERT_NEAR(glm::distance(facing(a), facing(b)), 0., 1.e-11);
    ASSERT_NEAR(a.pitch, b.pitch, 1.e-11);
    ASSERT_NEAR(std::log(a.altitude / b.altitude), 0., 1.e-11);
  }
  EXPECT_TRUE(fast.arrived() && slow.arrived());
}
TEST(PlanetFlight, DescentBlendsSurveyAcrossMultipleFrames) {
  const D up{0., 0., 1.};
  FlightPose pose{up, Tangent::at(up).axes[0], 1.e7, 0., 0.};
  Flight trip(pose, up, radius);
  trip.land(up, 1950.);
  double last = 0.;
  unsigned blending = 0;
  for (unsigned i = 0; i < 600 && !trip.arrived(); ++i) {
    auto next = trip.advance(1. / 30.);
    double coverage = altitudeCoverage(next.altitude, 14000., 70000.);
    ASSERT_GE(coverage, last);
    ASSERT_LE(coverage - last, .14);
    blending += coverage > 0. && coverage < 1.;
    last = coverage;
  }
  EXPECT_TRUE(trip.arrived());
  EXPECT_EQ(last, 1.);
  EXPECT_GE(blending, 12u);
}
TEST(PlanetFlight, ResidentChartKeepsItsInitialAcquisitionRadius) {
  city::metro::Catchment area{1431.83e6};
  EXPECT_GT(area.radius, 80000.);
  EXPECT_LT(area.priority(79000., 39000., false), 1.);
  EXPECT_LT(area.priority(79000., 39000., true), 1.);
  EXPECT_GE(area.priority(1.04 * area.radius, 1500., false), 1.);
  EXPECT_LT(area.priority(1.04 * area.radius, 1500., true), 1.);
  EXPECT_GT(area.priority(1.12 * area.radius, 1500., true), 1.);
  EXPECT_GE(area.priority(0., 75000., false), 1.);
  EXPECT_LT(area.priority(0., 75000., true), 1.);
  EXPECT_GE(area.priority(0., 81000., true), 1.);
}
} // namespace
} // namespace omg::planet
