#include "engine/memory/counting_resource.hpp"
#include "engine/physics/static_stream.hpp"
#include "tools/physics_allocations.hpp"
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace {
using namespace omg::physics::rigid;
using Clock = std::chrono::steady_clock;
using D = glm::dvec3;
constexpr D anchor{1.e7, -1.e7, 1.e7};
constexpr unsigned warmup = 600, samples = 3000;
using Durations = std::array<double, samples>;

double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

double report(const char *name, unsigned round, Durations &us, std::size_t contacts, std::size_t ccd,
              std::size_t impacts, std::size_t allocs, std::size_t heap, std::ofstream &raw) {
    if (raw.is_open())
        for (unsigned i = 0; i < samples; ++i)
            raw << name << ',' << round << ',' << i << ',' << us[i] << '\n';
    std::ranges::sort(us);
    const double p95 = us[2849];
    std::printf("%s,%u,%.3f,%.3f,%.3f,%.2f,%.2f,%zu,%zu,%zu\n", name, round, us[1499], p95, us.back(),
                double(contacts) / samples, double(ccd) / samples, impacts, allocs, heap);
    std::fflush(stdout);
    return p95;
}

bool run(unsigned round, std::ofstream &raw) {
    const Grid grid{anchor - D(64, 64, 8), 16, {8, 8, 1}};
    StaticTable table(grid, 64);
    PagePair pages(64);
    std::array<Command, 64> add, remove;
    const D u{16, 0, 0}, v{0, 16, 0};
    for (unsigned i = 0; i < 64; ++i) {
        const D p = grid.origin + D(16 * (i % 8), 16 * (i / 8), 8);
        const ChunkKey key{1, 1000 + i, 0, 0, i % 8, i / 8, 0};
        std::vector<WorldTriangle> triangles{{p, p + u, p + u + v, 1}, {p, p + u + v, p + v, 2}};
        if (i < 8) {
            const D y(0, 3, 0), z(0, 0, 2);
            for (double x : {2., 6., 10., 14.}) {
                const D a = p + D(x, .5, 0);
                triangles.push_back({a, a + y, a + y + z, triangles.size() + 1});
                triangles.push_back({a, a + y + z, a + z, triangles.size() + 1});
            }
        }
        add[i] = Mount{{i, 1}, cook(key, 1, {p, glm::dmat3(1)}, triangles)};
        remove[i] = Unmount{{i, 1}, key};
    }
    Durations mount, unmount, step;
    std::uint64_t tick = 0;
    auto submit = [&](const auto &commands) {
        ++tick;
        if (seal(pages, {tick, tick, commands}) != Publish::accepted)
            throw std::runtime_error("unexpected command rejection");
        const auto start = Clock::now();
        const auto outcome = commit(table, pages, tick);
        const auto us = elapsed(start);
        if (outcome != Commit::applied)
            throw std::runtime_error("static commit failed");
        return us;
    };
    const auto prior = newCalls.load();
    for (unsigned i = 0; i < warmup + samples; ++i) {
        for (unsigned k = 0; k < 64; ++k) {
            std::get<Mount>(add[k]).slot.generation = i + 1;
            std::get<Unmount>(remove[k]).slot.generation = i + 1;
        }
        const double a = submit(add), b = submit(remove);
        if (table.reclaim() != 64)
            throw std::runtime_error("incomplete retirement");
        if (i >= warmup) {
            mount[i - warmup] = a;
            unmount[i - warmup] = b;
        }
    }
    const auto queueHeap = newCalls.load() - prior;
    for (auto &cmd : add)
        ++std::get<Mount>(cmd).slot.generation;
    submit(add);

    omg::CountingResource memory;
    World world(256, {1024, 2048, 6144, 256}, {anchor, glm::dmat3(1)}, memory);
    for (unsigned i = 0; i < 256; ++i) {
        Body body{i + 1, {{Ball{.25f}}}, {anchor + D(8. * (i % 16) - 60., 8. * (i / 16) - 60., .25)}};
        if (i < 16) {
            body.continuous = true;
            // A 3.5 m flight between parallel walls takes 20 ticks.
            // Stagger the 16 first impacts to stay within the world TOI budget.
            body.pose.center.x += 1.75 - (i + 1.5) * .175;
            body.pose.center.y -= 2;
            body.velocity.x = 10.5f;
            body.material = {0, 0, 1};
        }
        world.create(std::move(body));
    }
    const Gravity gravity(glm::vec3(0, 0, -9.81f));
    const auto view = table.view();
    std::size_t contacts = 0, ccd = 0, impacts = 0;
    const auto beforePmr = memory.allocations();
    const auto beforeNew = newCalls.load();
    for (unsigned i = 0; i < warmup + samples; ++i) {
        const auto start = Clock::now();
        const auto result = world.step(gravity, view);
        const auto us = elapsed(start);
        if (result.status != Status::advanced || result.ccdBodies != 16 || result.staticPoints != 256) {
            std::fprintf(stderr, "tick=%u status=%d contacts=%zu ccd=%zu impacts=%zu\n", i,
                         int(result.status), result.staticPoints, result.ccdBodies, result.toiEvents);
            return false;
        }
        if (i >= warmup) {
            step[i - warmup] = us;
            contacts += result.contacts;
            ccd += result.ccdBodies;
            impacts += result.toiEvents;
        }
    }
    const auto heap = newCalls.load() - beforeNew;
    const auto pmr = memory.allocations() - beforePmr;
    const auto step95 = report("step", round, step, contacts, ccd, impacts, pmr, heap, raw);
    const auto add95 = report("mount64", round, mount, 0, 0, 0, 0, queueHeap, raw);
    const auto remove95 = report("unmount64", round, unmount, 0, 0, 0, 0, queueHeap, raw);
    return step95 <= 1800 && add95 <= 100 && remove95 <= 100 && impacts > 0 && !heap && !pmr && !queueHeap;
}
} // namespace

int main(int argc, char **argv) try {
    if (argc > 2)
        throw std::invalid_argument("usage: omg_streaming_bench [samples.csv]");
    std::ofstream raw;
    if (argc == 2) {
        raw.exceptions(std::ios::failbit | std::ios::badbit);
        raw.open(argv[1]);
        raw << "scene,round,tick,us\n";
    }
    std::puts("scene,round,p50_us,p95_us,max_us,contacts,ccd_bodies,toi_events_total,pmr_allocs,new_calls");
    bool ok = true;
    for (unsigned round = 1; round <= 3; ++round)
        ok &= run(round, raw);
    if (raw.is_open())
        raw.close();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
} catch (const std::exception &e) {
    std::fprintf(stderr, "%s\n", e.what());
    return EXIT_FAILURE;
}
