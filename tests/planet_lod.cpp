#include "engine/planet/coordinates.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <future>
#include <gtest/gtest.h>
#include <set>

namespace {
using namespace omg::planet;
constexpr Edge edges[]{Left, Right, Bottom, Top};
glm::dvec3 point(Tile t, Edge edge, unsigned j) {
  return direction(t,
                   edge == Left    ? 0
                   : edge == Right ? cells
                                   : j,
                   edge == Bottom ? 0
                   : edge == Top  ? cells
                                  : j);
}
TEST(PlanetTopology, EdgesCornersAndWinding) {
  for (unsigned f = 0; f < 6; ++f) {
    for (unsigned x = 0; x < 8; ++x) {
      for (unsigned y = 0; y < 8; ++y) {
        const Tile t{f, 3, x, y};
        ASSERT_EQ(locate(direction(t), 3), t);
        auto center = direction(t);
        EXPECT_GT(glm::dot(glm::cross(direction(t, 9, 8) - center,
                                      direction(t, 8, 9) - center),
                           center),
                  0.);
        for (auto edge : edges) {
          auto adjacent = neighbor(t, edge);
          unsigned count = 0;
          for (auto back : edges)
            if (neighbor(adjacent, back) == t) {
              ++count;
              bool flip = point(t, edge, 0) != point(adjacent, back, 0);
              for (unsigned i = 0; i <= cells; ++i) {
                auto a = point(t, edge, i),
                     b = point(adjacent, back, flip ? cells - i : i);
                for (unsigned j = 0; j < 3; ++j)
                  ASSERT_EQ(std::bit_cast<uint64_t>(a[j]),
                            std::bit_cast<uint64_t>(b[j]));
              }
            }
          ASSERT_EQ(count, 1u);
        }
      }
    }
  }
}
TEST(PlanetTopology, ParentAndVersion) {
  for (unsigned face = 0; face < 6; ++face)
    for (unsigned i = 0; i <= cells; ++i)
      for (unsigned j = 0; j <= cells; ++j) {
        unsigned x = i > 8, y = j > 8;
        EXPECT_EQ(
            direction({face, 0, 0, 0}, i, j),
            direction({face, 1, x, y}, 2 * i - x * cells, 2 * j - y * cells));
      }
  const Tile last{5, 24, 16777215, 16777215};
  EXPECT_EQ(locate(direction(last), 24), last);
  EXPECT_THROW(direction({6, 0, 0, 0}), std::out_of_range);
  EXPECT_THROW(direction({0, 25, 0, 0}), std::out_of_range);
  EXPECT_THROW(direction({0, 0, 0, 0}, 17), std::out_of_range);
  EXPECT_THROW(locate({}, 1), std::invalid_argument);
  Definition def;
  auto key = def.key();
  def.seed++;
  EXPECT_NE(key, def.key());
  def.generator = 2;
  EXPECT_THROW(def.key(), std::invalid_argument);
  def.generator = 1;
  def.radius = std::numeric_limits<double>::denorm_min();
  EXPECT_THROW(def.key(), std::invalid_argument);
  def.radius = 1.e9;
  EXPECT_THROW(def.key(), std::invalid_argument);
  def.radius = 0;
  EXPECT_THROW(def.key(), std::invalid_argument);
}
TEST(PlanetCoordinates, TangentAndPrecision) {
  const double r = 6371000.;
  const PlanetFrame f{{1.e11, -5.e9, 4.e10}};
  for (auto n : {glm::dvec3{0, 1, 0}, glm::dvec3{0, -1, 0},
                 geographic(.91, -2.3), direction({0, 0, 0, 0}, 16, 16)}) {
    auto origin = n * r;
    auto tangent = Tangent::at(origin);
    EXPECT_NEAR(glm::determinant(tangent.axes), 1., 1.e-12);
    glm::dvec3 offset{.005, .7, -.2};
    auto p = tangent.planet(offset);
    EXPECT_LT(glm::length(tangent.local(p) - offset), 1.e-8);
    EXPECT_LT(glm::length(f.planet(f.global(p)) - p), 2.e-5);
    EXPECT_LT(glm::length(glm::dvec3(relativeFloat(p, origin)) - (p - origin)),
              1.e-7);
    auto a = angles(n);
    EXPECT_LT(glm::length(geographic(a.x, a.y) - n), 1.e-12);
  }
  EXPECT_NEAR(arcDistance({1, 0, 0}, {-1, 0, 0}, r), std::numbers::pi * r,
              1.e-7);
  EXPECT_NEAR(arcDistance({r, 0, 0}, {r, 0, .001}, r), .001, 1.e-14);
  EXPECT_THROW(relativeFloat({1.e300, 0, 0}, {}), std::out_of_range);
}
TEST(PlanetLod, ClosedBalancedCoverAndFoot) {
  Definition def;
  for (auto n : {geographic(.31, .67), geographic(.83, 2.), glm::dvec3{0, 1, 0},
                 glm::normalize(glm::dvec3{1, 0, 1}),
                 glm::normalize(glm::dvec3{1, 1, -1})}) {
    View v{n * (def.radius + 2.), -n};
    auto selected = select(def, v);
    EXPECT_LE(selected.size(), v.budget);
    std::set<Tile> leaves;
    double area{};
    for (auto r : selected) {
      const auto t = r.patch.tile;
      ASSERT_TRUE(leaves.insert(t).second);
      area += std::ldexp(1., -2 * int(t.level));
    }
    EXPECT_EQ(area, 6.);
    EXPECT_TRUE(leaves.contains(locate(v.eye, v.maxLevel)));
    for (auto r : selected) {
      const auto t = r.patch.tile;
      for (auto edge : edges) {
        auto other = neighbor(t, edge);
        unsigned mask = 0;
        if (!leaves.contains(other)) {
          if (t.level && leaves.contains({other.face, other.level - 1,
                                          other.x / 2, other.y / 2}))
            mask = edge;
          else {
            unsigned touching = 0;
            for (unsigned j = 0; j < 4; ++j) {
              Tile child{other.face, other.level + 1, 2 * other.x + j % 2,
                         2 * other.y + j / 2};
              for (auto e : edges) {
                auto nb = neighbor(child, e);
                if (nb.face == t.face && nb.x / 2 == t.x && nb.y / 2 == t.y) {
                  ++touching;
                  ASSERT_TRUE(leaves.contains(child));
                }
              }
            }
            ASSERT_EQ(touching, 2u);
          }
        }
        ASSERT_EQ(r.patch.stitch & edge, mask);
      }
    }
  }
}
TEST(PlanetLod, SpiralGroundCoverage) {
  constexpr Definition def{};
  constexpr unsigned samples = 1000;
  // Keep the angular step of the original ground-coverage survey.
  constexpr double longitudeStep = 2.39996;
  std::array<bool, 6> visited{};
  for (unsigned i = 0; i < samples; ++i) {
    const double latitude = std::asin(2. * (i + .5) / samples - 1.);
    const auto up = geographic(latitude, i * longitudeStep);
    const View view{.eye = up * (def.radius + 1.72),
                    .forward = -up,
                    .maxLevel = 19,
                    .budget = 450};
    const Tile foot = locate(view.eye, view.maxLevel);
    SCOPED_TRACE(testing::Message()
                 << "sample " << i << ", tile " << foot.key());
    visited.at(foot.face) = true;
    const auto selected = select(def, view);
    ASSERT_LE(selected.size(), view.budget);
    ASSERT_EQ(std::ranges::count(selected, foot,
                                 [](const Request &r) { return r.patch.tile; }),
              1);
  }
  EXPECT_TRUE(std::ranges::all_of(visited, [](bool seen) { return seen; }));
}
TEST(PlanetLod, ProjectionAndConcurrency) {
  Definition def;
  View v{{0, 0, 2. * def.radius}, {0, 0, -1}};
  auto high = select(def, v);
  auto concurrent =
      std::async(std::launch::async, [=] { return select(def, v); });
  v.pixels *= 8;
  EXPECT_GT(select(def, v).size(), high.size());
  auto repeat = concurrent.get();
  ASSERT_EQ(repeat.size(), high.size());
  for (size_t i = 0; i < high.size(); ++i)
    EXPECT_EQ(repeat[i].patch, high[i].patch);
  v.budget = 5;
  EXPECT_THROW(select(def, v), std::invalid_argument);
}
} // namespace
