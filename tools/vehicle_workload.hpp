#pragma once
// One translation unit per executable: physics_allocations replaces global new.
#include "engine/memory/counting_resource.hpp"
#include "engine/physics/vehicle_controller.hpp"
#include "tools/physics_allocations.hpp"
#include <chrono>
#include <cmath>
#include <stdexcept>
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

namespace workload {
namespace r = omg::physics::rigid;
namespace v = omg::physics::vehicle;
using D = glm::dvec3;
using Clock = std::chrono::steady_clock;
constexpr D anchor{1.e7, -1.e7, 1.e7};
constexpr unsigned warmup = 600, samples = 3000, chunks = 10, triangles = chunks * 32 * 32 * 2;

#if defined(_MSC_VER) && defined(_DEBUG)
constinit std::atomic<std::size_t> crtCalls{};
int __cdecl track(int operation, void *, std::size_t, int, long, const unsigned char *, int) {
    if (operation == _HOOK_ALLOC || operation == _HOOK_REALLOC)
        crtCalls.fetch_add(1, std::memory_order_relaxed);
    return 1;
}
#endif

struct Counts {
    std::size_t pmr, heap;
    std::optional<std::size_t> crt;
    bool empty() const { return !pmr && !heap && (!crt || !*crt); }
};

struct Probes {
    omg::CountingResource pmr;
    std::pmr::memory_resource *old = std::pmr::set_default_resource(&pmr);
#if defined(_MSC_VER) && defined(_DEBUG)
    _CRT_ALLOC_HOOK oldHook = _CrtSetAllocHook(track);
#endif
    ~Probes() {
#if defined(_MSC_VER) && defined(_DEBUG)
        _CrtSetAllocHook(oldHook);
#endif
        std::pmr::set_default_resource(old);
    }
    Counts since(const Counts &baseline) const {
        Counts result{pmr.allocations() - baseline.pmr, newCalls.load() - baseline.heap, {}};
#if defined(_MSC_VER) && defined(_DEBUG)
        result.crt = crtCalls.load() - baseline.crt.value_or(0);
#endif
        return result;
    }
    void verify() const {
        auto before = since({});
        auto *resource = std::pmr::get_default_resource();
        resource->deallocate(resource->allocate(32), 32);
        const auto difference = since(before);
        if (!difference.pmr || !difference.heap || (difference.crt && !*difference.crt))
            throw std::runtime_error("vehicle allocation probe inactive");
    }
};

// Adjacent cooked terrain chunks with a gentle undulation across the travel axis.
void mount(r::StaticTable &table) {
    std::array<r::Command, chunks> commands;
    const auto vertex = [](int x, int y) { return anchor + D(x, y, .04 * std::sin(x * .24)); };
    for (unsigned i = 0; i < chunks; ++i) {
        const int x0 = 128 * int(i);
        std::vector<r::WorldTriangle> faces;
        for (int x = x0; x < x0 + 128; x += 4)
            for (int y = -64; y < 64; y += 4) {
                auto a = vertex(x, y), b = vertex(x + 4, y), c = vertex(x + 4, y + 4), d = vertex(x, y + 4);
                faces.push_back({a, b, c, faces.size()});
                faces.push_back({a, c, d, faces.size()});
            }
        auto mesh = r::cook({1, 100 + i}, 1, {anchor + D(x0, 0, 0), glm::dmat3(1)}, faces);
        commands[i] = r::Mount{{i, 1}, std::move(mesh)};
    }
    r::PagePair pages(chunks);
    if (r::seal(pages, {1, 1, commands}) != r::Publish::accepted ||
        r::commit(table, pages, 1) != r::Commit::applied)
        throw std::runtime_error("vehicle terrain mount failed");
}

struct Sample {
    double us, firstX;
    float firstSpeed;
};
struct Run {
    Counts allocations;
    double minTravel;
};

// Includes command recording, pre-step dispatch, full world step and a 120 Hz
// midpoint sample for each car. Input feedback keeps every car in motion.
Run measure(unsigned cars, std::span<Sample> trace) {
    Probes probes;
    probes.verify();
    r::StaticTable table(r::Grid{anchor + D(0, -64, -64), 128., {chunks, 1, 1}}, chunks);
    mount(table);
    const auto view = table.view();
    const r::Gravity gravity(glm::vec3(0, 0, -9.81f));
    r::World world(cars, {256, 1024, 4096, 64}, {anchor, glm::dmat3(1)}, probes.pmr);
    v::VehicleSystem vehicles(world);
    v::VehicleCommandBuffer commands(cars);
    std::vector<v::VehicleHandle> handles;
    std::vector<v::VehicleSnapshot> display(cars);
    std::vector<double> start(cars);
    const auto lane = [cars](unsigned i) { return anchor.y + 5. * (i - (cars - 1) * .5); };
    for (unsigned i = 0; i < cars; ++i) {
        const D position{anchor.x + 8, lane(i), anchor.z + .54 + .04 * std::sin(8 * .24)};
        handles.push_back(vehicles.spawn({1 + i, v::electricSedan(), {position}, {12, 0, 0}}));
    }

    const auto before = probes.since({});
    for (unsigned tick = 0; tick < warmup + trace.size(); ++tick) {
        if (tick == warmup)
            for (unsigned i = 0; i < cars; ++i)
                start[i] = vehicles.current(handles[i]).pose.center.x;
        const auto begin = Clock::now();
        commands.clear();
        for (unsigned i = 0; i < cars; ++i) {
            const auto &state = vehicles.current(handles[i]);
            const float target = (tick / 180) % 2 ? 11.f : 14.f;
            v::VehicleInput input;
            input.throttle = std::clamp(.15f + .35f * (target - state.velocity.x), 0.f, 1.f);
            input.steer = std::clamp(.04f * float(lane(i) - state.pose.center.y) - .09f * state.velocity.y,
                                     -.2f, .2f);
            commands.push(handles[i], input);
        }
        vehicles.consume(commands);
        const auto status = vehicles.step(gravity, view);
        for (unsigned i = 0; i < cars; ++i)
            display[i] = v::interpolate(vehicles.previous(handles[i]), vehicles.current(handles[i]), .5);
        const auto us = std::chrono::duration<double, std::micro>(Clock::now() - begin).count();
        if (status != v::StepStatus::advanced)
            throw std::runtime_error("vehicle step failed during measurement");
        for (const auto &command : commands.commands())
            if (command.status != v::CommandStatus::applied)
                throw std::runtime_error("vehicle input rejected");
        for (const auto handle : handles) {
            const auto &state = vehicles.current(handle);
            if (!(state.velocity.x > 5 && state.count == 4))
                throw std::runtime_error("vehicle stopped during measurement");
            for (unsigned k = 0; k < state.count; ++k)
                if (state.wheels[k].contact == v::WheelContactState::airborne)
                    throw std::runtime_error("wheel lost ground during measurement");
        }
        if (tick >= warmup)
            trace[tick - warmup] = {us, display.front().pose.center.x - anchor.x,
                                    display.front().velocity.x};
    }
    const auto allocations = probes.since(before);
    for (unsigned i = 0; i < cars; ++i)
        start[i] = vehicles.current(handles[i]).pose.center.x - start[i];
    return {allocations, std::ranges::min(start)};
}
} // namespace workload
