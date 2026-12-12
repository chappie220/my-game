#include "engine/settlement/stream.hpp"
#include "game/runtime/home_mesh.hpp"
#include <algorithm>
#include <gtest/gtest.h>

namespace omg::city::home {
namespace {
Plan smallHouse() {
  Plan p;
  p.building = 10098;
  p.thickness = .24;
  p.powered = true;
  Box inside{{.24, .24, 0.}, {7.76, 7.76, 2.96}};
  p.levels = {{1, inside}, {2, inside.translated({0., 0., 3.16})}};
  p.rooms = {{3, 0, Purpose::Hall, {{2.8, .24, 0.}, {5.2, 7.76, 2.96}}},
             {4, 0, Purpose::Living, {{.24, .24, 0.}, {2.66, 7.76, 2.96}}}};
  auto &entrance = p.doors.emplace_back();
  entrance.id = 5;
  entrance.to = 3;
  entrance.closed = {{3.29, .06, .012}, {4.71, .104, 2.37}};
  p.windows = {{6, 4, 0, {{.7, 0., 1.}, {2.1, .24, 2.59}}, true}};
  return p;
}

bool contains(const Mesh &mesh, Finish type) {
  return std::ranges::any_of(mesh.vertices, [=](const Vertex &v) {
    return v.metalRough.x == finish(type, 1.f).x;
  });
}

TEST(HomeDetails, StreetNumberAndPowerComeFromTheAddress) {
  auto p = smallHouse();
  Building b{};
  b.id = p.building;
  b.designSeed = 3;
  auto original = architecturalDetails(p, b, 0);
  ASSERT_TRUE(contains(original, Finish::Luminous));
  ASSERT_TRUE(contains(original, Finish::Linen));
  b.id = p.building = 98;
  auto same = architecturalDetails(p, b, 0);
  EXPECT_EQ(original.indices, same.indices);
  ASSERT_EQ(original.vertices.size(), same.vertices.size());
  for (size_t i = 0; i < same.vertices.size(); ++i) {
    auto &a = original.vertices[i], &c = same.vertices[i];
    ASSERT_EQ(a.position, c.position);
    ASSERT_EQ(a.normal, c.normal);
    ASSERT_EQ(a.albedo, c.albedo);
  }
  b.id = p.building = 11;
  auto different = architecturalDetails(p, b, 0);
  EXPECT_NE(original.indices.size(), different.indices.size());
  p.powered = false;
  auto dark = architecturalDetails(p, b, 0);
  EXPECT_FALSE(contains(dark, Finish::Luminous));
  EXPECT_EQ(different.indices, dark.indices);
  EXPECT_TRUE(architecturalDetails(p, b, 1).indices.empty());
}

TEST(HomeDetails, InvalidInputsNeverPublishPartialMesh) {
  auto p = smallHouse();
  Building b{};
  EXPECT_THROW(architecturalDetails(p, b, 0), std::invalid_argument);
  b.id = p.building;
  EXPECT_THROW(architecturalDetails(p, b, 2), std::invalid_argument);
  p.windows.front().wall = 4;
  EXPECT_THROW(architecturalDetails(p, b, 0), std::invalid_argument);
  p.windows.front().wall = 0;
  p.windows.front().opening.lo.z = NAN;
  EXPECT_THROW(architecturalDetails(p, b, 0), std::invalid_argument);
  p.doors.clear();
  EXPECT_THROW(architecturalDetails(p, b, 0), std::invalid_argument);
}

std::vector<Box> paths(const Plan &plan, unsigned floor) {
  std::vector<Box> clear;
  auto &level = plan.levels[floor].inside;
  for (auto &d : plan.doors) {
    if (d.closed.lo.z < level.lo.z - .001 || d.closed.lo.z > level.hi.z)
      continue;
    auto [l, h] = d.closed;
    if (d.from) {
      auto x = d.closed.center().x;
      clear.push_back(
          {{x - .12, l.y - .08, level.lo.z}, {x + .12, h.y + .08, h.z + .095}});
    } else {
      clear.push_back({{l.x - .15, -.2, level.lo.z},
                       {h.x + .15, plan.thickness + .06, h.z + .15}});
    }
  }
  for (auto &w : plan.windows) {
    auto b = w.opening;
    if (b.lo.z < level.lo.z || b.hi.z > level.hi.z)
      continue;
    clear.push_back(b);
    // Include hand clearance at the latch and a central view cone.
    auto u = w.wall % 2;
    auto margin = b.size()[u] * .2;
    b.lo[u] += margin;
    b.hi[u] -= margin;
    b.lo[1 - u] -= .14;
    b.hi[1 - u] += .14;
    b.hi.z -= .21;
    clear.push_back(b);
  }
  for (auto &room : plan.rooms) {
    if (room.floor != floor)
      continue;
    auto props = furnish(plan, room);
    clear.insert(clear.end(), props.obstacles.begin(), props.obstacles.end());
  }
  return clear;
}

TEST(HomeDetails, SurveyedStoreysPreserveSashesDoorCasingsAndFurniture) {
  Request req;
  req.config = scenario("plain");
  req.config.world.seed = 74821;
  auto s = generate(req);
  unsigned count{};
  for (auto &b : s.buildings) {
    auto plan = layout(b, s.utilities, std::cref(*s.grid));
    ASSERT_TRUE(plan);
    for (unsigned k = 0; k < b.floors; ++k) {
      SCOPED_TRACE(testing::Message() << b.id << " floor " << k);
      auto mesh = architecturalDetails(*plan, b, k);
      EXPECT_EQ(contains(mesh, Finish::Luminous), !k && plan->powered);
      if (mesh.indices.empty())
        continue;
      ASSERT_EQ(mesh.subsets.size(), 1u);
      EXPECT_EQ(mesh.indices.size(), mesh.subsets.front().count);
      auto &level = plan->levels[k].inside;
      EXPECT_GE(mesh.bounds.minimum.z, level.lo.z - 1.e-5);
      EXPECT_LE(mesh.bounds.maximum.z, level.hi.z + 1.e-5);
      auto free = paths(*plan, k);
      for (size_t i = 0; i < mesh.indices.size(); i += 3) {
        auto &a = mesh.vertices.at(mesh.indices[i]),
             &v = mesh.vertices.at(mesh.indices[i + 1]),
             &c = mesh.vertices.at(mesh.indices[i + 2]);
        auto normal =
            glm::cross(v.position - a.position, c.position - a.position);
        if (!(glm::dot(normal, a.normal + v.normal + c.normal) > 1.e-12f))
          FAIL() << "invalid normals on triangle " << i / 3;
        auto lo = Vec(glm::min(a.position, glm::min(v.position, c.position)));
        auto hi = Vec(glm::max(a.position, glm::max(v.position, c.position)));
        for (auto &region : free)
          if (glm::all(glm::greaterThan(hi, region.lo + 1.e-5)) &&
              glm::all(glm::lessThan(lo, region.hi - 1.e-5)))
            FAIL() << "obstructed region on triangle " << i / 3;
      }
      ++count;
    }
  }
  EXPECT_GT(count, s.buildings.size());
}
} // namespace
} // namespace omg::city::home
