#include "game/runtime/metro_camera.hpp"
#include "game/runtime/metro_geometry.hpp"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

namespace omg::city::metro {
namespace {
TEST(MetroCamera, DistrictIdsAndReverseStepsFollowTheExportedRows) {
  Plan p;
  p.districts.resize(3);
  p.districts[0].id = 1;
  p.districts[1].id = 9'007'199'254'740'993ULL;
  p.districts[2].id = std::numeric_limits<Id>::max();
  EXPECT_EQ(&districtAt(p, 1, -1), &p.districts[2]);
  EXPECT_EQ(&districtAt(p, p.districts[2].id, 1), &p.districts[0]);
  EXPECT_EQ(&districtAt(p, 1, 7), &p.districts[1]);
  EXPECT_EQ(&districtAt(p, p.districts[1].id, -6), &p.districts[1]);
  EXPECT_THROW(districtAt(p, p.districts[1].id - 1), std::invalid_argument);
  EXPECT_THROW(districtAt(Plan{}, 1), std::invalid_argument);
}

TEST(MetroCamera, EachDistrictFitsItsOwnFrameAndStreetFooting) {
  auto p = plan(study("guangzhou"));
  SpatialIndex index(p);
  auto whole = overviewFrame(p, nullptr, 1.6, true);
  bool core{}, industry{}, satellite{}, village{}, farm{};
  for (const auto &d : p.districts) {
    SCOPED_TRACE(d.id);
    auto &selected = districtAt(p, d.id);
    ASSERT_EQ(&selected, &d);
    ASSERT_EQ(&p.districts.at(p.centers.at(selected.center).district), &d);
    auto frame = overviewFrame(p, &selected, 1.6, true);
    ASSERT_LT(frame.range, whole.range);
    ASSERT_GT(frame.range, 0.);
    for (const auto &edge : d.boundary)
      for (auto q : edge) {
        EXPECT_LT(std::abs(q.x - frame.target.x), .8 * frame.range);
        EXPECT_LT(std::abs(q.y - frame.target.y), .5 * frame.range);
      }
    auto stand = streetStand(p, index, selected.center, true);
    auto cell = index.locate(p, stand.at);
    ASSERT_NE(cell, none);
    ASSERT_EQ(&p.districts.at(p.cells[cell].district), &d);
    auto road = std::ranges::find(p.streets, stand.street, &Street::id);
    ASSERT_NE(road, p.streets.end());
    EXPECT_EQ(road->crossing, Crossing::Surface);
    EXPECT_EQ(&p.districts.at(p.cells[road->cell].district), &d);
    EXPECT_NEAR(glm::length(stand.forward), 1., 1.e-12);
    core |= d.role == Function::Core;
    industry |= d.role == Function::Industry;
    satellite |= d.role == Function::Satellite;
    village |= d.role == Function::Village;
    farm |= d.role == Function::Agriculture;
  }
  EXPECT_TRUE(core && industry && satellite && village && farm);
}

TEST(MetroCamera, LongDistrictFlightsShowTheGroundAndAcceptRedirects) {
  Shot village{{-33000., 17700., 9.86}, 3.1, -.135, 1.86, 1.16, 8.};
  Shot farm{{-16300., -42150., 18.86}, -3.1, -.135, 1.86, 1.16, 17.};
  Flight trip(village, farm);
  auto crossing = trip.sample(.5);
  EXPECT_LT(crossing.forward().z, -.7);
  EXPECT_GT(crossing.range, 5000.);
  EXPECT_LT(glm::distance(village.eye, trip.sample(.01).eye), .1);
  EXPECT_LT(glm::distance(farm.eye, trip.sample(.99).eye), .1);
  EXPECT_EQ(trip.sample(1.).eye, farm.eye);
  Flight reverse(crossing, village);
  auto previous = reverse.advance(0.);
  EXPECT_EQ(previous.eye, crossing.eye);
  EXPECT_EQ(previous.forward(), crossing.forward());
  for (unsigned i = 1; i <= 360; ++i) {
    auto now = reverse.sample(i / 360.);
    EXPECT_GT(glm::dot(now.forward(), previous.forward()), .999);
    EXPECT_GT(now.eye.z, now.datum + 1.7);
    if (now.eye.z - now.datum < 200.) {
      EXPECT_EQ(Point(now.eye), Point(village.eye));
    }
    previous = now;
  }
  EXPECT_EQ(previous.eye, village.eye);
  EXPECT_EQ(previous.forward(), village.forward());
}

TEST(MetroCamera, StreetHopsEaseEvenAtTheMaximumFrameInterval) {
  Shot start{{0., 0., 401.86}, .1, -.135, 1.86, 1.16, 400.};
  for (double distance : {500., 2000., 10000., 80000.}) {
    Shot end{{distance, 0., 1.86}, .4, -.135, 1.86, 1.16, 0.};
    Flight f(start, end);
    auto first = f.advance(.05);
    auto last = f.sample(1. - .05 / f.duration);
    EXPECT_LT(glm::distance(first.eye, start.eye), .1) << distance;
    EXPECT_LT(glm::distance(last.eye, end.eye), .1) << distance;
    EXPECT_GT(first.eye.z, start.eye.z);
    EXPECT_GT(last.eye.z, end.eye.z);
  }
}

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
    if (!steps || f.arrived()) {
      EXPECT_LT(shift, 1.);
    }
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

TEST(MetroCamera, OrthographicToStreetMaintainsScaleAndCanReverse) {
  Shot top{{500., -1400., 91400.}, 0., 1.57079, 91000., .97, 400.};
  Shot street{{230., 741., 351.9}, -1.13, -.135, 1.9, 1.16, 350.};
  auto start = top.perspective();
  auto width = [](const Shot &s) {
    return 2. * (s.eye.z - s.datum) * std::tan(.5 * s.fov);
  };
  EXPECT_NEAR(width(start), top.range, .001);
  EXPECT_NEAR(glm::distance(top.eye + top.forward() * top.range,
                            start.eye + start.forward() * start.range),
              0., .001);
  Flight down(start, street), up(street, start);
  EXPECT_GT(down.duration, 6.);
  EXPECT_DOUBLE_EQ(up.duration, down.duration);
  EXPECT_THROW(down.sample(NAN), std::invalid_argument);
  EXPECT_EQ(down.sample(-1.).eye, start.eye);
  EXPECT_EQ(down.sample(1.5).eye, street.eye);
  double previous = width(start);
  for (unsigned i = 1; i <= 300; ++i) {
    auto t = i / 300.;
    auto a = down.sample(t), b = up.sample(1. - t);
    ASSERT_NEAR(glm::distance(a.eye, b.eye), 0., 1.e-6);
    ASSERT_NEAR(glm::distance(a.forward(), b.forward()), 0., 1.e-8);
    ASSERT_NEAR(a.fov, b.fov, 1.e-8);
    ASSERT_LE(width(a), previous);
    ASSERT_GT(width(a), .955 * previous);
    ASSERT_GT(a.eye.z, a.datum + 1.7);
    if (a.eye.z - a.datum < 200.) {
      ASSERT_EQ(Point(a.eye), Point(street.eye));
    }
    previous = width(a);
  }
  EXPECT_DOUBLE_EQ(previous, width(street));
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

TEST(MetroCamera, FringeFollowsTheAllocatedFarmLegsAndConnectedStreets) {
  EXPECT_THROW(Fringe{Plan{}}, std::invalid_argument);
  for (auto key : {"guangzhou", "xiangzhou", "nanning"}) {
    SCOPED_TRACE(key);
    auto p = plan(study(key));
    Fringe route(p);
    ASSERT_EQ(p.cells.at(route.field).pattern, Pattern::Farmland);
    ASSERT_EQ(p.cells.at(route.field).farmService, route.service);
    auto marketType = p.cells.at(route.service).pattern;
    ASSERT_TRUE(marketType == Pattern::Village || marketType == Pattern::Farm);
    ASSERT_TRUE(p.cells.at(route.urban).urban());
    unsigned node = p.cells[route.field].node;
    size_t steps = 0;
    for (auto i = route.field; i != route.service;
         i = p.cells.at(i).farmParent) {
      auto leg = std::ranges::find(p.farmLegs, i, &FarmLeg::cell);
      ASSERT_NE(leg, p.farmLegs.end());
      for (auto street : leg->streets)
        ASSERT_EQ(route.streets.at(steps++), street);
    }
    double distance = 0.;
    for (size_t i = 0; i < route.streets.size(); ++i) {
      if (i == steps) {
        EXPECT_EQ(node, p.cells[route.service].node);
        EXPECT_DOUBLE_EQ(distance, route.haul);
      }
      auto &s = p.streets.at(route.streets[i]);
      ASSERT_TRUE(s.a == node || s.b == node);
      ASSERT_TRUE(s.crossing == Crossing::Surface ||
                  (i >= steps && s.crossing == Crossing::RiverBridge));
      node = s.a == node ? s.b : s.a;
      distance += glm::distance(p.nodes[s.a].point, p.nodes[s.b].point);
    }
    EXPECT_GT(route.distance, route.haul);
    EXPECT_DOUBLE_EQ(distance, route.distance);
    EXPECT_EQ(node, p.cells[route.urban].node);

    SpatialIndex index(p);
    SurveySurface surface(p);
    auto shot = [&](const Fringe &trip, double t) {
      return trip.sample(p, index, surface, t);
    };
    std::ranges::reverse(p.farmLegs);
    Fringe replay(p);
    ASSERT_EQ(replay.streets, route.streets);
    EXPECT_THROW(shot(route, NAN), std::invalid_argument);
    auto last = shot(route, 0.);
    glm::dvec3 velocity{};
    unsigned previous = none;
    Page page;
    bool market = false;
    for (unsigned i = 0; i <= 360; ++i) {
      SCOPED_TRACE(i);
      auto s = shot(route, i / 360.);
      auto repeated = shot(replay, i / 360.);
      ASSERT_EQ(s.eye, repeated.eye);
      ASSERT_EQ(s.forward(), repeated.forward());
      auto q = Point(s.eye) * (p.world.radius / (p.world.radius + s.eye.z));
      auto cell = index.locate(p, q);
      ASSERT_NE(cell, none);
      if (!i) {
        EXPECT_EQ(cell, route.field);
      }
      if (i == 360) {
        EXPECT_EQ(cell, route.urban);
      }
      market |= cell == route.service;
      if (cell != previous) {
        previous = cell;
        page = generate(p, cell);
      }
      for (const auto &lot : page.lots) {
        auto &b = lot.building;
        auto &f = b.footprint;
        auto uv =
            glm::inverse(glm::dmat2(f[1] - f[0], f[3] - f[0])) * (q - f[0]);
        if (glm::clamp(uv, -.1, 1.1) == uv) {
          ASSERT_GT(s.eye.z, project(p, q, b.base + b.height).z + 2.);
        }
      }
      double floor = project(p, q, surface.height(p, cell, q)).z;
      ASSERT_NEAR(s.datum, floor, 1.e-6);
      double altitude = s.eye.z - floor;
      ASSERT_GT(altitude, 35.);
      if (cell == route.service || !i || i == 360) {
        ASSERT_LT(altitude, 200.);
      }
      auto delta = s.eye - last.eye;
      ASSERT_LT(glm::length(delta), .3 * altitude);
      ASSERT_LT(glm::length(delta - velocity), .08 * altitude);
      ASSERT_GT(glm::dot(s.forward(), last.forward()), .999);
      velocity = delta;
      last = s;
    }
    EXPECT_TRUE(market);
    auto leg = std::ranges::find(p.farmLegs, route.field, &FarmLeg::cell);
    ASSERT_NE(leg, p.farmLegs.end());
    std::swap(leg->streets.front(), leg->streets.back());
    EXPECT_THROW(Fringe{p}, std::invalid_argument);
    std::swap(leg->streets.front(), leg->streets.back());
    EXPECT_EQ(Fringe{p}.streets, route.streets);
  }
}
} // namespace
} // namespace omg::city::metro
