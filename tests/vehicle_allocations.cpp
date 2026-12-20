#include "tools/vehicle_workload.hpp"
#include <gtest/gtest.h>

namespace {
TEST(VehicleKernel, NoStepAllocationsWithCommandsWorldAndSnapshots) {
    std::array<workload::Sample, 600> samples;
    for (unsigned cars : {1u, 16u}) {
        SCOPED_TRACE(cars);
        const auto run = workload::measure(cars, samples);
        EXPECT_EQ(run.allocations.pmr, 0u);
        EXPECT_EQ(run.allocations.heap, 0u);
        if (run.allocations.crt)
            EXPECT_EQ(*run.allocations.crt, 0u);
        EXPECT_GT(run.minTravel, 90.);
    }
}

TEST(VehicleMedium, MixedFleetWaterQueriesAndSnapshotsAllocateNothing) {
    std::array<workload::Sample, 600> samples;
    const auto run = workload::measure(3, samples, workload::lanes);
    EXPECT_EQ(run.allocations.pmr, 0u);
    EXPECT_EQ(run.allocations.heap, 0u);
    if (run.allocations.crt)
        EXPECT_EQ(*run.allocations.crt, 0u);
    EXPECT_GT(run.minTravel, 70.);
    // At least all 12 wheels and the hull volume probes must be queried every tick.
    for (const auto &sample : samples)
        ASSERT_GT(sample.waterQueries, 12u);
}
} // namespace
