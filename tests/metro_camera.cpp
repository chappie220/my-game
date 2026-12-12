#include "game/runtime/metro_camera.hpp"
#include <cmath>
#include <gtest/gtest.h>

namespace omg::city::metro {
namespace {
TEST(MetroCamera, FlightEasesBothEndsAndTakesShortTurn) {
  Shot street{{42., 18., 3.}, 3.10, .14, 1.9, 1.1};
  Shot view{{2042., 248., 235.}, -3.11, .67, 720., .95};
  Flight f(street, view);
  auto sample = f.advance(0.);
  EXPECT_EQ(sample.eye, street.eye);
  EXPECT_THROW(f.advance(-.2), std::invalid_argument);
  EXPECT_THROW(f.advance(NAN), std::invalid_argument);
  double top = 0.;
  unsigned steps = 0;
  while (!f.arrived() && steps < 600) {
    auto next = f.advance(1. / 60.);
    double shift = glm::distance(next.eye, sample.eye);
    EXPECT_LT(shift, 35.);
    EXPECT_GT(glm::dot(next.forward(), sample.forward()), .999);
    if (!steps || f.arrived())
      EXPECT_LT(shift, 1.);
    if (steps == 20) {
      EXPECT_GT(next.eye.z, sample.eye.z);
      EXPECT_EQ(Point(next.eye), Point(street.eye));
      Flight redirect(next, street);
      EXPECT_EQ(redirect.advance(0.).eye, next.eye);
    }
    top = std::max(top, next.eye.z);
    ++steps;
    sample = next;
  }
  EXPECT_TRUE(f.arrived());
  EXPECT_EQ(sample.eye, view.eye);
  EXPECT_GT(top, view.eye.z);
  EXPECT_DOUBLE_EQ(sample.fov, view.fov);
  EXPECT_EQ(f.advance(1.).eye, view.eye);
}

TEST(MetroCamera, RouteCrossesAnActualDistrictSideWithNoCut) {
  auto p = plan(study("xiangzhou"));
  SpatialIndex index(p);
  Traverse route(p);
  auto a = p.cells[route.before].district, b = p.cells[route.after].district;
  ASSERT_NE(a, b);
  EXPECT_EQ(index.locate(p, route.seam - route.direction), route.before);
  EXPECT_EQ(index.locate(p, route.seam + route.direction), route.after);
  bool left = false, entered = false;
  Point last = route.location(0.);
  for (unsigned i = 0; i <= 300; ++i) {
    auto current = route.location(i / 300.);
    EXPECT_LE(glm::distance(current, last),
              1.51 * (route.to - route.from) / 300.);
    auto cell = index.locate(p, current);
    ASSERT_NE(cell, none);
    left |= cell == route.before;
    entered |= left && cell == route.after;
    last = current;
  }
  EXPECT_TRUE(entered);
}
} // namespace
} // namespace omg::city::metro
