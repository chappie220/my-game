#pragma once
#include "tools/vehicle_workload.hpp"
#include "game/vehicles/vehicle_presentation.hpp"
#include <type_traits>

namespace workload {
namespace render = omg::vehicles;

struct RenderSample {
    double arm;
    float roll, signal;
    bool obstructed;
    std::uint64_t digest;
};

constexpr unsigned corridorTriangles = 6;

// Analytical collision fixture in the same large-world frame as the physics
// workloads. Orbiting the camera alternates between the side walls and open road.
inline void mountCorridor(r::StaticTable &table) {
    std::array<r::WorldTriangle, corridorTriangles> faces;
    unsigned count = 0;
    auto face = [&](D a, D b, D c, D d) {
        faces[count] = {anchor + a, anchor + b, anchor + c, count + 1};
        ++count;
        faces[count] = {anchor + a, anchor + c, anchor + d, count + 1};
        ++count;
    };
    face({-32, -4, 0}, {360, -4, 0}, {360, 4, 0}, {-32, 4, 0});
    for (double y : {-4., 4.})
        face({-32, y, 0}, {360, y, 0}, {360, y, 6}, {-32, y, 6});
    r::PagePair pages(1);
    r::Command command = r::Mount{{0, 1}, r::cook({1, 91}, 1, {anchor}, faces)};
    if (r::seal(pages, {1, 1, {&command, 1}}) != r::Publish::accepted ||
        r::commit(table, pages, 1) != r::Commit::applied)
        throw std::runtime_error("camera collision fixture mount failed");
}

// Hash scalar bit patterns, never padding, addresses, or timing measurements.
inline std::uint64_t frameDigest(const render::VehiclePresentation &presentation,
                                 const render::VehicleCameraView &camera) {
    std::uint64_t hash = 14695981039346656037ull;
    auto add = [&](auto value) {
        using Bits = std::conditional_t<sizeof(value) == 8, std::uint64_t, std::uint32_t>;
        hash = (hash ^ std::bit_cast<Bits>(value)) * 1099511628211ull;
    };
    for (auto v : {camera.eye, camera.forward, camera.up, camera.anchor})
        for (unsigned i = 0; i < 3; ++i)
            add(v[i]);
    add(camera.arm);
    add(camera.fov);
    add(unsigned(camera.visibility));
    for (const auto &m : presentation.matrices())
        for (unsigned i = 0; i < 4; ++i)
            for (unsigned j = 0; j < 4; ++j)
                add(m[i][j]);
    for (const auto &draw : presentation.draws())
        for (unsigned i = 0; i < 3; ++i)
            add(draw.material.emissive[i]);
    const auto &dash = presentation.dashboard();
    for (float x :
         {dash.kmh, dash.rpm, dash.powerKW, dash.throttlePercent, dash.brakePercent, dash.waterDepth})
        add(x);
    add(dash.gear);
    add(unsigned(dash.range));
    add(unsigned(dash.abs));
    add(unsigned(dash.tcs));
    add(unsigned(dash.handbrake));
    add(unsigned(dash.overturned));
    add(unsigned(dash.righting));
    add(unsigned(dash.fault));
    add(unsigned(dash.mode));
    for (float level : dash.lamps)
        add(level);
    return hash;
}

// One real sedan at 60 Hz with four independent chase updates per commit.
// Only presentation + camera are timed. The allocation probes also include
// the physics tick, input, seat transfer, and replay digest.
inline Run measurePresentation(std::span<Sample> trace, std::span<RenderSample> frames) {
    assert(trace.size() == frames.size());
    Probes probes;
    probes.verify();
    const auto spec = v::electricSedan();
    const auto asset = render::VehicleAsset::load(render::vehicleDirectory() / "electric_sedan.glb", spec);
    render::VehiclePresentation presentation(asset);
    render::VehicleCamera camera(D(asset->socket(asset->cockpit)), spec);
    r::StaticTable table(r::Grid{anchor - D(64), 512., {1, 1, 1}}, 1);
    mountCorridor(table);
    const auto view = table.view();
    const r::Gravity gravity(glm::vec3(0, 0, -9.81f));
    r::World world(1, {64, 128, 384, 16}, {anchor}, probes.pmr);
    omg::physics::CharacterCoupling driver(10, {anchor + D(-.35, 1.51, .001)});
    v::VehicleSystem fleet(world);
    const auto car = fleet.spawn({1, spec, {anchor + D(0, 0, .54)}});
    constexpr unsigned ratio = 4;
    constexpr double dt = 1. / (ratio * 60);
    constexpr auto mode = render::VehicleCameraMode::Chase;
    unsigned hits = 0;
    float maxAngle = 0;
    Activity events;
    std::uint64_t digest = 14695981039346656037ull;
    const auto baseline = probes.since({});
    for (unsigned i = 0; i < warmup + trace.size(); ++i) {
        if (i % ratio == 0) {
            if (i == warmup && fleet.board(car, 0, driver, view, gravity) != v::BoardStatus::opening)
                throw std::runtime_error("render workload boarding failed");
            const bool parked = i < warmup + ratio * 56;
            const float throttle =
                parked ? 0.f : std::clamp(.15f + .35f * (13.f - fleet.current(car).velocity.x), 0.f, 1.f);
            v::VehicleInput input{.throttle = throttle,
                                  .handbrake = parked,
                                  .headlights = true,
                                  .indicator = v::TurnSignal::left};
            if (fleet.setInput(car, input) != v::CommandStatus::applied ||
                fleet.step(gravity, view) != v::StepStatus::advanced)
                throw std::runtime_error("render workload vehicle tick failed");
        }
        const auto &a = fleet.previous(car), &b = fleet.current(car);
        const double alpha = double(i % ratio) / ratio;
        const render::VehicleCameraInput look{mode, .014};
        const auto begin = Clock::now();
        presentation.update(a, b, alpha, anchor, mode);
        const auto eye = camera.update(presentation.sample(), view, dt, look);
        const auto us = std::chrono::duration<double, std::micro>(Clock::now() - begin).count();
        if (i < warmup)
            continue;
        if (eye.visibility == render::CameraVisibility::pending)
            throw std::runtime_error("render workload left static coverage");
        const auto &s = presentation.sample();
        const auto n = i - warmup;
        const unsigned board = i % ratio == 0 && a.seats[0].state == v::OccupantState::OpeningToBoard &&
                               b.seats[0].state == v::OccupantState::Seated;
        events.boards += board;
        trace[n] = {us, s.pose.center.x - anchor.x, s.velocity.x, 0, {board}, 0, s.doors[0]};
        frames[n] = {
            eye.arm, s.wheels[0].roll, presentation.dashboard().lamps[unsigned(render::Lamp::turnLeft)],
            eye.visibility == render::CameraVisibility::obstructed, frameDigest(presentation, eye)};
        digest = (digest ^ frames[n].digest) * 1099511628211ull;
        hits += frames[n].obstructed;
        maxAngle = std::max(maxAngle, std::abs(s.doors[0]));
    }
    if (!hits || hits == trace.size() || events.boards != 1 || maxAngle < spec.doors[0].minimum ||
        !(frames.back().roll > 1.f) ||
        std::ranges::min(frames, {}, &RenderSample::signal).signal ==
            std::ranges::max(frames, {}, &RenderSample::signal).signal)
        throw std::runtime_error(
            "render workload missing occlusion, door motion, signal or wheel rotation");
    return {probes.since(baseline), trace.back().firstX - trace.front().firstX, 0, events, 0, digest};
}
} // namespace workload
