#include "engine/memory/counting_resource.hpp"
#include "engine/physics/rigid_world.hpp"
#include "tools/physics_allocations.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

namespace {
using namespace omg::physics::rigid;
using Clock = std::chrono::steady_clock;
using D = glm::dvec3;
constexpr D anchor{1.e7, -1.e7, 1.e7};
constexpr unsigned sleepers = 9000, stacks = 128, height = 8;
constexpr unsigned warmup = 600, samples = 3000;

#if defined(_MSC_VER) && defined(_DEBUG)
// Process-wide, including allocations made on resident worker threads.
constinit std::atomic<std::size_t> crtCalls{};
int __cdecl track(int operation, void *, std::size_t, int, long, const unsigned char *, int) {
    if (operation == _HOOK_ALLOC || operation == _HOOK_REALLOC)
        crtCalls.fetch_add(1, std::memory_order_relaxed);
    return 1;
}
class CrtProbe {
    _CRT_ALLOC_HOOK previous = _CrtSetAllocHook(track);
  public:
    ~CrtProbe() { _CrtSetAllocHook(previous); }
};
#endif

struct Trial {
    unsigned workers;
    bool simd, mixed;
};

void populate(World &world, bool mixed) {
    Body floor{1, {{Box{{128, 128, .5f}}}}, {anchor + D(0, 0, -.5)}};
    floor.motion = Motion::fixed;
    world.create(std::move(floor));
    // Keep the active set contiguous and disjoint from the sleeping field.
    unsigned id = 2;
    if (mixed) {
        for (unsigned i = 0; i < stacks; ++i)
            for (unsigned k = 0; k < height; ++k) {
                const D position{2. * (i % 16) - 15., 2. * (i / 16) - 120., k + .5};
                Body body{id++, {{Ball{.5f}}}, {anchor + position}};
                body.allowSleep = false;
                world.create(std::move(body));
            }
    }
    for (unsigned i = 0; i < sleepers; ++i) {
        const D position{2. * (i % 100) - 99., 2. * (i / 100) - 89., .5};
        world.create({id++, {{Ball{.5f}}}, {anchor + position}});
    }
}

bool run(Trial trial, unsigned round, bool probe, std::ofstream &raw) {
    const auto [workers, simd, mixed] = trial;
    const unsigned active = mixed ? stacks * height : 0;
    const unsigned n = 1 + sleepers + active;
    omg::CountingResource memory;
    World world(n, {n * 2, n * 2, n * 6, 0}, {anchor, glm::dmat3(1)}, memory);
    world.execution({workers, true, simd, height});
    populate(world, mixed);
    const Gravity gravity(glm::vec3(0, 0, -9.81f));
    const CoverageQuery ready = [](const omg::physics::Sweep &) { return omg::physics::Coverage::ready; };
    const unsigned pre = probe ? 60 : warmup;
    const unsigned count = probe ? 60 : samples;
    std::vector<double> timings(count);
    std::size_t pairs{}, contacts{}, wide{}, warm{};
    const auto beforePmr = memory.allocations();
    const auto beforeNew = newCalls.load();
#if defined(_MSC_VER) && defined(_DEBUG)
    const auto beforeCrt = crtCalls.load();
#endif
    for (unsigned i = 0; i < pre + count; ++i) {
        const auto start = Clock::now();
        const auto r = world.step(gravity, ready);
        const auto us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        if (r.status != Status::advanced ||
            (i >= pre && (r.active != active || r.sleeping != sleepers || r.islands != (mixed ? stacks : 0)
                          || r.contacts != active || (!simd && r.wideBatches)))) {
            std::fprintf(stderr, "tick=%u status=%d active=%zu sleeping=%zu islands=%zu contacts=%zu wide=%zu\n",
                         i, int(r.status), r.active, r.sleeping, r.islands, r.contacts, r.wideBatches);
            return false;
        }
        if (i >= pre) {
            timings[i - pre] = us;
            pairs += r.required.pairs;
            contacts += r.contacts;
            wide += r.wideBatches;
            warm += r.warmStarts;
        }
    }
    const auto heap = newCalls.load() - beforeNew;
    const auto pmr = memory.allocations() - beforePmr;
#if defined(_MSC_VER) && defined(_DEBUG)
    const auto crt = crtCalls.load() - beforeCrt;
    const auto crtReport = std::to_string(crt);
    const bool allocated = heap || pmr || crt;
#else
    const std::string crtReport = "unavailable";
    const bool allocated = heap || pmr;
#endif
    const char *scene = mixed ? "mixed" : "sleep";
    if (raw.is_open())
        for (unsigned i = 0; i < count; ++i)
            raw << scene << ',' << workers << ',' << simd << ',' << round << ',' << i << ',' << timings[i] << '\n';
    std::ranges::sort(timings);
    const double p95 = timings[count * 95 / 100 - 1];
    const double p50 = timings[count / 2 - 1];
    std::printf("%s,%u,%d,%u,%u,%u,%u,%u,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f,%.2f,%zu,%zu,%s\n",
                scene, workers, int(simd), round, count, active, sleepers, mixed ? stacks : 0, p50, p95,
                timings.back(), double(pairs) / count, double(contacts) / count, double(warm) / count,
                double(wide) / count, pmr, heap, crtReport.c_str());
    std::fflush(stdout);
    const bool measuredTarget = workers == 4 && simd && !probe;
    return !allocated && (!measuredTarget || p95 <= (mixed ? 2500. : 100.));
}
} // namespace

int main(int argc, char **argv) try {
    if (argc > 2)
        throw std::invalid_argument("usage: omg_island_bench [samples.csv | --probe]");
    const bool probe = argc == 2 && std::string_view(argv[1]) == "--probe";
    std::ofstream raw;
    if (argc == 2 && !probe) {
        raw.exceptions(std::ios::failbit | std::ios::badbit);
        raw.open(argv[1]);
        raw << "scene,workers,simd,round,tick,us\n";
    }
    std::puts("scene,workers,simd,round,samples,active,sleeping,islands,p50_us,p95_us,max_us,pairs,"
              "contacts,warm_starts,wide_batches,pmr_allocs,new_calls,crt_allocs");
#if defined(_MSC_VER) && defined(_DEBUG)
    CrtProbe hook;
#endif
    bool ok = true;
    for (unsigned round = 1; round <= (probe ? 1u : 3u); ++round) {
        for (unsigned workers : {1u, 2u, 4u})
            for (bool simd : {false, true})
                if (!probe || (workers == 4 && simd))
                    ok &= run({workers, simd, true}, round, probe, raw);
        ok &= run({4, true, false}, round, probe, raw);
    }
    if (raw.is_open())
        raw.close();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
} catch (const std::exception &e) {
    std::fprintf(stderr, "%s\n", e.what());
    return EXIT_FAILURE;
}
