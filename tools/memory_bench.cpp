#include "engine/memory/counting_resource.hpp"

#include <array>
#include <chrono>
#include <iostream>

namespace {
double measure(std::pmr::memory_resource &resource) {
    constexpr int rounds = 4000;
    std::array<void *, 64> slots{};
    const auto start = std::chrono::steady_clock::now();
    for (int round = 0; round < rounds; ++round) {
        for (auto &slot : slots)
            slot = resource.allocate(128);
        for (void *slot : slots)
            resource.deallocate(slot, 128);
    }
    return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() /
           (rounds * slots.size());
}
} // namespace

int main() {
    auto &upstream = *std::pmr::new_delete_resource();
    omg::CountingResource counted(&upstream);
    std::cout << "pairs_per_sample=256000 allocation_bytes=128 batch=64\n";
    for (int repeat = 0; repeat < 5; ++repeat) {
        const bool baselineFirst = repeat % 2 == 0;
        double baseline = baselineFirst ? measure(upstream) : 0;
        double instrumented = measure(counted);
        if (!baselineFirst)
            baseline = measure(upstream);
        std::cout << "baseline_ns_per_pair=" << baseline << " counted_ns_per_pair=" << instrumented << '\n';
    }
    std::cout << "allocations=" << counted.allocations() << " peak_bytes=" << counted.peakBytes()
              << " live_bytes=" << counted.liveBytes() << '\n';
    return counted.liveBytes() == 0 && counted.peakBytes() == 8192 ? 0 : 1;
}
