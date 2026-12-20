#include "tools/vehicle_render_workload.hpp"
#include <gtest/gtest.h>

namespace {
TEST(VehiclePresentation, RenderFramesAllocateNothingAndReplayBitwise) {
    std::array<workload::Sample, 600> samples;
    std::array<workload::RenderSample, 600> first, replay;
    for (auto *frames : {&first, &replay}) {
        const auto run = workload::measurePresentation(samples, *frames);
        EXPECT_EQ(run.allocations.pmr, 0u);
        EXPECT_EQ(run.allocations.heap, 0u);
        if (run.allocations.crt)
            EXPECT_EQ(*run.allocations.crt, 0u);
        EXPECT_EQ(run.activity.boards, 1u);
        EXPECT_GT(run.minTravel, 1.);
        EXPECT_GT(frames->back().roll, 1.f);
        EXPECT_TRUE(
            std::ranges::any_of(samples, [](const auto &s) { return std::abs(s.doorAngle) > .9f; }));
        EXPECT_TRUE(std::ranges::any_of(*frames, &workload::RenderSample::obstructed));
        EXPECT_FALSE(std::ranges::all_of(*frames, &workload::RenderSample::obstructed));
    }
    for (unsigned i = 0; i < first.size(); ++i)
        ASSERT_EQ(first[i].digest, replay[i].digest) << "render frame " << i;
}
} // namespace
