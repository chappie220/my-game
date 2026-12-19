#include "engine/memory/counting_resource.hpp"
#include "engine/physics/character_controller.hpp"
#include "tools/physics_allocations.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

namespace {
using namespace omg::physics;
using namespace omg::physics::rigid;
using Clock = std::chrono::steady_clock;
using D = glm::dvec3;
constexpr D anchor{1.e7, -1.e7, 1.e7};
constexpr unsigned warmup = 600, samples = 3000;
constexpr double length = 16.6;

#if defined(_MSC_VER) && defined(_DEBUG)
constinit std::atomic<std::size_t> crtCalls{};
int __cdecl track(int operation, void *, std::size_t, int, long, const unsigned char *, int) {
    if (operation == _HOOK_ALLOC || operation == _HOOK_REALLOC)
        crtCalls.fetch_add(1, std::memory_order_relaxed);
    return 1;
}
#endif

struct Probes {
    omg::CountingResource pmr;
    std::pmr::memory_resource *previous = std::pmr::set_default_resource(&pmr);
#if defined(_MSC_VER) && defined(_DEBUG)
    _CRT_ALLOC_HOOK oldHook = _CrtSetAllocHook(track);
#endif
    ~Probes() {
#if defined(_MSC_VER) && defined(_DEBUG)
        _CrtSetAllocHook(oldHook);
#endif
        std::pmr::set_default_resource(previous);
    }

