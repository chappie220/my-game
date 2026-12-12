#include "engine/settlement/furnishing_items.hpp"
#include "engine/settlement/stream.hpp"
#include "game/runtime/home_mesh.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <numbers>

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

Mesh entrance(const Plan &p, const Building &b) {
  Mesh mesh;
  detail::appendEntrance(mesh, p, b);
  if (!mesh.indices.empty())
    mesh.finalize();
  return mesh;
}

TEST(HomeDetails, StreetNumberAndPowerComeFromTheAddress) {
  auto p = smallHouse();
  Building b{};
  b.id = p.building;
  b.designSeed = 3;
  auto original = entrance(p, b);
  ASSERT_TRUE(contains(original, Finish::Luminous));
  auto rooms = architecturalDetails(p, b, 0);
  ASSERT_TRUE(contains(rooms, Finish::Linen));
  EXPECT_FALSE(contains(rooms, Finish::Luminous));
  EXPECT_FALSE(contains(original, Finish::Linen));
  b.id = p.building = 98;
  auto same = entrance(p, b);
  EXPECT_EQ(original.indices, same.indices);
  ASSERT_EQ(original.vertices.size(), same.vertices.size());
  for (size_t i = 0; i < same.vertices.size(); ++i) {
    auto &a = original.vertices[i], &c = same.vertices[i];
    ASSERT_EQ(a.position, c.position);
    ASSERT_EQ(a.normal, c.normal);
    ASSERT_EQ(a.albedo, c.albedo);
  }
  b.id = p.building = 11;
  auto different = entrance(p, b);
  EXPECT_NE(original.indices.size(), different.indices.size());
  p.powered = false;
  auto dark = entrance(p, b);
  EXPECT_FALSE(contains(dark, Finish::Luminous));
  EXPECT_EQ(different.indices, dark.indices);
  EXPECT_TRUE(architecturalDetails(p, b, 1).indices.empty());
}

TEST(HomeDetails, NumeralsStayInsideTheirCellsAndFaceTheVisitor) {
  constexpr double pitch = .068;
  std::array<std::vector<glm::vec3>, 10> samples;
  for (unsigned digit = 0; digit < samples.size(); ++digit) {
    SCOPED_TRACE(digit);
    Fitout out;
    craft::plaque(craft::Maker{out}, 1111 * digit, 4, pitch);
    auto &m = out.mesh;
    m.finalize();
    std::array<unsigned, 4> cells{};
    for (auto &v : m.vertices) {
      if (v.albedo != craft::china.color)
        continue;
      auto q = Vec(v.position) / pitch;
      auto cell = int(std::floor(q.x + 2.));
      ASSERT_GE(cell, 0);
      ASSERT_LT(cell, 4);
      EXPECT_LT(std::abs(q.x - (cell - 1.5)), .48);
      EXPECT_LT(std::abs(q.z), .75);
      EXPECT_LT(q.y, 0.);
      EXPECT_LT(v.normal.y, -.999f);
      ++cells[cell];
      if (cell == 0)
        samples[digit].push_back(v.position);
    }
    EXPECT_GT(cells[0], 0u);
    EXPECT_TRUE(
        std::ranges::all_of(cells, [&](auto n) { return n == cells[0]; }));
    for (unsigned j = 0; j < digit; ++j)
      EXPECT_NE(samples[digit], samples[j]);
    for (size_t i = 0; i < m.indices.size(); i += 3) {
      auto &a = m.vertices.at(m.indices[i]);
      auto &b = m.vertices.at(m.indices[i + 1]);
      auto &c = m.vertices.at(m.indices[i + 2]);
      auto n = glm::cross(b.position - a.position, c.position - a.position);
      ASSERT_GT(glm::dot(n, a.normal + b.normal + c.normal), 1.e-12f);
    }
  }
}

