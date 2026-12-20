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
} // namespace