    // Positive control outside the timing window, including the default PMR path.
    void verify() const {
        const auto heap = newCalls.load();
#if defined(_MSC_VER) && defined(_DEBUG)
        const auto crt = crtCalls.load();
#endif
        auto *resource = std::pmr::get_default_resource();
        resource->deallocate(resource->allocate(32), 32);
        if (!pmr.allocations() || heap == newCalls.load())
            throw std::runtime_error("PMR or new probe inactive");
#if defined(_MSC_VER) && defined(_DEBUG)
        if (crt == crtCalls.load())
            throw std::runtime_error("debug CRT probe inactive");
#endif
    }
};

// Repeated decks share one chunk. Traverse the middle one in both directions.
// Each pass crosses two flights, the upper landing and a 1:1.5 ramp.
std::size_t mountCourse(StaticTable &table) {
    std::vector<WorldTriangle> faces;
    auto quad = [&](D a, D b, D c, D d) {
        faces.push_back({anchor + a, anchor + b, anchor + c, faces.size()});
        faces.push_back({anchor + a, anchor + c, anchor + d, faces.size()});
    };
    for (double deck : {-6., 0., 6.}) {
        auto strip = [&](double x, double z, double endX, double endZ) {
            for (int j = 0; j < 4; ++j) {
                const double y = -1 + .5 * j;
                quad({x, y, deck + z}, {endX, y, deck + endZ}, {endX, y + .5, deck + endZ},
                     {x, y + .5, deck + z});
            }
        };
        strip(0, 0, 1.4, 0);
        for (int i = 0; i < 20; ++i) {
            const double x = 1.4 + .28 * i + (i >= 10 ? 1.4 : 0.);
            strip(x, .18 * i, x, .18 * (i + 1));
            strip(x, .18 * (i + 1), x + .28, .18 * (i + 1));
        }
        strip(4.2, 1.8, 5.6, 1.8);
        strip(8.4, 3.6, 9.8, 3.6);
        for (int i = 0; i < 18; ++i)
            strip(9.8 + .3 * i, 3.6 - .2 * i, 9.8 + .3 * (i + 1), 3.6 - .2 * (i + 1));
        strip(15.2, 0, length, 0);
        for (double x : {0., length})
            quad({x, -1, deck}, {x, 1, deck}, {x, 1, deck + 6}, {x, -1, deck + 6});
        for (double y : {-1., 1.})
            for (int i = 0; i < 32; ++i) {
                const double a = length * i / 32, b = length * (i + 1) / 32;
                quad({a, y, deck}, {b, y, deck}, {b, y, deck + 6}, {a, y, deck + 6});
            }
    }
    const Command mount = Mount{{0, 1}, cook({1, 1}, 1, {anchor, glm::dmat3(1)}, faces)};
    PagePair pages(1);
    if (seal(pages, {1, 1, {&mount, 1}}) != Publish::accepted || commit(table, pages, 1) != Commit::applied)
        throw std::runtime_error("course mount failed");
    return faces.size();
}

struct Sample {
    double us;
    D foot;
};

bool run(unsigned round, std::ofstream &raw) {
    StaticTable table(Grid{anchor - D(8), 32, {1, 1, 1}}, 1);
    const auto triangles = mountCourse(table);
    const auto scene = table.view();
    const Gravity gravity(glm::vec3(0, 0, -9.81f));
    Probes probes;
    probes.verify();
    CharacterController player(CharacterPose{anchor + D(1, 0, 0)});
    std::array<Sample, samples> trace;
    std::array<double, samples> timings;
    unsigned cornerTicks{}, traversals{};
    float direction = 1;
    bool reachedTop = false;
    const auto beforePmr = probes.pmr.allocations(), beforeNew = newCalls.load();
#if defined(_MSC_VER) && defined(_DEBUG)
    const auto beforeCrt = crtCalls.load();
#endif
    for (unsigned tick = 0; tick < warmup + samples; ++tick) {
        const auto start = player.current().foot - anchor;
        // Centre on departure, press diagonally into the corner on arrival.
        const bool arriving = (direction > 0 ? length - start.x : start.x) < 1.3;
        const float lateral = arriving ? direction * 4.f : std::clamp(float(-start.y * 60), -4.f, 4.f);
        const CharacterInput input{{direction * 4.f, lateral, 0}};
        const auto t = Clock::now();
        const auto result = player.step(scene, gravity, input);
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - t).count();
        const D p = player.current().foot - anchor;
        if (result.status != CharacterStepStatus::advanced ||
            !(p.x > .259 && p.x < length - .259 && std::abs(p.y) < .741 && p.z > -.01 && p.z < 3.62)) {
            std::fprintf(stderr, "round=%u tick=%u status=%d foot=(%.6f,%.6f,%.6f)\n",
                         round, tick, int(result.status), p.x, p.y, p.z);
            return false;
        }
        if (tick >= warmup) {
            trace[tick - warmup] = {us, p};
            timings[tick - warmup] = us;
        }
        reachedTop |= p.x > 8.5 && p.x < 9.7 && p.z > 3.59;
        if (arriving && (direction > 0 ? length - p.x : p.x) < .27 && direction * p.y > .73) {
            if (++cornerTicks == 12) {
                if (!reachedTop)
                    throw std::runtime_error("missed upper landing");
                if (tick >= warmup)
                    ++traversals;
                direction = -direction;
                reachedTop = false;
                cornerTicks = 0;
            }
        }
    }
    const auto pmr = probes.pmr.allocations() - beforePmr, heap = newCalls.load() - beforeNew;
#if defined(_MSC_VER) && defined(_DEBUG)
    const auto crt = crtCalls.load() - beforeCrt;
    const auto crtReport = std::to_string(crt);
    const bool allocated = pmr || heap || crt;
#else
    const std::string crtReport = "unavailable";
    const bool allocated = pmr || heap;
#endif
    if (raw.is_open())
        for (unsigned i = 0; i < samples; ++i) {
            const auto &[us, p] = trace[i];
            raw << round << ',' << i << ',' << us << ',' << p.x << ',' << p.y << ',' << p.z << '\n';
        }
    std::ranges::sort(timings);
    const double p95 = timings[samples * 95 / 100 - 1];
    std::printf("%u,%zu,%u,%u,%u,%.3f,%.3f,%.3f,%zu,%zu,%s\n", round, triangles, warmup, samples,
                traversals, timings[samples / 2 - 1], p95, timings.back(), pmr, heap, crtReport.c_str());
    if (traversals < 8) {
        const D p = player.current().foot - anchor;
        std::fprintf(stderr, "insufficient progress, last foot=(%.6f,%.6f,%.6f)\n", p.x, p.y, p.z);
        return false;
    }
#ifdef _DEBUG
    return !allocated; // CRT instrumentation is not the Release timing gate.
#else
    return !allocated && p95 <= 150.;
#endif
}
} // namespace

int main(int argc, char **argv) try {
    if (argc > 2)
        throw std::invalid_argument("usage: omg_character_bench [samples.csv]");
    std::ofstream raw;
    if (argc == 2) {
        raw.exceptions(std::ios::badbit | std::ios::failbit);
        raw.open(argv[1]);
        raw << "round,tick,us,x,y,z\n";
    }
    std::puts("round,triangles,warmup,samples,traversals,p50_us,p95_us,max_us,pmr_allocs,new_calls,crt_allocs");
    bool ok = true;
    for (unsigned round = 1; round <= 3; ++round)
        ok &= run(round, raw);
    if (raw.is_open())
        raw.close();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
} catch (const std::exception &error) {
    std::fprintf(stderr, "%s\n", error.what());
    return EXIT_FAILURE;
}
