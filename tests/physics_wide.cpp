#include "engine/physics/rigid_solver.hpp"
#include "engine/physics/static_chunk.hpp"
#include "engine/physics/wide.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <gtest/gtest.h>
#include <random>

namespace {
using namespace omg::physics::rigid;
using namespace omg::physics::rigid::solver;
using D = glm::dvec3;

TEST(PhysicsIslands, WideBlocksPreserveScalarOrder) {
    std::mt19937 rng(7923);
    const auto draw = [&]() { return static_cast<float>(rng() & 65535) / 32768.f - 1.f; };
    const auto vector = [&]() { return V{draw(), draw(), draw()}; };
    for (unsigned trial = 0; trial < 2048; ++trial) {
        std::array<V, 8> v, w;
        std::array<Row, 16> rows{};
        std::array<Block, 4> blocks{};
        std::array<Contact, 16> contacts{};
        Solver reference{v, w, rows, {.05f, .1f}};
        for (unsigned i = 0; i < 4; ++i) {
            const auto a = 2 * i, b = a + 1;
            v[a] = vector();
            v[b] = vector();
            w[a] = vector();
            w[b] = vector();
            const auto n = glm::normalize(vector());
            const auto count = trial % 5 == 0 ? 1 + i : 1 + trial % 4;
            auto &block = blocks[i];
            const auto other = i % 2 ? Response{0, M(0)} : Response{1.5f, M(1.25f)};
            block = {a, b, {1, M(.75f)}, other, n, Basis(n), .6f, .5f, count, 4 * i};
            for (unsigned j = 0; j < count; ++j) {
                auto &row = rows[block.first + j];
                row.ra = vector();
                row.rb = vector();
                row.target = draw();
                contacts[block.first + j].support = 1 + draw();
            }
            reference.prepare(block, contacts, .2f);
        }
        auto otherV = v, otherW = w;
        auto otherRows = rows;
        auto otherBlocks = blocks;
        Solver packed{otherV, otherW, otherRows, reference.soft};
        Block *batch[]{&otherBlocks[0], &otherBlocks[1], &otherBlocks[2], &otherBlocks[3]};
        for (int iteration = 0; iteration < 4; ++iteration) {
            bool changed = false;
            for (auto &b : blocks)
                changed |= reference.solve(b) == Solver::Change::applied;
            ASSERT_EQ(packed.solve4(batch) == Solver::Change::applied, changed);
            for (unsigned k = 0; k < rows.size(); ++k)
                ASSERT_EQ(rows[k].normal, otherRows[k].normal) << trial << " / " << iteration << " / " << k;
            ASSERT_EQ(v, otherV);
            ASSERT_EQ(w, otherW);
        }
    }
}

struct Sample {
    WorldRay ray;
    D center;
};
struct Visits {
    std::uint64_t hash{};
    unsigned count{};
    static void add(void *p, const WorldTriangle &t) {
        auto &v = *static_cast<Visits *>(p);
        v.hash = v.hash * 173 + t.feature;
        ++v.count;
    }
    bool operator==(const Visits &) const = default;
};

TEST(PhysicsIslands, Node4SlabsMatchScalarOnClosedEdges) {
    constexpr D origin{1.e7, -1.e7, 1.e7};
    std::vector<WorldTriangle> triangles;
    for (unsigned x = 0; x < 32; ++x)
        for (unsigned y = 0; y < 32; ++y) {
            const auto a = origin + D(x, y, 0);
            const auto b = a + D(1, 0, 0), c = a + D(0, 1, 0);
            triangles.push_back({a, b, c, triangles.size() + 1});
            triangles.push_back({a + D(1, 1, 0), c, b, triangles.size() + 1});
        }
    // Leave a partial last packet as well as completely full interior nodes.
    triangles.pop_back();
    const auto scene = cook({1, 2, 0, 0, 0, 0, 0}, 3, {origin, glm::dmat3(1.)}, triangles);
    std::mt19937 rng(7363);
    const auto draw = [&]() { return static_cast<double>(rng() % 35001) / 1000. - 1.; };
    std::array<Sample, 256> samples;
    auto box = [&](D center, bool simd) {
        Visits visits;
        visit(*scene, center - .3, center + .3, &visits, Visits::add, simd);
        return visits;
    };
    for (unsigned i = 0; i < 10000; ++i) {
        const auto target = i % 4 ? D(draw(), draw(), 0) : D(i % 33, (i / 33) % 33, 0);
        const auto direction = i % 3 ? glm::normalize(D(.3, -.7, -1)) : D(0, 0, -1);
        const double distance = i % 7 ? 5. : 1.e7;
        const auto point = origin + target;
        const WorldRay ray{point - distance * direction, direction, distance + 1.};
        const auto scalar = raycastChunk(*scene, ray, false);
        const auto simd = raycastChunk(*scene, ray);
        ASSERT_EQ(bool(scalar), bool(simd));
        if (scalar) {
            ASSERT_EQ(scalar->feature, simd->feature);
            ASSERT_EQ(scalar->distance, simd->distance);
        }
        ASSERT_EQ(box(point, false), box(point, true));
        samples[i % samples.size()] = {ray, point};
    }
    using Clock = std::chrono::steady_clock;
    // Keep setup, I/O and correctness checks outside the timed section.
    for (int round = 0; round < 3; ++round) {
        std::uint64_t digest[2]{};
        for (int mode = 0; mode < 2; ++mode) {
            const bool simd = (round + mode) % 2 != 0;
            std::array<double, 100> us;
            for (int k = -20; k < int(us.size()); ++k) {
                const auto start = Clock::now();
                for (const auto &s : samples) {
                    const auto hit = raycastChunk(*scene, s.ray, simd);
                    const auto seen = box(s.center, simd);
                    digest[mode] += (hit ? hit->feature : 0) + seen.hash + seen.count;
                }
                const auto dt = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
                if (k >= 0)
                    us[k] = dt;
            }
            if (GTEST_FLAG_GET(filter) == "PhysicsIslands.Node4*")
                for (unsigned i = 0; i < us.size(); ++i)
                    std::printf("node4,%d,%d,%u,%.3f\n", round, int(simd), i, us[i]);
            std::ranges::sort(us);
            std::printf("Node4 round=%d isa=%d n=100 p50=%.2f p95=%.2f max=%.2f us\n", round,
                        simd ? int(wide::available()) : 0, us[49], us[94], us.back());
        }
        EXPECT_EQ(digest[0], digest[1]);
        EXPECT_NE(digest[0], 0u);
    }
}
} // namespace
