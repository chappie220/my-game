#include "game/runtime/home_garden.hpp"
#include "engine/physics/interior_motion.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <limits>

namespace omg::city::home {
namespace {
Snapshot town(std::string_view name) {
  Request request;
  request.config = scenario(name);
  request.config.world.seed = 74821;
  return generate(request);
}

// Barycentric height in the same survey triangles used by the street mesh.
// Use world coordinates here, independent of the local garden generator.
double walkHeight(Point q, Point start, Point end, const Grid &grid) {
  auto length = glm::distance(start, end);
  auto dir = (end - start) / length;
  auto side = Point{-dir.y, dir.x};
  auto n = std::ceil(length / 2.);
  auto along = glm::dot(q - start, dir) * n / length;
  auto k = std::clamp(std::floor(along), 0., n - 1.);
  double u = .5 + glm::dot(q - start, side) / 1.91, v = along - k;
  auto a = glm::mix(start, end, k / n), b = glm::mix(start, end, (k + 1.) / n);
  return approachLift + (1. - std::max(u, v)) * grid(a - .955 * side).height +
         std::abs(u - v) *
             grid(u > v ? a + .955 * side : b - .955 * side).height +
         std::min(u, v) * grid(b + .955 * side).height;
}

void checkApproach(const Plan &p, const Building &b, const Parcel &lot,
                   const Grid &grid, const Fitout &result) {
  auto world = [&](Point q) { return Point(p.world(Vec(q, 0.))); };
  auto axis = glm::normalize(lot.boundary[1] - lot.boundary[0]);
  auto start = lot.access + .8 * Point(axis.y, -axis.x);
  auto access = p.local(Vec(lot.access, 0.)).x;
  auto door = p.doors.front().closed.center().x;
  auto lo = std::min(access, door), hi = std::max(access, door);
  auto &mesh = result.mesh;
  ASSERT_FALSE(mesh.indices.empty());
  ASSERT_FALSE(mesh.subsets.empty());
  EXPECT_LE(mesh.vertices.capacity() * sizeof(Vertex) +
                mesh.indices.capacity() * sizeof(unsigned),
            1536u * 1024u);
  EXPECT_LT(mesh.bounds.maximum.y, -.18f);
  // Every vertex, including the edge of the crown, belongs to this parcel.
  for (size_t i = 0; i < lot.boundary.size(); ++i) {
    auto a = lot.boundary[i],
         e = lot.boundary[(i + 1) % lot.boundary.size()] - a;
    Point normal{-e.y, e.x};
    ASSERT_TRUE(std::ranges::all_of(mesh.vertices, [&](const Vertex &v) {
      return glm::dot(world(Point(v.position)) - a, normal) > 0.;
    }));
  }
  for (auto &box : result.obstacles) {
    EXPECT_TRUE(box.hi.x <= lo - 1.15 || box.lo.x >= hi + 1.15);
    EXPECT_LT(box.hi.y, -.22);
    EXPECT_GE(box.lo.y, -2.68);
    for (double x : {box.lo.x, box.hi.x})
      for (double y : {box.lo.y, box.hi.y}) {
        auto h = grid(world({x, y})).height - p.origin.z;
        EXPECT_LT(box.lo.z, h);
        EXPECT_GT(box.hi.z, h);
      }
  }
  size_t tiles = 0;
  for (size_t i = 0; i < mesh.indices.size(); i += 3) {
    auto a = Vec(mesh.vertices.at(mesh.indices[i]).position);
    auto v = Vec(mesh.vertices.at(mesh.indices[i + 1]).position);
    auto w = Vec(mesh.vertices.at(mesh.indices[i + 2]).position);
    auto middle = (a + v + w) / 3.;
    auto area = glm::cross(v - a, w - a);
    if (!(glm::length(area) > 0.))
      FAIL() << "degenerate triangle " << i / 3;
    if (middle.x < lo - .955 || middle.x > hi + .955)
      continue;
    ++tiles;
    ASSERT_GT(area.z, 0.);
    auto h = walkHeight(world(Point(middle)), start, b.entrance, grid);
    EXPECT_NEAR(middle.z + p.origin.z, h + .003, 1.e-5);
  }
  EXPECT_GT(tiles, 0u);
}

TEST(HomeGarden, SurveyedParcelsStayClearFromFrontageToPorch) {
  unsigned plans = 0, beds = 0, bare = 0;
  for (auto name : {"plain", "hills", "bay", "coast", "mountain", "valley",
                    "cold", "irregular", "flood"}) {
    SCOPED_TRACE(name);
    auto s = town(name);
    ASSERT_TRUE(s.grid);
    ASSERT_TRUE(s.site.chosen);
    auto climate = s.site.candidates.at(*s.site.chosen);
    for (auto &b : s.buildings) {
      SCOPED_TRACE(b.id);
      auto p = layout(b, s.utilities, std::cref(*s.grid));
      if (!p)
        continue;
      auto lot = std::ranges::find(s.parcels, b.parcel, &Parcel::id);
      ASSERT_NE(lot, s.parcels.end());
      auto fit =
          garden(*p, b, *lot, *s.grid, climate.temperature, s.site.wetness);
      checkApproach(*p, b, *lot, *s.grid, fit);
      ++plans;
      beds += !fit.obstacles.empty();
      bare += fit.obstacles.empty();
    }
  }
  EXPECT_GT(plans, 200u);
  EXPECT_GT(beds, plans * 4 / 5);
  EXPECT_GT(bare, 0u);
}

TEST(HomeGarden, ServiceBayOffAxisApproachAndPhysicalContact) {
  auto s = town("plain");
  ASSERT_FALSE(s.buildings.empty());
  auto b = s.buildings.front();
  auto p = layout(b, s.utilities, std::cref(*s.grid)).value();
  auto source = std::ranges::find(s.parcels, b.parcel, &Parcel::id);
  ASSERT_NE(source, s.parcels.end());
  auto lot = *source;
  auto world = [&](double x, double y) { return Point(p.world({x, y, 0.})); };
  double x = p.doors.front().closed.center().x;
  lot.access += 1.53 * p.x;
  b.serviceBay = {world(x + 2.61, -2.88), world(x + 6., -2.88),
                  world(x + 6., -.1), world(x + 2.61, -.1)};
  auto fit = garden(p, b, lot, *s.grid, 292., .2);
  checkApproach(p, b, lot, *s.grid, fit);
  ASSERT_EQ(fit.obstacles.size(), 1u);
  auto &box = fit.obstacles.front();
  EXPECT_LT(box.hi.x, x);
  EXPECT_LT(fit.mesh.bounds.maximum.x, x + 2.61);
  std::vector<double> doors(p.doors.size(), 1.);
  Collision collision{p, fit.obstacles, doors, [&](Point q) {
                        return (*s.grid)(world(q.x, q.y)).height - p.origin.z +
                               approachLift;
                      }};
  Point street{x, -3.2};
  auto feet = walk(collision, {street, collision.outside(street)}, {0., 4.});
  EXPECT_NEAR(feet.y, .8, 1.e-6);
  auto y = box.center().y;
  auto stopped = walk(collision, {x, y, collision.outside({x, y})}, {-5., 0.});
  EXPECT_NEAR(stopped.x, box.hi.x + bodyRadius, 1.e-6);
  lot.access = world(x, -.66);
  auto narrow = garden(p, b, lot, *s.grid, 292., .2);
  EXPECT_TRUE(narrow.obstacles.empty());
  EXPECT_TRUE(narrow.mesh.indices.empty());
  ++lot.id;
  EXPECT_THROW(garden(p, b, lot, *s.grid, 292., .2), std::invalid_argument);
}

TEST(HomeGarden, ClimateResponseIsContinuousAndStableAfterReload) {
  auto s = town("plain");
  ASSERT_FALSE(s.buildings.empty());
  auto &b = s.buildings.front();
  auto p = layout(b, s.utilities, std::cref(*s.grid)).value();
  auto lot = std::ranges::find(s.parcels, b.parcel, &Parcel::id);
  ASSERT_NE(lot, s.parcels.end());
  auto make = [&](double t, double wet) {
    return garden(p, b, *lot, *s.grid, t, wet);
  };
  auto cool = make(266., .15), mild = make(281., .15),
       near = make(281.001, .15001), warm = make(296., .15),
       wet = make(296., .46), reload = make(281., .15);
  EXPECT_EQ(cool.obstacles, wet.obstacles);
  EXPECT_EQ(cool.mesh.indices, wet.mesh.indices);
  EXPECT_LT(cool.mesh.bounds.maximum.z + .15f, mild.mesh.bounds.maximum.z);
  EXPECT_LT(mild.mesh.bounds.maximum.z + .15f, warm.mesh.bounds.maximum.z);
  EXPECT_EQ(mild.mesh.indices, reload.mesh.indices);
  ASSERT_EQ(mild.mesh.vertices.size(), reload.mesh.vertices.size());
  ASSERT_EQ(near.mesh.vertices.size(), mild.mesh.vertices.size());
  ASSERT_EQ(warm.mesh.vertices.size(), wet.mesh.vertices.size());
  double green = 0;
  for (size_t i = 0; i < mild.mesh.vertices.size(); ++i) {
    const auto &a = mild.mesh.vertices[i], &r = reload.mesh.vertices[i],
               &n = near.mesh.vertices[i];
    if (a.position != r.position || a.normal != r.normal ||
        a.albedo != r.albedo || a.uv != r.uv || a.tangent != r.tangent ||
        a.metalRough != r.metalRough)
      FAIL() << "unstable vertex " << i;
    if (glm::distance(a.position, n.position) > .0001f ||
        glm::distance(a.albedo, n.albedo) > .0001f)
      FAIL() << "climate discontinuity at " << i;
    green += wet.mesh.vertices[i].albedo.g - warm.mesh.vertices[i].albedo.g;
  }
  EXPECT_GT(green, 10.);
  EXPECT_THROW(make(std::numeric_limits<double>::infinity(), .31),
               std::invalid_argument);
}
} // namespace
} // namespace omg::city::home
