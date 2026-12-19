#include "engine/memory/counting_resource.hpp"
#include "engine/physics/character_locomotion.hpp"
#include "tools/physics_allocations.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

namespace {
using namespace omg::physics;
using namespace omg::physics::rigid;
using Clock = std::chrono::steady_clock;
using D = glm::dvec3;
using State = LocomotionState;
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

std::size_t mountCourse(StaticTable &table, bool mixed) {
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
        if (mixed) {
            // Slide down a 60 degree bank, cross six stairs and descend a ramp.
            strip(-4, std::sqrt(12.), -2, 0);
            strip(-2, 0, 0, 0);
            for (int i = 0; i < 6; ++i) {
                strip(.28 * i, .18 * i, .28 * i, .18 * (i + 1));
                strip(.28 * i, .18 * (i + 1), .28 * (i + 1), .18 * (i + 1));
            }
            strip(1.68, 1.08, 2.28, 1.08);
            strip(2.28, 1.08, 3.9, 0);
            strip(3.9, 0, 5, 0);
            strip(5, 0, 5, .7);
            strip(5, .7, 5.32, .7);
            strip(5.32, .7, 5.32, 0);
            strip(5.32, 0, 8, 0);
            strip(8, 0, 8, 1.5);
            strip(8, 1.5, 10, 1.5);
            strip(10, 1.5, 10, 0);
            strip(10, 0, 15, 0);
            strip(15, 0, 20, -2.6);
            strip(20, -2.6, 26, -2.6);
            strip(26, -2.6, 31, 0);
            strip(31, 0, 34, 0);
            continue;
        }
        // Original kernel course. Each pass crosses two flights and a ramp.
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
    std::optional<State> state;
};
using Trace = std::array<Sample, samples>;

unsigned measureKernel(const StaticView &scene, const Gravity &gravity, Trace &trace) {
    CharacterController player(CharacterPose{anchor + D(1, 0, 0)});
    unsigned cornerTicks{}, traversals{};
    float direction = 1;
    bool reachedTop = false;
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
            std::fprintf(stderr, "tick=%u status=%d foot=(%.6f,%.6f,%.6f)\n",
                         tick, int(result.status), p.x, p.y, p.z);
            throw std::runtime_error("kernel left course");
        }
        if (tick >= warmup)
            trace[tick - warmup] = {us, p, std::nullopt};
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
    return traversals;
}

WaterResult pool(D foot, glm::vec3 up, std::uint64_t) {
    const D p = foot - anchor;
    if (p.x < 15 || p.x > 31 || p.z >= 0)
        return Dry{};
    const float depth = float(-p.z / up.z);
    return Submerged{1, foot + D(up) * double(depth), {0, 0, 1}, depth, std::min(depth / 1.8f, 1.f),
                     {.45f, 0, 0}, 1000};
}

unsigned measureLocomotion(const StaticView &scene, const Gravity &gravity,
                           const LocomotionEnvironment &environment, Trace &trace) {
    unsigned traversals{};
    unsigned tick{};
    while (tick < warmup + samples) {
        // Start exactly on the 60 degree slope, accounting for the rounded foot and skin.
        const auto z = 1.5 * std::sqrt(3.) + 2 * (.26 + .001) - .26;
        CharacterLocomotion player(CharacterPose{anchor + D(-3.5, 0, z)});
        bool stairs{}, vaulted{}, mantled{}, submerged{}, exited{};
        while (tick < warmup + samples) {
            const auto start = player.controller().current().foot - anchor;
            const bool approach = (start.x >= 4.42 && start.x < 4.65) ||
                                  (start.x >= 7.42 && start.x < 7.65);
            LocomotionInput input{{1, 0, 0}, Gait::Sprint};
            if (player.tick() < 10)
                input.move = {}; // Observe free sliding before applying downhill drive.
            input.climb = approach && player.state() == State::Grounded;
            if (start.x >= 20 && start.x < 24)
                input.swimVertical = start.x < 22 ? -1.f : 1.f;
            const auto t = Clock::now();
            const auto result = player.step(scene, gravity, environment, input);
            const double us = std::chrono::duration<double, std::micro>(Clock::now() - t).count();
            const D p = player.controller().current().foot - anchor;
            if (result.status != CharacterStepStatus::advanced || result.rejection ||
                !(std::abs(p.y) < .9 && p.z > -2.61 && p.z < 3.5 && p.x >= -3.51 && p.x < 33)) {
                std::fprintf(stderr, "tick=%u status=%d state=%d foot=(%.6f,%.6f,%.6f)\n",
                             tick, int(result.status), int(result.to), p.x, p.y, p.z);
                if (result.rejection)
                    std::fprintf(stderr, "climb rejection=%d\n", int(*result.rejection));
                throw std::runtime_error("locomotion failed to follow course");
            }
            stairs |= p.x > 1.7 && p.x < 2.25 && p.z >= 1.079;
            vaulted |= result.from == State::Vault && result.action == Action::completed && p.x > 5.32;
            mantled |= result.from == State::Mantle && result.action == Action::completed && p.z >= 1.499;
            submerged |= result.to == State::Underwater;
            exited |= submerged && result.to == State::Wading && p.x > 26;
            if (tick >= warmup)
                trace[tick - warmup] = {us, p, result.to};
            ++tick;
            if (p.x >= 32 && result.to == State::Grounded) {
                if (!(stairs && vaulted && mantled && exited))
                    throw std::runtime_error("missed a locomotion checkpoint");
                if (tick > warmup)
                    ++traversals;
                break;
            }
        }
    }
    return traversals;
}

