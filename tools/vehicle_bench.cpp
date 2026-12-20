#include "tools/vehicle_workload.hpp"
#include <cstdio>
#include <fstream>
#include <iomanip>

int main(int argc, char **argv) try {
    if (argc != 1 && argc != 3)
        throw std::invalid_argument("usage: omg_vehicle_bench [summary.csv samples.csv]");
    using namespace workload;
    std::ofstream summary, raw;
    for (auto *file : {&summary, &raw}) {
        file->exceptions(std::ios::badbit | std::ios::failbit);
        *file << std::fixed << std::setprecision(4);
    }
    summary.open(argc == 3 ? argv[1] : "build/v1-final-summary.csv");
    raw.open(argc == 3 ? argv[2] : "build/v1-final-samples.csv");
    summary
        << "round,cars,triangles,warmup,samples,p50_us,p95_us,max_us,pmr_allocs,new_calls,crt_allocs,min_"
           "travel_m\n";
    raw << "round,cars,tick,us,first_x_m,first_speed_mps\n";
    bool passed = true;
    for (unsigned round = 1; round <= 3; ++round) {
        for (unsigned cars : {1u, 16u}) {
            std::array<Sample, samples> trace;
            auto [allocations, travel] = measure(cars, trace);
            for (unsigned i = 0; i < samples; ++i) {
                auto [us, x, vx] = trace[i];
                raw << round << ',' << cars << ',' << warmup + i << ',' << us << ',' << x << ',' << vx
                    << '\n';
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
            summary << ',' << travel << '\n';
            passed &= allocations.empty() && travel > 450.;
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
