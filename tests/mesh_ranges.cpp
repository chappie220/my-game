#include "engine/rhi/vulkan/mesh_ranges.hpp"
#include <gtest/gtest.h>
#include <limits>
#include <random>

namespace {
using omg::scene_detail::MeshRanges;
constexpr auto capacity = MeshRanges::capacity;

TEST(MeshRanges, ChecksCopyUnitsAndCapacityBeforeNarrowing) {
    MeshRanges ranges;
    EXPECT_THROW((void)ranges.reserve(0), std::invalid_argument);
    EXPECT_THROW((void)ranges.reserve(6), std::invalid_argument);
    EXPECT_FALSE(ranges.reserve(std::uint64_t{1} << 32));
    EXPECT_FALSE(ranges.reserve(std::numeric_limits<std::uint64_t>::max() - 3));
    EXPECT_TRUE(ranges.empty());
    EXPECT_EQ(ranges.reserve(capacity - 4), 0u);
    EXPECT_FALSE(ranges.reserve(8));
    EXPECT_EQ(ranges.reserve(4), capacity - 4);
    EXPECT_FALSE(ranges.reserve(4));
    EXPECT_THROW(ranges.release(4), std::logic_error);
    ranges.release(0);
    EXPECT_THROW(ranges.release(0), std::logic_error);
    EXPECT_FALSE(ranges.empty());
    ranges.release(capacity - 4);
    EXPECT_EQ(ranges.reserve(capacity), 0u);
}

TEST(MeshRanges, RecyclesAdjacentHolesWithoutMovingSurvivingDraws) {
    MeshRanges ranges;
    constexpr auto quarter = capacity / 4;
    for (unsigned i = 0; i < 4; ++i)
        ASSERT_EQ(ranges.reserve(quarter), i * quarter);
    ranges.release(3 * quarter);
    ranges.release(quarter);
    EXPECT_FALSE(ranges.reserve(quarter + 4));
    EXPECT_EQ(ranges.reserve(12), quarter);
    EXPECT_EQ(ranges.reserve(quarter), 3 * quarter);
    ranges.release(2 * quarter);
    EXPECT_EQ(ranges.reserve(2 * quarter - 12), quarter + 12);
    EXPECT_FALSE(ranges.reserve(4));
    for (auto offset : {quarter + 12, 0u, 3 * quarter, quarter})
        ranges.release(offset);
    EXPECT_TRUE(ranges.empty());
    EXPECT_EQ(ranges.reserve(capacity), 0u);
}

TEST(MeshRanges, RepeatedFacadeReplacementsMatchIndependentOccupancy) {
    // Use 1 KiB units for the reference grid. Include the tiny 4-byte
    // alignment cases separately above.
    constexpr auto unit = 1024u;
    std::vector<int> grid(capacity / unit, 0);
    struct Slot {
        unsigned start, count;
    };
    std::vector<Slot> live;
    MeshRanges ranges;
    std::mt19937 random(74821);
    for (int i = 1; i <= 4096; ++i) {
        if (!live.empty() && random() % 3 == 0) {
            auto index = random() % live.size();
            auto slot = live[index];
            ranges.release(slot.start * unit);
            std::fill_n(grid.begin() + slot.start, slot.count, 0);
            live[index] = live.back();
            live.pop_back();
        } else {
            unsigned n = 1 + random() % 64;
            auto expected = std::search_n(grid.begin(), grid.end(), n, 0);
            auto placed = ranges.reserve(n * unit);
            if (expected == grid.end()) {
                ASSERT_FALSE(placed);
                continue;
            }
            auto at = static_cast<unsigned>(expected - grid.begin());
            ASSERT_EQ(placed, at * unit);
            live.push_back({at, n});
            std::fill_n(expected, n, i);
        }
        ASSERT_EQ(ranges.empty(), live.empty());
    }
    for (auto slot : live)
        ranges.release(slot.start * unit);
    EXPECT_TRUE(ranges.empty());
}
} // namespace
