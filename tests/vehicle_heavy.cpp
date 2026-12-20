#include "engine/physics/vehicle_controller.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>

namespace {
namespace r = omg::physics::rigid;
namespace v = omg::physics::vehicle;
using D = glm::dvec3;
using V = glm::vec3;

struct Trial {
    r::World world{1, {64, 128, 384, 16}};
    v::VehicleSystem cars{world};
    r::StaticTable table{r::Grid{D(-384), 768., {1, 1, 1}}, 1};
    r::Gravity gravity{V(0, 0, -9.81f)};
    v::VehicleHandle handle;

    // One upward-facing ribbon sampled from an elevation profile in metres.
    template <class Elevation>
    void start(const v::VehicleSpec &spec, float speed, Elevation z, unsigned strips = 1) {
        std::vector<r::WorldTriangle> faces;
        for (unsigned i = 0; i < strips; ++i) {
            const double x = -384. + 768. * i / strips, next = -384. + 768. * (i + 1) / strips;
            const D a{x, -384, z(x)}, b{next, -384, z(next)}, c{next, 384, z(next)}, d{x, 384, z(x)};
            faces.push_back({a, b, c, faces.size()});
            faces.push_back({a, c, d, faces.size()});
        }
        r::PagePair pages(1);
        r::Command cmd = r::Mount{{0, 1}, r::cook({1, 201}, 1, {}, faces)};
        ASSERT_EQ(r::seal(pages, {1, 1, {&cmd, 1}}), r::Publish::accepted);
        ASSERT_EQ(r::commit(table, pages, 1), r::Commit::applied);
        const auto &wheel = spec.wheels.front();
        const double ride = wheel.staticLength + wheel.radius - wheel.mount.z + spec.com.z;
        const auto q = glm::angleAxis(-float(std::atan(z(1.) - z(0.))), V(0, 1, 0));
        handle =
            cars.spawn({11, spec, {D(0, 0, z(0.)) + glm::dquat(q) * D(0, 0, ride), q}, q * V(speed, 0, 0)});
    }
    const auto &body() const { return cars.current(handle); }
    void advance(v::VehicleInput input, v::RoadWeather weather = {}) {
        ASSERT_EQ(cars.setInput(handle, input), v::CommandStatus::applied);
        ASSERT_EQ(cars.step(gravity, table.view(), weather), v::StepStatus::advanced);
    }
};

constexpr std::array<v::RoadWeather, 4> surfaces{{{}, {.wetness = 1}, {.snow = 1}, {.glaze = 1}}};
constexpr auto level = [](double) { return 0.; };
constexpr float cruise = 20.f;

void brake(const v::VehicleSpec &spec, v::RoadWeather surface, double &distance) {
    Trial rig;
    ASSERT_NO_FATAL_FAILURE(rig.start(spec, cruise, level));
    unsigned ticks = 0;
    while (rig.body().velocity.x > .01f) {
        ASSERT_LT(++ticks, 1800u);
        ASSERT_NO_FATAL_FAILURE(rig.advance({.brake = 1}, surface));
    }
    distance = rig.body().pose.center.x;
    ASSERT_GT(distance, 0.);
    for (unsigned i = 0; i < 120; ++i)
        ASSERT_NO_FATAL_FAILURE(rig.advance({.brake = 1}, surface));
    EXPECT_LT(glm::length(rig.body().velocity), .005f);
}

// Sweep from a wide arc into a tightening turn under cruise control.
// Detect sustained lateral breakaway at a loaded tire, and measure the
// chassis acceleration normal to its actual velocity over that 100 ms.
// Neither the road coefficient nor wheel steering defines the result.
void corner(const v::VehicleSpec &spec, v::RoadWeather surface, double &limit) {
    Trial rig;
    ASSERT_NO_FATAL_FAILURE(rig.start(spec, cruise, level));
    double sum = 0;
    unsigned saturated = 0;
    for (unsigned tick = 0; tick < 600; ++tick) {
        const auto velocity = glm::dvec2(rig.body().velocity);
        const auto speed = glm::length(velocity);
        ASSERT_GT(speed, .8 * cruise);
        const float pedal = std::clamp(.08f + .5f * (cruise - float(speed)), 0.f, 1.f);
        ASSERT_NO_FATAL_FAILURE(
            rig.advance({.throttle = pedal, .steer = std::min(1.f, tick / 480.f)}, surface));
        const auto &n = rig.body();
        const auto delta = glm::dvec2(n.velocity) - velocity;
        const double lateral = (velocity.x * delta.y - velocity.y * delta.x) * 60. / speed;
        const bool sliding =
            std::any_of(n.wheels.begin(), n.wheels.begin() + n.count, [](const auto &wheel) {
                return wheel.load > 0 && wheel.contact == v::WheelContactState::limited &&
                       std::abs(wheel.slipAngle) > .01f;
            });
        if (!sliding) {
            saturated = 0;
            sum = 0;
            continue;
        }
        sum += lateral;
        if (++saturated == 6) {
            limit = sum / saturated;
            ASSERT_GT(limit, 0.);
            return;
        }
    }
    FAIL() << "steering envelope did not reach tire breakaway";
}

TEST(VehicleMedium, BrakingAndCircularBreakawayAcrossAllSurfaces) {
    for (const auto &spec : {v::electricSedan(), v::trailSuv(), v::cityBus(), v::heavyTruck8x4()}) {
        SCOPED_TRACE(spec.mass);
        std::array<double, 4> distance{}, limit{};
        for (unsigned i = 0; i < surfaces.size(); ++i) {
            SCOPED_TRACE(i);
            ASSERT_NO_FATAL_FAILURE(brake(spec, surfaces[i], distance[i]));
            ASSERT_NO_FATAL_FAILURE(corner(spec, surfaces[i], limit[i]));
            std::cout << "mass_kg=" << spec.mass << " surface=" << i << " stop_m=" << distance[i]
                      << " lateral_limit_mps2=" << limit[i] << '\n';
            if (i) {
                EXPECT_GT(distance[i], distance[i - 1]);
                EXPECT_LT(limit[i], limit[i - 1]);
            }
        }
    }
}

TEST(VehicleMedium, HeavyHandbrakeAndHillStartAtTwelveDegrees) {
    const double grade = std::tan(glm::radians(12.));
    for (const auto &spec : {v::cityBus(), v::heavyTruck8x4()}) {
        SCOPED_TRACE(spec.mass);
        Trial rig;
        ASSERT_NO_FATAL_FAILURE(rig.start(spec, 0, [grade](double x) { return x * grade; }));
        constexpr v::VehicleInput park{.handbrake = true};
        for (unsigned tick = 0; tick < 300; ++tick)
            ASSERT_NO_FATAL_FAILURE(rig.advance(park));
        const auto pose = rig.body().pose;
        for (unsigned tick = 0; tick < 600; ++tick) {
            ASSERT_NO_FATAL_FAILURE(rig.advance(park));
            const auto &n = rig.body();
            ASSERT_EQ(n.pose.center, pose.center) << tick;
            ASSERT_EQ(n.pose.rotation, pose.rotation) << tick;
            ASSERT_EQ(n.velocity, V(0)) << tick;
            ASSERT_EQ(n.spin, V(0)) << tick;
        }
        for (unsigned tick = 0; tick < 180; ++tick)
            ASSERT_NO_FATAL_FAILURE(rig.advance({.throttle = 1}));
        auto delta = rig.body().pose.center - pose.center;
        std::cout << "heavy_wheels=" << spec.count << " parked_ticks=600 climb_m=" << delta.x
                  << " rise_m=" << delta.z << '\n';
        EXPECT_GT(delta.x, 1.);
        EXPECT_GT(delta.z, .15);
        EXPECT_GT(rig.body().velocity.x, 0.f);
    }
}

TEST(VehicleMedium, HeavyAxlesStayLoadedAcrossGradeCrest) {
    // A parabolic summit changes grade from +6 to -6 percent over 36 m.
    const auto z = [](double x) {
        double u = std::abs(x - 35.);
        return u <= 18. ? -.06 * u * u / 36. : -.06 * (u - 9.);
    };
    for (const auto &spec : {v::cityBus(), v::heavyTruck8x4()}) {
        SCOPED_TRACE(spec.mass);
        ASSERT_GE(spec.mass, 10000.f);
        ASSERT_LE(spec.mass, 25000.f);
        ASSERT_TRUE(spec.count == 6 || spec.count == 8);
        ASSERT_EQ(std::count_if(spec.wheels.begin(), spec.wheels.begin() + spec.count,
                                [](auto &w) { return w.driven; }),
                  4);
        Trial rig;
        ASSERT_NO_FATAL_FAILURE(rig.start(spec, 10, z, 384));
        unsigned ticks = 0;
        while (rig.body().pose.center.x < 72.) {
            ASSERT_LT(++ticks, 900u);
            auto pedal = std::clamp(.14f + .5f * (10.f - rig.body().velocity.x), 0.f, 1.f);
            ASSERT_NO_FATAL_FAILURE(rig.advance({.throttle = pedal}));
            const auto &n = rig.body();
            for (unsigned i = 0; i < n.count; ++i) {
                ASSERT_GT(n.wheels[i].load, 0.f) << ticks << " wheel=" << i;
                ASSERT_LE(n.wheels[i].compression, spec.wheels[i].travel);
            }
        }
        if (spec.count == 8) {
            for (unsigned i = 0; i < 15; ++i)
                ASSERT_NO_FATAL_FAILURE(rig.advance({.steer = .3f}));
            const auto &w = rig.body().wheels;
            ASSERT_GT(w[2].steer, 0.f);
            ASSERT_GT(w[0].steer, w[2].steer);
        }
    }
}
} // namespace
