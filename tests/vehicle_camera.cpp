#include "game/vehicles/vehicle_camera.hpp"
#include "engine/core/frame_clock.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/quaternion.hpp>
#include <gtest/gtest.h>
#include <iostream>
#include <limits>
#include <numbers>
#include <vector>

namespace {
using namespace omg::vehicles;
namespace v = omg::physics::vehicle;
namespace r = omg::physics::rigid;
using D = glm::dvec3;
constexpr D origin(1.e7, -1.e7, 1.e7);
constexpr D cockpit(.47, .46, .42);
constexpr double dt = 1. / 240.;
constexpr double pi = std::numbers::pi;
constexpr VehicleCameraConfig cameraConfig{};

struct Road {
    std::vector<r::WorldTriangle> triangles;

    void face(D a, D b, D c, D d) {
        triangles.push_back({origin + a, origin + b, origin + c, triangles.size() + 1});
        triangles.push_back({origin + a, origin + c, origin + d, triangles.size() + 1});
    }
    void plane(double z, double grade = 0.) {
        const auto point = [&](double x, double y) { return D(x, y, z + x * grade); };
        face(point(-20, -20), point(20, -20), point(20, 20), point(-20, 20));
    }
    void mount(r::StaticTable &table) const {
        r::PagePair pair(1);
        const r::Command cmd = r::Mount{{0, 1}, r::cook({1, 87}, 1, {origin}, triangles)};
        ASSERT_EQ(r::seal(pair, {1, 1, {&cmd, 1}}), r::Publish::accepted);
        ASSERT_EQ(r::commit(table, pair, 1), r::Commit::applied);
    }
};
const r::Grid grid{origin - D(32), 64., {1, 1, 1}};
void openSky(r::StaticTable &table) {
    Road open;
    open.plane(-16.);
    open.mount(table);
}
using enum VehicleCameraMode;

TEST(VehiclePresentation, ThousandChaseSweepsAlongAlleyTunnelPillarAndSteepGrade) {
    enum class Hazard { alley, tunnel, pillar, grade };
    r::StaticTable sky(grid, 1);
    openSky(sky);
    auto clear = sky.view();
    const auto car = v::electricSedan();
    constexpr double width = 1.85, radius = 2.85, spring = .55, pillar = -3.25, slope = .56;
    constexpr int sides = 14;
    double minimum = 100.;
    unsigned hits = 0;
    for (auto hazard : {Hazard::alley, Hazard::tunnel, Hazard::pillar, Hazard::grade}) {
        const double grade = hazard == Hazard::grade ? slope : 0.;
        Road road;
        road.plane(0., grade);
        if (hazard == Hazard::alley)
            for (double y : {width, -width})
                road.face({-20, y, 0}, {20, y, 0}, {20, y, 8}, {-20, y, 8});
        if (hazard == Hazard::tunnel) {
            // Extruded arch with flat facets. Check every face's signed
            // distance independently of the engine's triangle sweep.
            const auto rib = [](double x, int i) {
                const double a = pi * i / sides;
                return D(x, radius * std::cos(a), spring + radius * std::sin(a));
            };
            for (int i = 0; i < sides; ++i)
                road.face(rib(-20, i), rib(-20, i + 1), rib(20, i + 1), rib(20, i));
        }
        if (hazard == Hazard::pillar) {
            for (double x : {pillar - 1, pillar})
                road.face({x, -1, 0}, {x, 1, 0}, {x, 1, 9}, {x, -1, 9});
            for (double y : {-1., 1.})
                road.face({pillar - 1, y, 0}, {pillar, y, 0}, {pillar, y, 9}, {pillar - 1, y, 9});
        }
        r::StaticTable table(grid, 1);
        road.mount(table);
        auto confined = table.view();
        const auto turn = glm::angleAxis(-std::atan(grade), D(0, 1, 0));
        const D forward = turn * D(1, 0, 0), normal = turn * D(0, 0, 1);
        for (unsigned i = 0; i < 250; ++i) {
            SCOPED_TRACE(testing::Message() << int(hazard) << " trial " << i);
            VehicleCamera camera(cockpit, car);
            v::VehicleSnapshot sample;
            const double speed = 35. * i / 249.;
            sample.pose.center = origin + forward * (.35 + .3 * std::cos(i * .7)) + .54 * normal;
            sample.velocity = glm::vec3(forward * speed);
            sample.pose.rotation = glm::quat(turn);
            const auto open = camera.update(sample, clear, dt, {});
            ASSERT_EQ(open.visibility, CameraVisibility::clear);
            const double f = std::sin(1.17 * i);
            double yaw = .08 * f, pitch = -.16;
            switch (hazard) {
            case Hazard::alley:
                yaw = (i % 2 ? 1 : -1) * (pi / 2 + .51 * f);
                break;
            case Hazard::tunnel:
                pitch = -1.1 + .25 * f;
                yaw = f;
                break;
            case Hazard::pillar:
                break;
            case Hazard::grade:
                pitch = .88 + .35 * f;
                yaw = f;
                break;
            }
            sample.pose.center += dt * speed * forward;
            const auto hit = camera.update(sample, confined, dt, {Chase, yaw, pitch + glm::radians(12.)});
            ASSERT_EQ(hit.visibility, CameraVisibility::obstructed);
            ASSERT_GT(hit.arm, 0.);
            ASSERT_LT(hit.arm, open.arm);
            ++hits;
            for (double t : {0., .25, .5, .75, 1.}) {
                const D p = hit.anchor - origin - t * hit.arm * hit.forward;
                double gap = glm::dot(p, normal);
                if (hazard == Hazard::alley)
                    gap = std::min(gap, width - std::abs(p.y));
                if (hazard == Hazard::pillar)
                    gap = std::min(gap, p.x - pillar);
                if (hazard == Hazard::tunnel) {
                    for (int k = 0; k < sides; ++k) {
                        const double a = (k + .5) * pi / sides;
                        const double offset = p.y * std::cos(a) + (p.z - spring) * std::sin(a);
                        gap = std::min(gap, radius * std::cos(.5 * pi / sides) - offset);
                    }
                }
                minimum = std::min(minimum, gap);
                ASSERT_GE(gap, cameraConfig.radius - 1.e-6);
            }
            ASSERT_LT(glm::distance(hit.eye, hit.anchor - hit.arm * hit.forward), 1.e-7);
            const auto released = camera.update(sample, clear, dt, {});
            ASSERT_GT(released.arm, hit.arm);
            ASSERT_LT(released.arm, open.arm);
        }
    }
    EXPECT_EQ(hits, 1000u);
    std::cout << "swept_hits=" << hits << " min_clearance_m=" << minimum << '\n';
}
TEST(VehiclePresentation, VehicleLookIsImmediateAt120And240Hz) {
    r::StaticTable sky(grid, 1);
    openSky(sky);
    const auto clear = sky.view();
    const auto car = v::electricSedan();
    // Sideways planetary frame at ten million metres. The same input
    // must be visible on all frames including those with no physics tick.
    const glm::quat q(.5f, .5f, .5f, .5f);
    for (auto mode : {Cockpit, Chase})
        for (int hz : {120, 240}) {
            VehicleCamera camera(cockpit, car);
            omg::FrameClock clock;
            v::VehicleSnapshot current;
            current.pose.center = origin;
            current.pose.rotation = q;
            current.velocity = {0, 1, 0};
            auto previous = current;
            double heading = 0., tilt = mode == Chase ? glm::radians(-12.) : 0., worst = 0;
            unsigned ticks = 0;
            for (int frame = 0; frame < hz * 8; ++frame) {
                const auto time = clock.advance(1. / hz);
                if (time.fixedSteps) {
                    ++ticks;
                    previous = current;
                    current.pose.center.y += time.fixedDelta;
                }
                const auto pose = v::interpolate(previous, current, time.alpha);
                const double dx = .016 + .004 * std::sin(.17 * frame);
                const double dy = .003 * std::cos(.042 * frame);
                heading += dx;
                tilt += dy;
                const auto view = camera.update(pose, clear, time.elapsed, {mode, dx, dy});
                const D local = glm::conjugate(glm::dquat(q)) * view.forward;
                const double error =
                    std::abs(std::remainder(std::atan2(local.y, local.x) - heading, 2 * pi));
                worst = std::max(worst, error);
                ASSERT_LT(error, 1.e-6) << frame;
                ASSERT_NEAR(std::asin(local.z), tilt, 1.e-6);
                ASSERT_NEAR(glm::length(view.forward), 1., 1.e-8);
                ASSERT_NEAR(glm::dot(view.forward, view.up), 0., 1.e-8);
                if (mode == Cockpit) {
                    auto expected = pose.pose.center + glm::dquat(q) * (cockpit - D(car.com));
                    ASSERT_LT(glm::distance(view.eye, expected), 1.e-6);
                }
            }
            EXPECT_EQ(ticks, 480u);
            std::cout << "mode=" << int(mode) << " hz=" << hz << " max_yaw_rad=" << worst << '\n';
        }
}
TEST(VehiclePresentation, CockpitFiltersSuspensionAndResetsOnFocusLoss) {
    r::StaticTable sky(grid, 1);
    openSky(sky);
    const auto clear = sky.view();
    const auto car = v::electricSedan();
    VehicleCamera camera(cockpit, car);
    v::VehicleSnapshot pose;
    pose.pose.center = origin;
    const auto rest = camera.update(pose, clear, dt, {Cockpit});
    double raw = 0., filtered = 0.;
    for (unsigned i = 0; i < 960; ++i) {
        // Alternating heave under a 60 Hz axle, linearly sampled at 240 Hz.
        const double height = .022 * (std::abs(int(i % 8) - 4) - 2) / 2;
        pose.pose.center.z = origin.z + height;
        const auto v = camera.update(pose, clear, dt, {Cockpit});
        if (i > 240) {
            filtered += std::abs(v.eye.z - rest.eye.z);
            raw += std::abs(height);
        }
    }
    EXPECT_LT(filtered / raw, .15);
    std::cout << "heave_ratio=" << filtered / raw << '\n';
    pose.pose.rotation = glm::angleAxis(.28f, glm::vec3(0, 1, 0));
    auto tilted = camera.update(pose, clear, dt, {Cockpit});
    EXPECT_LT(std::abs(tilted.forward.z), .03);
    for (int i = 0; i < 240; ++i)
        tilted = camera.update(pose, clear, dt, {Cockpit});
    EXPECT_NEAR(tilted.forward.z, -std::sin(.28), 1.e-6);
    pose.pose.center = origin;
    pose.pose.rotation = {1, 0, 0, 0};
    camera.update(pose, clear, dt, {Cockpit, 1., .5});
    camera.reset();
    auto resumed = camera.update(pose, clear, dt, {Cockpit});
    EXPECT_EQ(rest.eye, resumed.eye);
    EXPECT_EQ(rest.forward, resumed.forward);
    camera.update(pose, clear, dt, {Cockpit, .9, .6});
    for (int i = 0; i < 720; ++i)
        resumed = camera.update(pose, clear, dt, {Cockpit, 0, 0, false, true});
    EXPECT_LT(glm::distance(rest.forward, resumed.forward), 1.e-6);
}
TEST(VehiclePresentation, ChaseSpeedReverseManualOverrideAndUnknownCoverage) {
    r::StaticTable sky(grid, 1), missing(grid, 1);
    openSky(sky);
    const auto clear = sky.view();
    VehicleCamera camera(cockpit, v::electricSedan());
    v::VehicleSnapshot pose;
    pose.pose.center = origin;
    const auto parked = camera.update(pose, clear, dt, {});
    pose.velocity.x = 35;
    auto fast = camera.update(pose, clear, dt, {});
    EXPECT_GT(fast.arm, parked.arm);
    EXPECT_LT(fast.arm, parked.arm + .1);
    for (unsigned i = 0; i < 360; ++i)
        fast = camera.update(pose, clear, dt, {});
    EXPECT_GT(fast.arm, parked.arm + 2.);
    EXPECT_GT(fast.fov, parked.fov + .2);
    pose.gear = -1;
    for (unsigned i = 0; i < 30; ++i)
        EXPECT_EQ(camera.update(pose, clear, dt, {}).forward, parked.forward);
    pose.velocity.x = -3;
    const auto turning = camera.update(pose, clear, dt, {});
    EXPECT_GT(turning.forward.y, 0.);
    EXPECT_GT(turning.forward.x, .9);
    const auto heading = [](auto v) { return std::atan2(v.forward.y, v.forward.x); };
    const auto manual = camera.update(pose, clear, dt, {Chase, -.2});
    EXPECT_NEAR(heading(manual) - heading(turning), -.2, 1.e-6);
    for (int i = 0; i < 90; ++i)
        EXPECT_EQ(camera.update(pose, clear, dt, {Chase, 0, 0, true}).forward, manual.forward);
    for (int i = 0; i < 720; ++i)
        fast = camera.update(pose, clear, dt, {Chase, 0, 0, false, true});
    EXPECT_LT(fast.forward.x, -.95);
    const auto blocked = camera.update(pose, missing.view(), dt, {});
    EXPECT_EQ(blocked.visibility, CameraVisibility::pending);
    EXPECT_EQ(blocked.arm, 0.);
    EXPECT_EQ(blocked.eye, blocked.anchor);
    const auto back = camera.update(pose, clear, dt, {});
    EXPECT_GT(back.arm, 0.);
    EXPECT_LT(back.arm, .5);
}
TEST(VehiclePresentation, VehicleCameraBoundariesRejectBeforeConsumingDeltas) {
    constexpr double invalid = std::numeric_limits<double>::quiet_NaN();
    const auto car = v::electricSedan();
    EXPECT_THROW(VehicleCamera(cockpit, car, {.radius = -1}), std::invalid_argument);
    EXPECT_THROW(VehicleCamera(D(invalid), car), std::invalid_argument);
    EXPECT_THROW(VehicleCamera(cockpit, car, {.restFov = pi}), std::invalid_argument);
    EXPECT_THROW(VehicleCamera(cockpit, car, {.returnRate = invalid}), std::invalid_argument);
    r::StaticTable sky(grid, 1);
    openSky(sky);
    const auto clear = sky.view();
    VehicleCamera camera(cockpit, car);
    v::VehicleSnapshot pose;
    pose.pose.center = origin;
    const auto input = VehicleCameraInput{Cockpit, .5, -.3};
    const auto look = camera.update(pose, clear, dt, input);
    EXPECT_THROW(camera.update(pose, clear, invalid, input), std::invalid_argument);
    EXPECT_THROW(camera.update(pose, clear, dt, {Cockpit, invalid}), std::invalid_argument);
    EXPECT_THROW(camera.update(pose, clear, 0., input), std::invalid_argument);
    auto bad = pose;
    bad.pose.center.x = invalid;
    EXPECT_THROW(camera.update(bad, clear, dt, input), std::invalid_argument);
    bad = pose;
    bad.pose.rotation = {0, 0, 0, 0};
    EXPECT_THROW(camera.update(bad, clear, dt, input), std::invalid_argument);
    EXPECT_EQ(look.forward, camera.update(pose, clear, dt, {Cockpit}).forward);
}
} // namespace
