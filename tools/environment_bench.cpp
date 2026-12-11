#include "engine/environment/world.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace omg;
using namespace omg::env;
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<double, std::milli>;

struct Scenario {
    std::string_view name;
    unsigned level, buildings, worlds = 1, workers = 1;
};
constexpr Scenario workloads[]{{"small", 1, 1},          {"regional", 3, 1},   {"large", 5, 1},
                               {"housing", 3, 32},       {"district", 3, 256}, {"serial", 3, 32, 4, 1},
                               {"parallel", 3, 32, 4, 4}};
constexpr unsigned warmup = 24, samples = 72, rounds = 3;
struct Measurement {
    double wall{}, workerCpu{}, taskWall{};
    Costs cost{};
};
double threadMs() {
    timespec now{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now) != 0)
        throw std::runtime_error("thread clock failed");
    return now.tv_sec * 1000. + now.tv_nsec * 1.e-6;
}

double run(Scenario s, unsigned round, std::vector<Measurement> &rows) {
    std::vector<World> worlds;
    worlds.reserve(s.worlds);
    for (unsigned i = 0; i < s.worlds; ++i)
        worlds.emplace_back(planet::Definition{i + 1, 74821 + i}, s.level, s.buildings);
    struct Work {
        Costs cost;
        double cpu{};
    };
    std::vector<Work> work(s.worlds);
    std::vector<Task> jobs;
    jobs.reserve(s.worlds);
    // The pool drains before captured arrays are destroyed, including on failure.
    TaskSystem pool(s.workers);
    for (unsigned h = 1; h <= warmup + samples; ++h) {
        jobs.clear();
        std::ranges::fill(work, Work{});
        Measurement m;
        const auto start = Clock::now();
        for (unsigned i = 0; i < s.worlds; ++i) {
            jobs.push_back(pool.submit([&, i] {
                const auto cpu = threadMs();
                worlds[i].advance(1, &work[i].cost);
                work[i].cpu = threadMs() - cpu;
            }));
        }
        for (const auto &job : jobs)
            job.get();
        m.wall = Milliseconds(Clock::now() - start).count();
        if (h <= warmup)
            continue;
        for (const auto &job : jobs)
            m.taskWall += Milliseconds(job.executionTime()).count();
        for (const auto &w : work) {
            m.workerCpu += w.cpu;
            m.cost.weatherMs += w.cost.weatherMs;
            m.cost.waterMs += w.cost.waterMs;
            m.cost.ecologyMs += w.cost.ecologyMs;
            m.cost.indoorMs += w.cost.indoorMs;
        }
        rows.push_back(m);
    }
    size_t regions = 0, tiles = 0, cohorts = 0, bytes = 0;
    double signature = 0;
    for (const auto &world : worlds) {
        if (world.hour() != warmup + samples || !std::isfinite(world.residual()))
            throw std::runtime_error("invalid environmental result");
        regions += world.grid().size();
        tiles += world.communities().size();
        bytes += world.bytes();
        for (const auto &cell : world.grid()) {
            if (!cell.ocean)
                cohorts += species.size();
            signature += cell.air + cell.vapor + cell.water + cell.vegetation;
        }
        for (const auto &b : world.buildings())
            for (const auto &r : b.rooms)
                signature += r.co2Ppm();
    }
    if (!std::isfinite(signature))
        throw std::runtime_error("nonfinite final state");
    for (unsigned i = 0; i < samples; ++i) {
        const auto &m = rows[rows.size() - samples + i];
        std::cout << s.name << ',' << round << ',' << warmup + 1 + i << ',' << s.level << ',' << s.worlds
                  << ',' << s.workers << ',' << regions << ',' << tiles << ',' << cohorts << ','
                  << s.buildings * s.worlds << ',' << 2 * s.buildings * s.worlds << ',' << bytes << ','
                  << m.wall << ',' << m.cost.weatherMs << ',' << m.cost.waterMs << ',' << m.cost.ecologyMs
                  << ',' << m.cost.indoorMs << ',' << m.taskWall << ',' << m.workerCpu << ','
                  << 100 * m.workerCpu / (m.wall * s.workers) << '\n';
    }
    return signature;
}

void summarize(Scenario s, const std::vector<Measurement> &rows) {
    std::vector<double> wall;
    double elapsed = 0, cpu = 0;
    for (auto &m : rows) {
        wall.push_back(m.wall);
        elapsed += m.wall;
        cpu += m.workerCpu;
    }
    std::ranges::sort(wall);
    const auto n = wall.size();
    std::cerr << s.name << ',' << n << ',' << (wall[n / 2 - 1] + wall[n / 2]) / 2 << ','
              << wall[(95 * n + 99) / 100 - 1] << ',' << wall.back() << ','
              << 100 * cpu / (elapsed * s.workers) << '\n';
}
} // namespace
int main() {
    std::cout << std::setprecision(12)
              << "case,round,hour,level,worlds,workers,regions,resident_tiles,land_"
                 "cohorts,buildings,rooms,bytes,wall_ms,weather_ms,hydrology_ms,"
                 "ecology_ms,indoor_ms,task_wall_ms,worker_cpu_ms,utilization_pct\n";
    std::cerr << "case,n,p50_ms,p95_ms,max_ms,utilization_pct\n";
    std::array<std::vector<Measurement>, std::size(workloads)> rows;
    std::array<double, rounds> serial{};
    for (unsigned r = 0; r < rounds; ++r) {
        for (size_t i = 0; i < std::size(workloads); ++i) {
            auto s = workloads[i];
            double result = run(s, r + 1, rows[i]);
            if (s.name == "serial")
                serial[r] = result;
            if (s.name == "parallel" && result != serial[r])
                throw std::runtime_error("parallel replay mismatch");
        }
    }
    for (size_t i = 0; i < rows.size(); ++i)
        summarize(workloads[i], rows[i]);
}