TEST(HomeDetails, ButtonMovesInsideTheFixedPoweredRing) {
  Shell lit, unpowered;
  craft::intercom(lit, {}, true);
  craft::intercom(unpowered, {}, false);
  ASSERT_EQ(lit.fittings.indices, unpowered.fittings.indices);
  EXPECT_EQ(lit.bell.indices, unpowered.bell.indices);
  EXPECT_TRUE(contains(lit.fittings, Finish::Luminous));
  EXPECT_FALSE(contains(unpowered.fittings, Finish::Luminous));
  EXPECT_FALSE(contains(lit.bell, Finish::Luminous));
  double bore = 1., face = 1., rim = 1.;
  for (auto &v : lit.fittings.vertices) {
    auto y = double(v.position.y);
    auto type = v.metalRough.x;
    if (type == finish(Finish::Luminous, 1.f).x)
      rim = std::min(rim, y);
    if (type == finish(Finish::Steel, 1.f).x)
      face = std::min(face, y);
    if (type == finish(Finish::Plaster, 1.f).x)
      bore = std::min(bore,
                      std::hypot(double(v.position.x), double(v.position.z)));
  }
  auto &key = lit.bell;
  key.finalize();
  // Use the inscribed radius of the 24-sided recess, even if the
  // button and the rim aren't aligned around their shared axis.
  ASSERT_LT(bore, .03);
  for (auto &v : key.vertices)
    ASSERT_LT(std::hypot(v.position.x, v.position.z),
              bore * std::cos(std::numbers::pi / 24.) - .001);
  // Inward is +Y. The marked face remains proud of the ring at full
  // stroke. The plunger stays in its guide and clears the steel backplate.
  ASSERT_LT(rim, face);
  ASSERT_LT(face, .01);
  EXPECT_LT(key.bounds.minimum.y + bellTravel, rim);
  EXPECT_GT(key.bounds.maximum.y, rim);
  EXPECT_LT(key.bounds.maximum.y + bellTravel, face - .0009);
}

TEST(HomeDetails, TheLampAndAddressStayOnTheGroundFloorFittings) {
  auto p = smallHouse();
  Building b{};
  b.id = p.building;
  auto trim = entrance(p, b);
  auto floor = buildShell(p, b, 0);
  ASSERT_TRUE(floor.sconce);
  EXPECT_NEAR(floor.sconce->x, p.doors[0].bellPosition().x, 1.e-6);
  EXPECT_LT(floor.sconce->y, trim.bounds.minimum.y);
  EXPECT_FALSE(buildShell(p, b, 1).sconce);
  // The complete pier belongs to the same immutable draw as the door
  // casing, even when all interior dressings are unloaded.
  auto &mesh = floor.fittings;
  ASSERT_EQ(mesh.subsets.size(), 1u);
  EXPECT_EQ(mesh.subsets[0].count, mesh.indices.size());
  ASSERT_GT(mesh.vertices.size(), trim.vertices.size());
  auto start = mesh.vertices.size() - trim.vertices.size();
  for (size_t i = 0; i < trim.vertices.size(); ++i)
    ASSERT_EQ(mesh.vertices[start + i].position, trim.vertices[i].position);
  EXPECT_THROW(detail::appendEntrance(mesh, p, b), std::invalid_argument);
}

TEST(HomeDetails, NarrowPiersFitASmallerAddressWithoutCoveringAWindow) {
  auto p = smallHouse();
  Building b{};
  b.id = p.building;
  auto jamb = p.doors[0].closed.lo.x;
  auto center = p.doors[0].bellPosition().x;
  // Coast, three rings, lot 1900499781451168776 has 548.931 mm.
  for (double gap : {.548931, .55, .57, .591, .74}) {
    SCOPED_TRACE(gap);
    p.windows[0].opening.hi.x = jamb - gap;
    Mesh near, far;
    auto bulb = detail::appendEntrance(near, p, b);
    ASSERT_TRUE(bulb);
    ASSERT_EQ(bulb, detail::appendEntrance(far, p, b, true));
    ASSERT_NEAR(bulb->x, center, 1.e-6);
    ASSERT_TRUE(contains(near, Finish::Luminous));
    ASSERT_TRUE(contains(near, Finish::Ceramic));
    auto span = [&](const Mesh &mesh, glm::vec3 paint) {
      double lo = center, hi = center;
      for (auto &v : mesh.vertices) {
        auto q = Vec(v.position);
        if (std::abs(q.z - 1.72) > .08 || v.albedo != paint || q.x > jamb)
          continue;
        lo = std::min(lo, q.x);
        hi = std::max(hi, q.x);
      }
      EXPECT_NEAR((hi + lo) * .5, center, 1.e-6);
      EXPECT_LE(hi, jamb - .165 + 1.e-6);
      EXPECT_GE(lo, jamb - gap + .085 - 1.e-6);
      return hi - lo;
    };
    double width = span(near, craft::brass.color);
    EXPECT_NEAR(width, span(far, craft::iron.color), 1.e-6);
    EXPECT_NEAR(width, std::min(.32912, 2. * (gap - .415)), 1.e-6);
  }
  // Below the minimum legible pitch the plate would foul the sill.
  p.windows[0].opening.hi.x = jamb - .53;
  EXPECT_FALSE(buildShell(p, b, 0).sconce);
  EXPECT_FALSE(contains(entrance(p, b), Finish::Luminous));
}

