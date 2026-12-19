#include "engine/memory/counting_resource.hpp"
#include "engine/physics/dynamic_tree.hpp"
#include <algorithm>
#include <array>
#include <gtest/gtest.h>
#include <random>

namespace {
using namespace omg::physics::rigid;

TEST(PhysicsRigid, SweptQueryTenThousandProxies) {
    omg::CountingResource memory;
    DynamicTree tree(10000, memory);
    std::array<std::uint32_t, 10000> scratch;
    for (unsigned i = 0; i < scratch.size(); ++i) {
        glm::vec3 center{float(i % 100), float(i / 100), 0};
        tree.update(i, 10000 - i, center - .1f, center + .1f, glm::vec3(.2f));
    }
    auto before = memory.allocations();
    for (unsigned y = 0; y < 100; ++y) {
        auto hits = tree.swept({-.1f, float(y), 0}, {99, float(y), 0}, scratch);
        ASSERT_EQ(hits.size(), 100u);
        for (unsigned x = 0; x < 100; ++x)
            ASSERT_EQ(hits[x], y * 100 + 99 - x);
    }
    EXPECT_EQ(before, memory.allocations());
}

TEST(PhysicsRigid, DynamicTreeAgainst100000RandomProxySets) {
    constexpr unsigned n = 16, rounds = 100000;
    constexpr unsigned maxPairs = n * (n - 1) / 2;
    struct Proxy {
        glm::vec3 lo, hi, margin;
    };
    std::array<Proxy, n> proxies;
    std::array<Pair, maxPairs> actual, reference;
    // Slot order is unrelated to ID order. Multiplication by five permutes [0,16).
    constexpr auto slot = [](unsigned rank) { return (rank * 5 + 7) % n; };
    std::mt19937 rng(0x28ad19u);
    const auto draw = [&] { return static_cast<float>(rng() & 65535) / 65536.f; };
    omg::CountingResource memory;
    DynamicTree tree(n, memory), reverse(n, memory);
    const auto before = memory.allocations();
    std::size_t expectedTotal = 0;
    for (unsigned round = 0; round < rounds; ++round) {
        for (auto &p : proxies) {
            const auto center = glm::vec3{draw(), draw(), draw()} * 8.f - 4.f;
            const auto radius = glm::vec3{draw(), draw(), draw()} + .1f;
            p = {center - radius, center + radius, glm::vec3(draw())};
        }
        auto put = [&](DynamicTree &index, unsigned rank) {
            const auto i = slot(rank);
            const auto &p = proxies[i];
            index.update(i, 1ull + (std::uint64_t(rank) << 32), p.lo, p.hi, p.margin);
        };
        reverse.clear();
        for (unsigned i = 0; i < n; ++i) {
            put(tree, i);
            put(reverse, n - i - 1);
        }

        unsigned count = 0;
        for (unsigned i = 0; i < n; ++i)
            for (unsigned j = i + 1; j < n; ++j) {
                const auto &a = proxies[slot(i)];
                const auto &b = proxies[slot(j)];
                bool overlap = true;
                for (int k = 0; k < 3; ++k)
                    overlap &= !(a.hi[k] < b.lo[k] || b.hi[k] < a.lo[k]);
                if (overlap)
                    reference[count++] = {slot(i), slot(j)};
            }

        expectedTotal += count;
        for (const DynamicTree *index : {&tree, &reverse}) {
            ASSERT_EQ(index->pairs(actual), count) << "round " << round;
            ASSERT_TRUE(std::equal(reference.begin(), reference.begin() + count, actual.begin()))
                << "round " << round;
        }
    }
    EXPECT_EQ(memory.allocations(), before);
    RecordProperty("reference_pairs", std::to_string(expectedTotal));
    RecordProperty("checked_pairs", std::to_string(rounds * maxPairs));
}

TEST(PhysicsRigid, TightBoundsInsideFatProxyAndSlotReuse) {
    omg::CountingResource memory;
    DynamicTree tree(8, memory);
    std::array<Pair, 1> pairs;
    const auto put = [&](unsigned i, unsigned id, float x) {
        tree.update(i, id, {x, 0, 0}, {x + 1, 1, 1}, glm::vec3(.5f));
    };
    put(7, 8, 0);
    put(3, 2, 1.25f);
    EXPECT_EQ(tree.pairs(pairs), 0u);
    put(3, 2, 1);
    ASSERT_EQ(tree.pairs(pairs), 1u);
    EXPECT_EQ(pairs[0], (Pair{3, 7}));
    put(3, 2, 1.75f);
    EXPECT_EQ(tree.pairs(pairs), 0u);
    EXPECT_EQ(tree.reinsertions(), 0u);
    put(3, 2, 0);
    EXPECT_EQ(tree.reinsertions(), 1u);
    tree.erase(3);
    EXPECT_EQ(tree.pairs(pairs), 0u);
    put(3, 9, .25f);
    ASSERT_EQ(tree.pairs(pairs), 1u);
    EXPECT_EQ(pairs[0], (Pair{7, 3}));
    tree.erase(7);
    tree.erase(3);
    EXPECT_EQ(tree.pairs(pairs), 0u);
}

TEST(PhysicsRigid, ExactTreeCapacityAndRetryAfterDenseOverlap) {
    constexpr unsigned n = 64;
    omg::CountingResource memory;
    DynamicTree tree(n, memory);
    for (unsigned i = 0; i < n; ++i)
        tree.update(i, n - i, glm::vec3(0), glm::vec3(1), glm::vec3(.25f));
    std::array<Pair, n * (n - 1) / 2> output;
    const auto allocations = memory.allocations();
    EXPECT_EQ(tree.pairs({}), output.size());
    EXPECT_EQ(tree.pairs(std::span(output).first(7)), output.size());
    ASSERT_EQ(tree.pairs(output), output.size());
    std::size_t k = 0;
    for (unsigned i = n; i > 0; --i)
        for (unsigned j = i - 1; j > 0; --j)
            EXPECT_EQ(output[k++], (Pair{i - 1, j - 1}));
    for (unsigned i = 0; i < n; ++i) {
        tree.erase(i);
        const auto remaining = n - i - 1;
        EXPECT_EQ(tree.pairs(output), (remaining * remaining - remaining) / 2);
    }
    EXPECT_EQ(memory.allocations(), allocations);
}
} // namespace
