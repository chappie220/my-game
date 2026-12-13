#include "game/runtime/home_joinery.hpp"
#include <gtest/gtest.h>

namespace omg::city::home {
namespace {
using joinery::Joinery;
constexpr std::array programs{Use::Shop, Use::Office, Use::Civic, Use::Factory};
Door entrance(double width = 1.42, double height = 2.37) {
  Door d{42, 0, 2, {{3., .162, 3.14}, {3. + width, .22, 3.14 + height}}};
  d.hinge = {d.panel().hi.x, d.panel().hi.y + .008};
  return d;
}

struct Leaf {
  Fitout panel, glass;
  Leaf(const Door &d, Use program, Id design) {
    Joinery j(d, design);
    glazedEntry(j, j.make(panel), j.make(glass), program, design);
    panel.mesh.finalize();
    glass.mesh.finalize();
  }
};

void check(const Mesh &mesh, const Door &d, bool glass) {
  auto slab = d.panel();
  for (auto &v : mesh.vertices) {
    auto p = Vec(v.position);
    ASSERT_LT(glm::distance(p, glm::clamp(p, slab.lo, slab.hi)), .00001);
    auto kind = v.metalRough.x;
    ASSERT_EQ(glass, kind == finish(Finish::Glass, 0).x ||
                         kind == finish(Finish::ReededGlass, 0).x);
    ASSERT_NEAR(glm::length(v.normal), 1.f, .00001);
    ASSERT_NEAR(glm::length(glm::vec3(v.tangent)), 1.f, .00001);
    ASSERT_NEAR(glm::dot(v.normal, glm::vec3(v.tangent)), 0.f, .00001);
    if (glass) {
      ASSERT_NEAR(p.y, slab.center().y, .00001);
      ASSERT_GT(p.x - slab.lo.x, .13);
      ASSERT_GT(slab.hi.x - p.x, .13);
      ASSERT_LT(v.normal.y, -.99f);
    }
  }
  for (size_t i = 0; i < mesh.indices.size(); i += 3) {
    const auto &a = mesh.vertices.at(mesh.indices[i]);
    const auto &b = mesh.vertices.at(mesh.indices[i + 1]);
    const auto &c = mesh.vertices.at(mesh.indices[i + 2]);
    ASSERT_GT(
        glm::dot(glm::cross(b.position - a.position, c.position - a.position),
                 a.normal),
        1.e-10f);
  }
}
TEST(HomeGlazing, FrameAndSeparateGlassStayWithinTheMovingBody) {
  for (auto &d : {entrance(), entrance(1., 2.01), entrance(.84, 1.98)}) {
    for (auto use : programs) {
      Leaf m(d, use, 711);
      ASSERT_TRUE(m.glass.obstacles.empty());
      ASSERT_TRUE(m.panel.obstacles.empty());
      ASSERT_LE(m.panel.mesh.indices.size(), 1200u * 3u);
      ASSERT_LE(m.glass.mesh.indices.size(), 4u * 6u);
      check(m.panel.mesh, d, false);
      check(m.glass.mesh, d, true);
      ASSERT_LT(glm::distance(Vec(m.panel.mesh.bounds.minimum), d.panel().lo),
                1.e-5);
      ASSERT_LT(glm::distance(Vec(m.panel.mesh.bounds.maximum), d.panel().hi),
                1.e-5);
    }
  }
}

bool identical(const Mesh &a, const Mesh &b) {
  return a.indices == b.indices &&
         std::ranges::equal(a.vertices, b.vertices, [](auto &v, auto &w) {
           return v.position == w.position && v.normal == w.normal &&
                  v.uv == w.uv && v.tangent == w.tangent &&
                  v.albedo == w.albedo && v.metalRough == w.metalRough;
         });
}
TEST(HomeGlazing, ProgramChangesTheLightsAndDesignRebuildsExactly) {
  auto d = entrance();
  for (auto use : programs) {
    Leaf a(d, use, 81);
    for (auto other : programs) {
      Leaf b(d, other, 82);
      EXPECT_FALSE(identical(a.panel.mesh, b.panel.mesh));
      EXPECT_EQ(identical(a.glass.mesh, b.glass.mesh), use == other);
    }
    Leaf rebuilt(d, use, 81);
    EXPECT_TRUE(identical(a.panel.mesh, rebuilt.panel.mesh));
    EXPECT_TRUE(identical(a.glass.mesh, rebuilt.glass.mesh));
  }
}
// Project along the normal to the closed panel. The lock must bed on a
// full stile on either hand, while the eye-level sight line is glass only.
bool covers(const Mesh &m, Vec sample) {
  for (size_t i = 0; i < m.indices.size(); i += 3) {
    auto a = Vec(m.vertices[m.indices[i]].position);
    auto b = Vec(m.vertices[m.indices[i + 1]].position);
    auto c = Vec(m.vertices[m.indices[i + 2]].position);
    auto area = glm::cross(b - a, c - a).y;
    if (std::abs(area) < 1.e-10)
      continue;
    auto u = glm::cross(sample - a, c - a).y / area;
    auto v = glm::cross(b - a, sample - a).y / area;
    if (u >= 0. && v >= 0. && u + v <= 1.)
      return true;
  }
  return false;
}
TEST(HomeGlazing, EscutcheonsHaveBackingAndTheSightLineIsClear) {
  for (auto use : programs) {
    auto d = entrance();
    for (auto pin : {d.panel().lo.x, d.panel().hi.x}) {
      d.hinge.x = pin;
      Leaf m(d, use, 16);
      for (double dx : {-.036, .036})
        for (double dz : {-.143, .036}) {
          auto sample = d.spindle() + Vec(dx, 0., dz);
          EXPECT_TRUE(covers(m.panel.mesh, sample));
          EXPECT_FALSE(covers(m.glass.mesh, sample));
        }
      auto eye = Vec(Point(d.panel().center()), d.closed.lo.z + 1.513);
      EXPECT_TRUE(covers(m.glass.mesh, eye));
      EXPECT_FALSE(covers(m.panel.mesh, eye));
    }
  }
}
TEST(HomeGlazing, RejectsInvalidCutAndMixedMaterialDestinationBeforeAppending) {
  Fitout frame, glass;
  auto d = entrance();
  Joinery j(d, 1);
  EXPECT_THROW(glazedEntry(j, j.make(frame), j.make(frame), Use::Shop, 1),
               std::invalid_argument);
  EXPECT_THROW(glazedEntry(j, j.make(frame), j.make(glass), Use::House, 1),
               std::invalid_argument);
  auto bad = entrance(.5);
  Joinery narrow(bad, 2);
  EXPECT_THROW(glazedEntry(narrow, narrow.make(frame), narrow.make(glass),
                           Use::Office, 2),
               std::invalid_argument);
  EXPECT_TRUE(frame.mesh.vertices.empty());
  EXPECT_TRUE(glass.mesh.vertices.empty());
}
} // namespace
} // namespace omg::city::home