bool run(unsigned round, std::ofstream &raw, bool mixed) {
    StaticTable table(Grid{anchor - D(mixed ? 10 : 8), mixed ? 48. : 32., {1, 1, 1}}, 1);
    const auto triangles = mountCourse(table, mixed);
    const auto scene = table.view();
    const Gravity gravity(glm::vec3(0, 0, -9.81f));
    LocomotionEnvironment environment;
    environment.water = pool;
    Trace trace;
    Probes probes;
    probes.verify();
    const auto beforePmr = probes.pmr.allocations(), beforeNew = newCalls.load();
#if defined(_MSC_VER) && defined(_DEBUG)
    const auto beforeCrt = crtCalls.load();
#endif
    const unsigned traversals = mixed ? measureLocomotion(scene, gravity, environment, trace)
                                      : measureKernel(scene, gravity, trace);
    const auto pmr = probes.pmr.allocations() - beforePmr, heap = newCalls.load() - beforeNew;
#if defined(_MSC_VER) && defined(_DEBUG)
    const auto crt = crtCalls.load() - beforeCrt;
    const auto crtReport = std::to_string(crt);
    const bool allocated = pmr || heap || crt;
#else
    const std::string crtReport = "unavailable";
    const bool allocated = pmr || heap;
#endif
    std::array<double, samples> timings;
    std::array<unsigned, 8> counts{};
    for (unsigned i = 0; i < samples; ++i) {
        const auto &[us, p, state] = trace[i];
        timings[i] = us;
        if (state)
            ++counts[unsigned(*state)];
        if (raw.is_open()) {
            raw << round << ',' << i << ',' << us << ',' << p.x << ',' << p.y << ',' << p.z;
            if (state)
                raw << ',' << unsigned(*state);
            raw << '\n';
        }
    }
    std::ranges::sort(timings);
    const double p95 = timings[samples * 95 / 100 - 1];
    std::printf("%u,%zu,%u,%u,%u,%.3f,%.3f,%.3f,%zu,%zu,%s", round, triangles, warmup, samples,
                traversals, timings[samples / 2 - 1], p95, timings.back(), pmr, heap, crtReport.c_str());
    if (mixed)
        for (unsigned count : counts)
            std::printf(",%u", count);
    std::puts("");
    if (traversals < (mixed ? 2u : 8u) || (mixed && std::ranges::min(counts) == 0)) {
        const D p = trace.back().foot;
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
    const bool mixed = argc > 1 && std::string_view(argv[1]) == "--locomotion";
    const int path = mixed ? 2 : 1;
    if (argc > path + 1)
        throw std::invalid_argument("usage: omg_character_bench [--locomotion] [samples.csv]");
    std::ofstream raw;
    if (argc > path) {
        raw.exceptions(std::ios::badbit | std::ios::failbit);
        raw.open(argv[path]);
        raw << "round,tick,us,x,y,z" << (mixed ? ",state\n" : "\n");
    }
    std::printf("round,triangles,warmup,samples,traversals,p50_us,p95_us,max_us,pmr_allocs,new_calls,crt_allocs");
    std::puts(mixed ? ",grounded,sliding,airborne,mantle,vault,wading,swimming,underwater" : "");
    bool ok = true;
    for (unsigned round = 1; round <= 3; ++round)
        ok &= run(round, raw, mixed);
    if (raw.is_open())
        raw.close();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
} catch (const std::exception &error) {
    std::fprintf(stderr, "%s\n", error.what());
    return EXIT_FAILURE;
}
