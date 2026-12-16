#include "engine/terrain/collision.hpp"
#include <algorithm>
#include <array>
#include <future>
#include <gtest/gtest.h>
#include <set>

namespace {
using namespace omg::planet;
using omg::dit::Effort;
constexpr Definition world{};
constexpr Tile ridge{4, 18, (1u << 18) - 1, 1u << 17}; // Incised rock at the +Z / +X seam.
constexpr unsigned stride = cells + 1;

TEST(DiffusionTerrain, OrderWorkerAndEffort) {
    const std::array<Patch, 3> keys{{{ridge}, {neighbor(ridge, Left)}, {neighbor(ridge, Right)}}};
    auto order = [&keys](bool reverse) {
        std::array<uint64_t, 3> checksums{};
        for (unsigned i = 0; i < keys.size(); ++i) {
            unsigned k = reverse ? unsigned(keys.size()) - 1 - i : i;
            checksums[k] = generate(world, keys[k]).checksum;
        }
        return checksums;
    };
    auto other = std::async(std::launch::async, order, true);
    const auto baseline = order(false);
    EXPECT_EQ(other.get(), baseline);

    auto d = world;
    std::set<uint64_t> results;
    for (auto effort : {Effort::Low, Effort::Medium, Effort::High, Effort::VeryHigh, Effort::Ultra}) {
        d.effort = effort;
        const auto tile = generate(d, {ridge});
        EXPECT_TRUE(results.insert(tile.checksum).second);
        EXPECT_EQ(tile.checksum, generate(d, {ridge}).checksum);
    }
}

TEST(DiffusionTerrain, DetailAcrossCubeFacesAndMixedLod) {
    auto compare = [](const Terrain &a, const Terrain &b, Edge edge, unsigned step) {
        for (unsigned i = 0; i <= cells; i += step) {
            unsigned x = edge == Left ? 0 : edge == Right ? cells : i;
            unsigned y = edge == Bottom ? 0 : edge == Top ? cells : i;
            unsigned k = y * stride + x;
            auto it = std::ranges::find(b.collision, a.collision[k]);
            ASSERT_NE(it, b.collision.end());
            const auto &v = b.mesh.vertices[it - b.collision.begin()];
            EXPECT_EQ(a.mesh.vertices[k].normal, v.normal);
            EXPECT_EQ(a.mesh.vertices[k].albedo, v.albedo);
        }
    };
    for (auto edge : {Left, Right, Bottom, Top}) {
        auto key = ridge;
        if (edge == Left)
            --key.x;
        if (edge == Top)
            ++key.y;
        auto adjacent = neighbor(key, edge);
        auto fine = generate(world, {key, edge});
        auto ordinary = generate(world, {key});
        EXPECT_EQ(fine.collision, ordinary.collision);
        compare(ordinary, generate(world, {adjacent}), edge, 1);
        if (edge == Right) {
            ASSERT_NE(adjacent.face, ridge.face);
        }
        Tile parent{adjacent.face, adjacent.level - 1, adjacent.x / 2, adjacent.y / 2};
        compare(fine, generate(world, {parent}), edge, 2);
    }
}

TEST(DiffusionTerrain, ReliefAndStitchedCollisionShareGeometry) {
    auto detail = generate(world, {ridge, Right | Bottom});
    unsigned displaced = 0;
    for (unsigned i = 0; i < detail.collision.size(); ++i) {
        const auto &v = detail.mesh.vertices[i];
        const auto &p = detail.collision[i];
        EXPECT_LT(glm::distance(detail.origin + glm::dvec3(v.position), p), 1.e-5);
        const auto skeleton = sample(world, direction(ridge, i % stride, i / stride));
        if (std::abs(glm::length(p) - world.radius - skeleton.height) > 1.e-5) {
            EXPECT_NE(v.albedo, skeleton.color);
            EXPECT_NE(v.normal, glm::vec3(skeleton.normal));
            EXPECT_NEAR(glm::length(v.normal), 1.f, 1.e-6);
            ++displaced;
        }
    }
    EXPECT_GT(displaced, 150u);
    const auto &idx = detail.mesh.indices;
    for (unsigned j = 0; j < idx.size(); j += 3 * 11) {
        const auto a = detail.collision[idx[j]], b = detail.collision[idx[j + 1]],
                   c = detail.collision[idx[j + 2]];
        const auto center = (a + b + c) / 3.;
        auto hit = ground(world, detail, center);
        ASSERT_TRUE(hit);
        EXPECT_LT(glm::distance(hit->position, center), 1.e-6);
        EXPECT_LT(glm::distance(hit->normal, glm::normalize(glm::cross(b - a, c - a))), 1.e-9);
    }
}

TEST(DiffusionTerrain, PreservesWaterAndFlatSurvey) {
    for (auto axis : {glm::dvec3{1, 0, 0}, glm::dvec3{-.2035210376, .3498218489, .9144418305}}) {
        const auto key = locate(axis, 19);
        auto detail = generate(world, {key});
        for (unsigned k = 0; k < detail.collision.size(); ++k) {
            const auto d = direction(key, k % stride, k / stride);
            const auto baseline = sample(world, d);
            EXPECT_NEAR(glm::length(detail.collision[k]), world.radius + baseline.height, 1.e-6);
            if (axis.x == 1.) {
                EXPECT_EQ(baseline.height, 0.);
                EXPECT_EQ(detail.mesh.vertices[k].albedo, baseline.color);
                EXPECT_EQ(detail.mesh.vertices[k].metalRough.x, baseline.water);
            }
        }
    }
}
} // namespace
