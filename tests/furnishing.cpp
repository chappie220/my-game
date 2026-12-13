#include "engine/settlement/furnishing.hpp"
#include "engine/physics/interior_motion.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <limits>

namespace omg::city::home {
namespace {
constexpr std::array functions{
    Purpose::Living, Purpose::Bedroom, Purpose::Kitchen, Purpose::Study,
    Purpose::Bath,   Purpose::Shop,    Purpose::Office};

Plan sample(Purpose purpose, Point size = {3.9, 5.3}, bool right = true) {
  Plan p;
  p.building = 947;
  Vec o{3.317, 5.274, 3.2};
  p.rooms.push_back({17, 1, purpose, {o, o + Vec(size, 2.8)}});
  Vec c = o + Vec{right ? -.05 : size.x + .05, size.y * .41, 0};
  p.doors.push_back(
      {19, 15, 17, {c - Vec(.03, .5, 0), c + Vec(.03, .5, 2.27)}, {0, 1}});
  unsigned n = std::max(1u, unsigned(size.y / 2.3));
  for (unsigned k = 0; k < n; ++k) {
    Vec b = o + Vec{right ? size.x + .175 : -.175, size.y * (k + .5) / n, 1.};
    p.windows.push_back({36 + k,
                         17,
                         right ? 1u : 3u,
                         {b - Vec(.175, .513, 0), b + Vec(.175, .513, 1.52)},
                         true});
  }
  for (unsigned wall : {0u, 2u}) {
    Vec b = o + Vec{.5 * size.x, wall ? size.y + .175 : -.175, 1.};
    p.windows.push_back({21 + wall,
                         17,
                         wall,
                         {b - Vec(.49, .175, 0), b + Vec(.49, .175, 1.52)},
                         true});
  }
  return p;
}

void checkGeometry(const Fitout &f, const Room &r) {
  auto &m = f.mesh;
  ASSERT_EQ(m.subsets.size(), 1);
  ASSERT_EQ(m.subsets.front().count, m.indices.size());
  EXPECT_LT(m.vertices.size() * sizeof(Vertex) +
                m.indices.size() * sizeof(unsigned),
            420u * 1024);
  EXPECT_TRUE(glm::all(
      glm::greaterThanEqual(Vec(m.bounds.minimum), r.clear.lo - 1.e-5)))
      << m.bounds.minimum.x << ' ' << m.bounds.minimum.y << ' '
      << m.bounds.minimum.z;
  EXPECT_TRUE(
      glm::all(glm::lessThanEqual(Vec(m.bounds.maximum), r.clear.hi + 1.e-5)))
      << m.bounds.maximum.x << ' ' << m.bounds.maximum.y << ' '
      << m.bounds.maximum.z;
  for (auto &v : m.vertices) {
    if (std::abs(glm::length(v.normal) - 1) > 1.e-5 ||
        std::abs(glm::length(glm::vec3(v.tangent)) - 1) > 1.e-5 ||
        std::abs(glm::dot(v.normal, glm::vec3(v.tangent))) > 1.e-5)
      FAIL() << "non-orthonormal vertex basis";
    if (!(v.metalRough.x <= -2 &&
          v.metalRough.x >= -2 - float(Finish::Luminous) &&
          v.metalRough.y > 0 && v.metalRough.y <= 1))
      FAIL() << "unexpected finish code";
  }
  for (size_t i = 0; i < m.indices.size(); i += 3) {
    auto &a = m.vertices.at(m.indices[i]), &b = m.vertices.at(m.indices[i + 1]),
         &c = m.vertices.at(m.indices[i + 2]);
    auto n = glm::cross(b.position - a.position, c.position - a.position);
    if (!(glm::dot(n, a.normal + b.normal + c.normal) > 1.e-12f))
      FAIL() << "degenerate or inverted triangle " << i / 3 << ": "
             << a.position.x << ' ' << a.position.y << ' ' << a.position.z;
  }
}

TEST(Furnishing, GeometryAndCollidersStayInsideBothHandedRooms) {
  constexpr Point sizes[] = {
      {1.15, 1.45},  {1.3, 1.45},  {1.36, 4.2},  {1.57, 4.6},
      {1.63, 4.72},  {1.68, 3.1},  {1.78, 4.11}, {1.65, 3.2},
      {1.9, 2.4},    {2.1, 3.},    {2.23, 3.39}, {2.989, 4.2},
      {3.06, 3.572}, {3.63, 3.91}, {3.9, 5.3},   {7.3, 9.2}};
  for (auto size : sizes)
    for (bool right : {false, true})
      for (auto use : functions) {
        SCOPED_TRACE(testing::Message()
                     << size.x << " x " << size.y << ", " << right
                     << ", purpose " << unsigned(use));
        auto p = sample(use, size, right);
        auto &r = p.rooms.front();
        for (unsigned open : {0, 1}) {
          if (open)
            p.windows.clear();
          auto f = furnish(p, r);
          ASSERT_FALSE(f.obstacles.empty());
          ASSERT_NO_FATAL_FAILURE(checkGeometry(f, r));
          for (auto &b : f.obstacles) {
            EXPECT_TRUE(
                glm::all(glm::greaterThanEqual(b.lo, r.clear.lo - 1.e-7)));
            EXPECT_TRUE(glm::all(glm::lessThanEqual(b.hi, r.clear.hi + 1.e-7)));
            EXPECT_TRUE(glm::all(glm::greaterThan(b.size(), Vec(0))));
            EXPECT_GE(right ? b.lo.x - r.clear.lo.x : r.clear.hi.x - b.hi.x,
                      .82 - 1.e-7);
            for (auto &other : f.obstacles)
              if (&other != &b) {
                auto overlap =
                    glm::min(b.hi, other.hi) - glm::max(b.lo, other.lo);
                EXPECT_FALSE(glm::all(glm::greaterThan(overlap, Vec(1.e-6))));
              }
          }
        }
      }
}

// Independent 8 cm clearance grid for the generated furniture, with an
// eye-height reach check from positions connected to the entrance.
TEST(Furnishing, DoorLaneLeadsWithinReachOfEachOperableWindow) {
  constexpr Point sizes[] = {{1.15, 3.2}, {1.65, 4.36}, {2.51, 2.4},
                             {2.67, 5.3}, {3.76, 2.4},  {4.03, 5.1},
                             {6.47, 6.2}};
  for (auto size : sizes)
    for (bool right : {false, true})
      for (auto use : functions) {
        auto p = sample(use, size, right);
        auto &r = p.rooms.front();
        auto f = furnish(p, r);
        auto lo = Point(r.clear.lo) + bodyRadius,
             hi = Point(r.clear.hi) - bodyRadius;
        unsigned nx = unsigned(std::ceil((hi.x - lo.x) / .08)) + 1;
        unsigned ny = unsigned(std::ceil((hi.y - lo.y) / .08)) + 1;
        std::vector<bool> seen(nx * ny), reached(p.windows.size());
        std::vector<unsigned> queue;
        auto d = p.doors.front().closed.center();
        auto j = unsigned(std::round((d.y - lo.y) / (hi.y - lo.y) * (ny - 1)));
        queue.push_back(j * nx + (right ? 0 : nx - 1));
        for (size_t head = 0; head < queue.size(); ++head) {
          auto i = queue[head];
          if (seen[i])
            continue;
          seen[i] = true;
          Point point = glm::mix(
              lo, hi,
              Point{double(i % nx) / (nx - 1), double(i / nx) / (ny - 1)});
          if (std::ranges::any_of(f.obstacles, [&](auto &b) {
                return glm::distance(
                           glm::clamp(point, Point(b.lo), Point(b.hi)), point) <
                       bodyRadius;
              }))
            continue;
          Vec eye{point, r.clear.lo.z + 1.62};
          for (size_t k = 0; k < p.windows.size(); ++k) {
            if (glm::distance(p.windows[k].opening.center(), eye) <= 1.90)
              reached[k] = true;
          }
          if (i % nx)
            queue.push_back(i - 1);
          if ((i % nx) + 1 < nx)
            queue.push_back(i + 1);
          if (i >= nx)
            queue.push_back(i - nx);
          if (i + nx < nx * ny)
            queue.push_back(i + nx);
        }
        EXPECT_EQ(std::ranges::count(reached, false), 0)
            << "Unreachable window in " << unsigned(use) << " at " << size.x
            << " x " << size.y << ", right=" << right;
      }
}

bool sameVertex(const Vertex &a, const Vertex &b) {
  return a.position == b.position && a.normal == b.normal &&
         a.albedo == b.albedo && a.tangent == b.tangent &&
         a.metalRough == b.metalRough && a.uv == b.uv;
}

TEST(Furnishing, RebuildDoesNotDependOnNeighborOrderOrMutableRandomState) {
  for (auto use : functions) {
    auto p = sample(use);
    auto r = p.rooms.front();
    auto a = furnish(p, r);
    auto alternate = p;
    bool varied = false;
    for (Id id : {378, 458, 197, 803}) {
      alternate.building = id;
      auto changed = furnish(alternate, r);
      EXPECT_EQ(a.obstacles, changed.obstacles);
      varied |= !std::ranges::equal(a.mesh.vertices, changed.mesh.vertices,
                                    sameVertex);
    }
    EXPECT_TRUE(varied) << "no seed variants for " << unsigned(use);
    std::ranges::reverse(p.windows);
    auto b = furnish(p, r);
    EXPECT_EQ(a.obstacles, b.obstacles);
    EXPECT_EQ(a.mesh.indices, b.mesh.indices);
    EXPECT_TRUE(
        std::ranges::equal(a.mesh.vertices, b.mesh.vertices, sameVertex));
  }
}

TEST(Furnishing, HallAndUnsafeDimensionsDoNotPublishInvalidMeshes) {
  auto p = sample(Purpose::Hall);
  Room room = p.rooms.front();
  EXPECT_TRUE(furnish(p, room).mesh.vertices.empty());
  room.purpose = Purpose::Living;
  room.clear.hi.x = room.clear.lo.x + 1.04;
  EXPECT_TRUE(furnish(p, room).obstacles.empty());
  room.clear.hi.y = room.clear.lo.y;
  EXPECT_THROW(furnish(p, room), std::invalid_argument);
  room.clear.hi.y = std::numeric_limits<double>::quiet_NaN();
  EXPECT_THROW(furnish(p, room), std::invalid_argument);
}
} // namespace
} // namespace omg::city::home