TEST(HomeDetails, StreetAndDetailedCladdingKeepTheSameStainAtEachPosition) {
  auto p = smallHouse();
  auto [left, right] = p.doors.front().closed;
  p.windows.front().opening.hi.x = left.x - .55;
  Building b{};
  b.id = p.building;
  for (unsigned design : {0u, 2u, 6u, 8u}) {
    b.designSeed = design;
    Mesh near, far;
    ASSERT_EQ(detail::appendEntrance(near, p, b),
              detail::appendEntrance(far, p, b, true));
    ASSERT_LT(far.vertices.size(), near.vertices.size());
    for (bool first : {true, false}) {
      auto width = first ? .31 : .505;
      auto start = first ? left.x - .16 - width : right.x + .16;
      auto y = first ? -.025 : -.014;
      auto n = int(std::ceil(width / (design % 3 == 2 ? .158 : .073)));
      for (int i = 0; i < n; ++i) {
        SCOPED_TRACE(testing::Message()
                     << design << " left=" << first << " slat=" << i);
        // Sample the lower left shoulder and the same edge in the LOD.
        auto sample = [&](const Mesh &m, double bevel) {
          double x = start + width * i / n + bevel;
          auto hit = std::ranges::find_if(m.vertices, [&](auto &v) {
            return v.normal.y < -.99f && std::abs(v.uv.x - bevel) < 1.e-6 &&
                   glm::distance(Vec(v.position), Vec{x, y, 0.}) < 1.e-6;
          });
          EXPECT_NE(hit, m.vertices.end());
          return hit == m.vertices.end() ? glm::vec3{} : hit->albedo;
        };
        auto full = sample(near, .0035);
        auto street = sample(far, 0.);
        EXPECT_NEAR(glm::distance(.94f * full, street), 0., 1.e-6);
      }
    }
  }
}

TEST(HomeDetails, InvalidInputsNeverPublishPartialMesh) {
  auto p = smallHouse();
  Building b{};
  EXPECT_THROW(entrance(p, b), std::invalid_argument);
  EXPECT_THROW(architecturalDetails(p, b, 0), std::invalid_argument);
  b.id = p.building;
  EXPECT_THROW(architecturalDetails(p, b, 2), std::invalid_argument);
  p.windows.front().wall = 4;
  EXPECT_THROW(entrance(p, b), std::invalid_argument);
  EXPECT_THROW(architecturalDetails(p, b, 0), std::invalid_argument);
  p.windows.front().wall = 0;
  p.windows.front().opening.lo.z = NAN;
  EXPECT_THROW(entrance(p, b), std::invalid_argument);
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
      EXPECT_FALSE(contains(mesh, Finish::Luminous));
      auto free = paths(*plan, k);
      auto check = [&](const Mesh &part) {
        if (part.indices.empty())
          return;
        ASSERT_EQ(part.subsets.size(), 1u);
        EXPECT_EQ(part.indices.size(), part.subsets.front().count);
        auto &level = plan->levels[k].inside;
        EXPECT_GE(part.bounds.minimum.z, level.lo.z - 1.e-5);
        EXPECT_LE(part.bounds.maximum.z, level.hi.z + 1.e-5);
        for (size_t i = 0; i < part.indices.size(); i += 3) {
          auto &a = part.vertices.at(part.indices[i]),
               &v = part.vertices.at(part.indices[i + 1]),
               &c = part.vertices.at(part.indices[i + 2]);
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
      };
      check(mesh);
      if (!k) {
        auto trim = entrance(*plan, b);
        EXPECT_EQ(contains(trim, Finish::Luminous), plan->powered);
        check(trim);
      }
      if (!mesh.indices.empty())
        ++count;
    }
  }
  EXPECT_GT(count, s.buildings.size());
}
} // namespace
} // namespace omg::city::home
