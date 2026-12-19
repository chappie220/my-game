#include "engine/memory/counting_resource.hpp"
#include "engine/physics/rigid_world.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <glm/gtc/constants.hpp>
#include <iomanip>
#include <new>
#include <stdexcept>
#include <string_view>
#include <vector>
#ifdef _WIN32
#include <malloc.h>
#endif

// These replacements belong only to this executable. Count ordinary and over-aligned
// C++ allocations, including any outside the world's instrumented PMR resource.
namespace {
constinit std::atomic<std::size_t> newCalls{};
}

void *operator new(std::size_t n) {
    newCalls.fetch_add(1, std::memory_order_relaxed);
    if (auto p = std::malloc(std::max(n, std::size_t{1})))
        return p;
    throw std::bad_alloc();
}
void *operator new(std::size_t n, std::align_val_t alignment) {
    newCalls.fetch_add(1, std::memory_order_relaxed);
    auto a = static_cast<std::size_t>(alignment);
    n = std::max(n, std::size_t{1});
#ifdef _WIN32
    if (auto p = _aligned_malloc(n, a))
        return p;
#else
    void *p;
    if (posix_memalign(&p, a, n) == 0)
        return p;
#endif
    throw std::bad_alloc();
}
void *operator new[](std::size_t n) { return ::operator new(n); }
void *operator new[](std::size_t n, std::align_val_t alignment) { return ::operator new(n, alignment); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::align_val_t) noexcept {
#ifdef _WIN32
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete[](void *p) noexcept { ::operator delete(p); }
void operator delete(void *p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete(void *p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete[](void *p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }

namespace {
using namespace omg::physics::rigid;
using Clock = std::chrono::steady_clock;

struct Profile {
    std::string_view name;
    unsigned hz, substeps, iterations;
};
constexpr std::array profiles{
    Profile{"4x2", 60, 4, 2}, Profile{"8x1", 60, 8, 1},
    Profile{"1x8", 60, 1, 8}, Profile{"2x2", 120, 2, 2}};

void populate(World &world, bool stack) {
    world.create({1, {{Box{{36, 10, .5f}}}}, {{0, 0, -.5}}, {}, {}, Motion::fixed});
    if (stack) {
        for (unsigned i = 0; i < 10; ++i)
            world.create({i + 2, {{Box{{.5f, .5f, .5f}}}}, {{0, 0, .5 + i}}});
    } else {
        const auto horizontal = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0, 1, 0));
        for (unsigned i = 0; i < 512; ++i) {
            const double x = 2. * (i % 32) - 31., y = (i / 32) - 7.5;
            world.create({i + 2, {{Capsule{.25f, .5f}}}, {{x, y, .25}, horizontal}});
        }
    }
}

struct Sample {
    double us, depth, speed, drift;
    std::size_t pairs, contacts, warm;
};

bool run(bool stack, Profile profile, unsigned round, std::ofstream &raw) {
    const auto scene = stack ? "stack" : "load";
    const unsigned warmup = stack ? 50 * profile.hz : 600;
    const unsigned count = stack ? 10 * profile.hz : 3000;
    omg::CountingResource pmr;
    World world(stack ? 11 : 513, {1024, 2048, 6144, 1024}, {}, pmr);
    world.configure({1. / profile.hz, profile.substeps, profile.iterations});
    populate(world, stack);
    const Gravity gravity(glm::vec3{0, 0, -9.81f});
    const CoverageQuery ready = [](const omg::physics::Sweep &) { return omg::physics::Coverage::ready; };

    std::vector<Sample> samples(count);
    const auto beforePmr = pmr.allocations();
    const auto beforeNew = newCalls.load();
    for (unsigned tick = 0; tick < warmup + count; ++tick) {
        const auto start = Clock::now();
        const auto result = world.step(gravity, ready);
        const auto us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        if (result.status != Status::advanced) {
            const auto &n = result.required;
            std::fprintf(stderr, "%s %ux%u round %u tick %u failed status=%d need=%zu/%zu/%zu/%zu\n",
                         scene, profile.substeps, profile.iterations, round, tick, int(result.status),
                         n.pairs, n.points, n.rows, n.events);
            return false;
        }
        if (tick < warmup)
            continue;
        auto &sample = samples[tick - warmup];
        sample = {us, result.maxDepth, 0., 0., result.required.pairs, result.contacts, result.warmStarts};
        if (stack) {
            for (const auto &body : world.snapshot().bodies.subspan(1)) {
                const auto &p = body.current.center;
                const auto speed = glm::length(body.velocity);
                const auto drift = std::hypot(p.x, p.y);
                if (!(std::isfinite(speed) && std::isfinite(drift) && std::isfinite(p.z)))
                    throw std::runtime_error("non-finite stack state");
                sample.speed = std::max(sample.speed, double(speed));
                sample.drift = std::max(sample.drift, drift);
            }
        }
    }
    const auto heap = newCalls.load() - beforeNew;
    const auto allocations = pmr.allocations() - beforePmr;
    double depth = 0, speed = 0, drift = 0;
    std::size_t pairs = 0, contacts = 0, warm = 0;
    for (unsigned i = 0; i < count; ++i) {
        const auto &s = samples[i];
        pairs += s.pairs;
        contacts += s.contacts;
        warm += s.warm;
        depth = std::max(depth, s.depth);
        speed = std::max(speed, s.speed);
        drift = std::max(drift, s.drift);
        if (raw.is_open())
            raw << scene << ',' << profile.name << ',' << round << ',' << warmup + i << ',' << s.us
                << ',' << s.pairs << ',' << s.contacts << ',' << s.warm << ',' << s.depth << ','
                << s.speed << ',' << s.drift << '\n';
    }
    std::ranges::sort(samples, {}, &Sample::us);
    std::printf("%s,%u,%u,%u,%u,%u,%u,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f,%.9g,%.9g,%.9g,%zu,%zu,%zu\n",
                scene, profile.hz, profile.substeps, profile.iterations, round, warmup, count,
                samples[count / 2 - 1].us, samples[count * 95 / 100 - 1].us, samples.back().us,
                double(pairs) / count, double(contacts) / count, double(warm) / count,
                depth * 1000, speed * 1000, drift * 1000, pmr.liveBytes(), allocations, heap);
    std::fflush(stdout);
    if (!stack && (contacts < 1024 * count * .95 || contacts > 1024 * count * 1.05)) {
        std::fprintf(stderr, "load contact count outside 1024 +/- 5%%\n");
        return false;
    }
    return heap == 0 && allocations == 0;
}
} // namespace

int main(int argc, char **argv) try {
    const std::string_view scene = argc >= 2 ? argv[1] : "all";
    const std::string_view mode = argc >= 3 ? argv[2] : "all";
    if (argc > 4 || (scene != "all" && scene != "stack" && scene != "load") ||
        (mode != "all" && std::ranges::find(profiles, mode, &Profile::name) == profiles.end())) {
        std::fprintf(stderr, "usage: %s [all|stack|load] [all|4x2|8x1|1x8|2x2] [samples.csv]\n", argv[0]);
        return EXIT_FAILURE;
    }
    std::ofstream raw;
    if (argc == 4) {
        raw.exceptions(std::ios::failbit | std::ios::badbit);
        raw.open(argv[3]);
        raw << "scene,profile,round,tick,us,pairs,contacts,warm,depth_m,speed_m_s,drift_m\n"
            << std::setprecision(12);
    }
    std::puts("scene,hz,substeps,iterations,round,warmup,samples,p50_us,p95_us,max_us,mean_pairs,"
              "mean_contacts,mean_warm,max_depth_mm,stack_speed_mm_s,stack_drift_mm,pmr_bytes,pmr_allocs,new_calls");
    bool passed = true;
    for (const auto &profile : profiles) {
        if (mode != "all" && profile.name != mode)
            continue;
        for (unsigned round = 1; round <= 3; ++round) {
            if (scene != "load")
                passed &= run(true, profile, round, raw);
            if (scene != "stack")
                passed &= run(false, profile, round, raw);
        }
    }
    if (raw.is_open())
        raw.close();
    return passed && !std::ferror(stdout) ? EXIT_SUCCESS : EXIT_FAILURE;
} catch (const std::exception &e) {
    std::fprintf(stderr, "%s\n", e.what());
    return EXIT_FAILURE;
}
