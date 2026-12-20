#include "tools/vehicle_workload.hpp"
#include <cstdio>
#include <fstream>
#include <iomanip>

namespace {
struct Scenario {
    const char *name;
    unsigned cars;
    std::span<const workload::WaterLane> water;
};
constexpr std::span water(workload::lanes);
constexpr std::array scenarios{
    Scenario{"sedan_dry", 1, {}},
    Scenario{"fleet_dry", 16, {}},
    Scenario{"sedan_wading", 1, water.subspan(0, 1)},
    Scenario{"boat", 1, water.subspan(1, 1)},
    Scenario{"truck_8x4", 1, water.subspan(2, 1)},
    Scenario{"mixed", 3, water},
};
} // namespace

int main(int argc, char **argv) try {
    if (argc != 1 && argc != 3)
        throw std::invalid_argument("usage: omg_vehicle_bench [summary.csv samples.csv]");
    using namespace workload;
    std::ofstream summary, raw;
    for (auto *file : {&summary, &raw}) {
        file->exceptions(std::ios::badbit | std::ios::failbit);
        *file << std::fixed << std::setprecision(4);
    }
    summary.open(argc == 3 ? argv[1] : "build/v2-final-summary.csv");
    raw.open(argc == 3 ? argv[2] : "build/v2-final-samples.csv");
    summary << "round,cars,triangles,warmup,samples,p50_us,p95_us,max_us,pmr_allocs,new_calls,crt_allocs,"
               "min_travel_m,workload,water_queries\n";
    raw << "round,cars,tick,us,first_x_m,first_speed_mps,workload,water_queries\n";
    bool passed = true;
    for (unsigned round = 1; round <= 3; ++round) {
        for (const auto &[name, cars, wet] : scenarios) {
            std::array<Sample, samples> trace;
            auto [allocations, travel, queries] = measure(cars, trace, wet);
            for (unsigned i = 0; i < samples; ++i) {
                auto [us, x, vx, count] = trace[i];
                raw << round << ',' << cars << ',' << warmup + i << ',' << us << ',' << x << ',' << vx
                    << ',' << name << ',' << count << '\n';
            }
            std::ranges::sort(trace, {}, &Sample::us);
            const double p50 = trace[samples / 2 - 1].us, p95 = trace[samples * 95 / 100 - 1].us;
            summary << round << ',' << cars << ',' << triangles << ',' << warmup << ',' << samples << ','
                    << p50 << ',' << p95 << ',' << trace.back().us << ',' << allocations.pmr << ','
                    << allocations.heap << ',';
            if (allocations.crt)
                summary << *allocations.crt;
            else
                summary << "unavailable";
            summary << ',' << travel << ',' << name << ',' << queries << '\n';
            passed &= allocations.empty() && travel > (wet.empty() ? 450. : 350.);
#ifdef NDEBUG
            passed &= cars != 1 || p95 <= 250.;
#endif
        }
    }
    raw.close();
    summary.close();
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
} catch (const std::exception &e) {
    std::fprintf(stderr, "%s\n", e.what());
    return EXIT_FAILURE;
}
