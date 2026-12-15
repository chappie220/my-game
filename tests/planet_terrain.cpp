#include "engine/terrain/collision.hpp"
#include <array>
#include <future>
#include <gtest/gtest.h>

namespace {
using namespace omg::planet;
constexpr Definition world{};
constexpr Tile fixture{4, 18, 131071, 131072};

TEST(PlanetTerrain, IndependentRequestsAndVersions) {
    Patch west{fixture}, east{neighbor(fixture, Right)};
    auto a = std::async(std::launch::async, generate, world, east);
    auto b = generate(world, west);
    auto c = a.get();
    EXPECT_EQ(b.checksum, generate(world, west).checksum);
    EXPECT_EQ(c.checksum, generate(world, east).checksum);
    auto modified = world;
    ++modified.seed;
    EXPECT_NE(b.checksum, generate(modified, west).checksum);
    ++modified.generator;
    EXPECT_THROW(generate(modified, west), std::invalid_argument);
    EXPECT_THROW(generate(world, {fixture, 16}), std::invalid_argument);
    EXPECT_THROW(sample(world, {}), std::invalid_argument);
    for (unsigned y = 0; y <= cells; ++y) {
        auto i = y * (cells + 1);
        EXPECT_EQ(b.collision[i + cells], c.collision[i]);
        EXPECT_EQ(b.mesh.vertices[i + cells].normal, c.mesh.vertices[i].normal);
    }
}

TEST(PlanetTerrain, SharedVerticesAcrossFacesAndCoarseNeighbors) {
    for (unsigned face = 0; face < 6; ++face)
        for (auto edge : {Left, Right, Bottom, Top}) {
            const Tile tile{face, 1, edge == Right ? 1u : 0u, edge == Top ? 1u : 0u};
            const Tile adjacent = neighbor(tile, edge);
            ASSERT_NE(tile.face, adjacent.face);
            const auto fine = generate(world, {tile, edge});
            const auto coarse = generate(world, {{adjacent.face, 0, 0, 0}});
            unsigned matches = 0;
            for (unsigned k = 0; k <= cells; k += 2) {
                unsigned i = edge == Left ? 0 : edge == Right ? cells : k;
                unsigned j = edge == Bottom ? 0 : edge == Top ? cells : k;
                auto id = j * (cells + 1) + i;
                const auto p = fine.collision[id];
                for (unsigned v = 0; v < coarse.collision.size(); ++v)
                    if (coarse.collision[v] == p) {
                        EXPECT_EQ(fine.mesh.vertices[id].normal, coarse.mesh.vertices[v].normal);
                        EXPECT_EQ(fine.mesh.vertices[id].albedo, coarse.mesh.vertices[v].albedo);
                        ++matches;
                    }
            }
            EXPECT_EQ(matches, 9u);
        }
}

TEST(PlanetTerrain, StitchedCornersCoverExactlyOneGridAndFaceOutwards) {
    for (unsigned mask = 0; mask < 16; ++mask) {
        const auto t = generate(world, {fixture, mask});
        auto &idx = t.mesh.indices;
        double area = 0;
        for (unsigned k = 0; k < idx.size(); k += 3) {
            auto a = t.collision[idx[k]], b = t.collision[idx[k + 1]], c = t.collision[idx[k + 2]];
            EXPECT_GT(glm::dot(glm::cross(b - a, c - a), a), 0);
            auto uv = t.mesh.vertices[idx[k]].uv;
            auto u = t.mesh.vertices[idx[k + 1]].uv - uv, v = t.mesh.vertices[idx[k + 2]].uv - uv;
            area += .5 * (u.x * v.y - u.y * v.x);
        }
        EXPECT_DOUBLE_EQ(area, 1);
        for (auto i : idx) {
            unsigned x = i % (cells + 1), y = i / (cells + 1);
            if ((!x && (mask & Left)) || (x == cells && (mask & Right))) {
                ASSERT_EQ(y % 2, 0u);
            }
            if ((!y && (mask & Bottom)) || (y == cells && (mask & Top))) {
                ASSERT_EQ(x % 2, 0u);
            }
        }
    }
}
TEST(PlanetTerrain, CollisionMatchesVisualTrianglesAndTransitions) {
    auto left = generate(world, {fixture});
    auto right = generate(world, {neighbor(fixture, Right)});
    auto d = direction(fixture, 16, 7);
    const auto a = ground(world, left, d), b = ground(world, right, d);
    ASSERT_TRUE(a && b);
    EXPECT_LT(glm::distance(a->position, b->position), 1.e-6);
    auto coarse = generate(world, {{4, 17, 65536, 65536}});
    auto stitched = generate(world, {fixture, Right});
    const auto old = ground(world, stitched, d), next = ground(world, coarse, d);
    ASSERT_TRUE(old && next);
    EXPECT_LT(glm::distance(old->position, next->position), 1.e-6);
    const auto &idx = stitched.mesh.indices;
    auto p = (stitched.collision[idx[0]] + stitched.collision[idx[1]] + stitched.collision[idx[2]]) / 3.;
    auto hit = raycast(stitched, p + 2. * d, -d, 3.);
    ASSERT_TRUE(hit);
    EXPECT_LT(glm::distance(hit->position, p), 1.e-6);
    EXPECT_GT(glm::dot(d, hit->normal), .8);
    EXPECT_FALSE(raycast(stitched, p + 2. * d, -d, 1.));
    EXPECT_FALSE(raycast(stitched, p + 2. * d, d, 1.));
    EXPECT_THROW(raycast(stitched, p, {}), std::invalid_argument);
    for (unsigned i = 0; i < 3; ++i) {
        auto id = idx[i];
        EXPECT_LT(glm::distance(stitched.collision[id],
                                stitched.origin + glm::dvec3(stitched.mesh.vertices[id].position)),
                  1.e-5);
    }
}

TEST(PlanetTerrain, FixedLandformsAndBlendWeights) {
    using D = glm::dvec3;
    for (auto [d, elevation] :
         std::array<std::pair<D, double>, 8>{{{{0, 0, 1}, 1805.42},
                                              {{1, 0, 1}, 1226.77},
                                              {{1, 0, 0}, 0},
                                              {{0, 1, 0}, 0},
                                              {{-.2035210376, .3498218489, .9144418305}, 541.845},
                                              {{-.6923189076, .5633605848, .450909505}, 4633.288},
                                              {{-.720278722, -.4211338377, .5512212382}, 767.139},
                                              {{-.05016925973, -.7744228209, .6306760974}, .227}}}) {
        const auto s = sample(world, d);
        EXPECT_NEAR(s.height, elevation, .05);
        EXPECT_NEAR(glm::length(s.normal), 1., 1.e-12);
        EXPECT_NEAR(s.rock + s.water + s.gravel + s.soil + s.sand + s.ice + s.snow, 1.f, 1.e-6f);
        EXPECT_GE(s.vegetation, 0);
        EXPECT_LE(s.vegetation, s.soil);
    }
}
} // namespace
