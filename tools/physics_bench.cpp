#include "engine/memory/counting_resource.hpp"
#include "engine/physics/sphere_island.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>

using namespace omg::physics;

int main() {
    std::array<Sphere, 64> bodies;
    for (unsigned i = 0; i < bodies.size(); ++i)
        bodies[i] = {i + 1, {{2. * (i / 8), 0., 1.e7 + .5 + i % 8}}, .5f, 1.f};
    const Environment env{[](glm::dvec3) { return glm::vec3(0, 0, -9.81f); },
                          [](const Sweep &) { return Coverage::ready; }};
    omg::CountingResource memory;
    SphereIsland island(bodies, {{0, 0, 1.e7}, {0, 0, 1}}, {.6f, .4f, 0}, memory);
    const auto before = memory.allocations();
    using Clock = std::chrono::steady_clock;
    std::array<double, 3000> times;
    for (int i = 0; i < 600; ++i)
        if (island.step(env).status != StepStatus::advanced)
            return EXIT_FAILURE;

    StepResult stats{};
    for (auto &us : times) {
        const auto start = Clock::now();
        stats = island.step(env);
        us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        if (stats.status != StepStatus::advanced)
            return EXIT_FAILURE;
    }
    std::puts("tick,us");
    for (std::size_t i = 0; i < times.size(); ++i)
        std::printf("%zu,%.3f\n", i, times[i]);
    std::ranges::sort(times);
    const auto allocations = memory.allocations() - before;
    const double top = island.sample(63, 1).center.z - 1.e7;
    std::fprintf(stderr, "64 spheres, %ux%u, pairs=%zu contacts=%zu warm=%zu, "
                         "us p50=%.2f p95=%.2f max=%.2f, PMR bytes=%zu step_allocs=%zu top=%.7f m\n",
                 SphereIsland::substeps, SphereIsland::iterations, stats.candidates, stats.contacts,
                 stats.warmStarts, times[1499], times[2849], times.back(), memory.liveBytes(), allocations, top);
    return allocations == 0 && std::abs(top - 7.5) < .002 ? EXIT_SUCCESS : EXIT_FAILURE;
}
