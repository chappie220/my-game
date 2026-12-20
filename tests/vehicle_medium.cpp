#include "engine/physics/vehicle_controller.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <limits>

namespace {
namespace p = omg::physics;
namespace r = p::rigid;
namespace v = p::vehicle;
using D = glm::dvec3;
using V = glm::vec3;
using enum r::Status;
constexpr float invalid = std::numeric_limits<float>::quiet_NaN();

struct Basin {
    D origin;
    glm::dmat3 axes;
    double level;
    V flow{};
    unsigned pendingAt{}, queries{};
    r::World world;
    v::VehicleSystem system;
    v::VehicleHandle car;
    r::StaticTable table;
    r::Gravity gravity;
    std::uint64_t tick{};
    p::WaterQuery query = [this](D point, V up, std::uint64_t t) -> p::WaterResult {
        tick = t;
        if (++queries == pendingAt)
            return p::Pending{};
        const double height = glm::dot(point - origin, axes[2]);
        const double depth = level - height;
        if (depth <= 0)
            return p::Dry{};
        return p::Submerged{
            1, point + depth * D(up), up, float(depth), float(std::min(depth, 1.)), flow, 1000.f};
    };
    Basin(const v::VehicleSpec &spec, double water, double bed, double z, float speed = 0, D center = {},
          glm::dmat3 frame = glm::dmat3(1), glm::quat tilt = {1, 0, 0, 0})
        : origin(center), axes(frame), level(water), world(3, {128, 512, 1536, 128}, {center, frame}),
          system(world), table(r::Grid{center - D(1024), 2048, {1, 1, 1}}, 2),
          gravity(V(-9.81 * frame[2])) {
        auto xy = [&](double x, double y) { return origin + axes * D(x, y, bed); };
        auto a = xy(-490, -490), b = xy(490, -490), c = xy(490, 490), d = xy(-490, 490);
        std::array<r::WorldTriangle, 2> faces{{{a, b, c, 1}, {a, c, d, 2}}};
        r::PagePair pages(1);
        r::Command cmd = r::Mount{{0, 1}, r::cook({1, 101}, 1, {center, frame}, faces)};
        if (r::seal(pages, {1, 1, {&cmd, 1}}) != r::Publish::accepted ||
            r::commit(table, pages, 1) != r::Commit::applied)
            throw std::runtime_error("basin mount failed");
        car = system.spawn(
            {8, spec, {center + axes[2] * z, glm::quat_cast(glm::mat3(axes)) * tilt}, V(axes[0]) * speed});
    }
    const auto &state() const { return system.current(car); }
    r::Status advance(v::VehicleInput input = {}) {
        queries = 0;
        EXPECT_EQ(system.setInput(car, input), v::CommandStatus::applied);
        return system.step(gravity, table.view(), {}, query);
    }
    void run(unsigned ticks, v::VehicleInput input = {}) {
        for (unsigned i = 0; i < ticks; ++i)
            ASSERT_EQ(advance(input), advanced) << i;
    }
    void restart() {
        v::VehicleCommandBuffer commands(1);
        auto &c = commands.push(car, v::RestartEngine{});
        system.consume(commands);
        ASSERT_EQ(c.status, v::CommandStatus::applied);
    }
};
std::uint64_t digest(const v::VehicleSnapshot &s) {
    std::uint64_t hash = 14695981039346656037ull;
    auto add = [&](auto x) {
        for (auto byte : std::bit_cast<std::array<unsigned char, sizeof(x)>>(x))
            hash = (hash ^ byte) * 1099511628211ull;
    };
    for (int i = 0; i < 3; ++i) {
        add(s.pose.center[i]);
        add(s.velocity[i]);
        add(s.spin[i]);
    }
    for (int i = 0; i < 4; ++i)
        add(s.pose.rotation[i]);
    add(s.rpm);
    add(s.gear);
    add(s.reverseLights);
    add(s.brakeLights);
    add(s.fault);
    add(s.restart);
    add(s.exposure);
    add(s.waterDepth);
    add(s.intakeDepth);
    add(s.submergence);
    add(s.thrust);
    add(s.count);
    for (unsigned i = 0; i < s.count; ++i) {
        const auto &w = s.wheels[i];
        add(w.load);
        add(w.friction);
        add(w.roll);
        add(w.steer);
        add(w.contact);
        add(w.omega);
        add(w.slip);
        add(w.slipAngle);
        add(w.waterDepth);
        add(w.compression);
        add(w.absActive);
        add(w.tcsActive);
    }
    return hash;
}
TEST(VehicleMedium, OneSecondExposureDoesNotCountPendingOrRoundLate) {
    auto s = v::trailSuv();
    s.buoyancy.floodSeconds = 1.f;
    Basin t(s, 12., -6., 0.);
    t.run(59);
    ASSERT_EQ(t.state().fault, v::EngineFault::none);
    ASSERT_NEAR(t.state().exposure, 59. / 60., 1.e-12);
    t.pendingAt = 13;
    for (unsigned i = 0; i < 600; ++i)
        ASSERT_EQ(t.advance(), waitingForCoverage);
    EXPECT_EQ(t.state().fault, v::EngineFault::none);
    t.pendingAt = 0;
    t.run(1);
    EXPECT_NEAR(t.state().exposure, 1., 1.e-12);
    EXPECT_EQ(t.state().fault, v::EngineFault::flooded);
}
TEST(VehicleMedium, AmphibianShiftsBothDrivesTogetherAgainstCurrent) {
    auto s = v::amphibiousSuv();
    Basin t(s, 0, -8, 0, 4);
    t.flow = {4, 0, 0};
    constexpr v::VehicleInput reverse{.throttle = .75f, .reverse = true};
    t.run(1, reverse);
    EXPECT_LT(t.state().thrust, 0);
    EXPECT_EQ(t.state().gear, -1);
    EXPECT_TRUE(t.state().reverseLights);
    EXPECT_FALSE(t.state().brakeLights);
    t.run(1, {.throttle = .6f});
    EXPECT_GT(t.state().thrust, 0);
    EXPECT_GT(t.state().gear, 0);
    EXPECT_FALSE(t.state().reverseLights);
    Basin shore(s, .56, 0, .605, 4);
    shore.run(1, reverse);
    EXPECT_EQ(shore.state().thrust, 0);
    EXPECT_GT(shore.state().gear, 0);
    EXPECT_TRUE(shore.state().brakeLights);
    EXPECT_FALSE(shore.state().reverseLights);
}
TEST(VehicleMedium, LateWaterFailureFreezesFleetIncludingOtherImpulses) {
    auto boat = v::utilityBoat();
    Basin a(boat, 0, -8, 0), control(boat, 0, -8, 0);
    v::VehicleHandle second;
    for (auto *t : {&a, &control}) {
        auto h = t->system.spawn({9, boat, {{0, 14, 0}}});
        if (t == &a)
            second = h;
        t->system.attach({nullptr, [](const void *, v::VehicleHandle, const v::VehicleSnapshot &, float) {
                              return v::Wrench{{180, 0, 0}, {0, 0, 14}};
                          }});
        t->run(32, {.throttle = .65f});
        v::VehicleCommandBuffer q(1);
        q.push(t->car, v::ApplyImpulse{{550, 0, 0}, t->state().pose.center});
        t->system.consume(q);
    }
    auto first = digest(a.state()), last = digest(a.system.current(second));
    a.pendingAt = 20;
    ASSERT_EQ(a.advance(), waitingForCoverage);
    EXPECT_EQ(first, digest(a.system.previous(a.car)));
    EXPECT_EQ(last, digest(a.system.previous(second)));
    EXPECT_EQ(first, digest(a.state()));
    EXPECT_EQ(last, digest(a.system.current(second)));
    a.pendingAt = 0;
    a.run(1);
    control.run(1);
    EXPECT_EQ(digest(a.state()), digest(control.state()));
}
TEST(VehicleMedium, StalledPowerStaysOffAcrossPendingAndDryTicks) {
    Basin t(v::trailSuv(), 1.42, 0, .605);
    t.run(14);
    ASSERT_EQ(t.state().fault, v::EngineFault::flooded);
    auto stalled = digest(t.state());
    t.pendingAt = 12;
    for (int i = 0; i < 600; ++i) {
        ASSERT_EQ(t.advance({.throttle = 1}), waitingForCoverage);
        ASSERT_EQ(stalled, digest(t.state()));
        ASSERT_EQ(stalled, digest(t.system.previous(t.car)));
    }
    t.level = -1;
    t.pendingAt = 0;
    ASSERT_EQ(t.system.setInput(t.car, {.throttle = 1}), v::CommandStatus::applied);
    ASSERT_EQ(t.system.step(t.gravity, t.table.view()), advanced);
    EXPECT_EQ(t.state().fault, v::EngineFault::flooded);
    EXPECT_EQ(t.state().intakeDepth, 0);
    EXPECT_EQ(t.state().exposure, 0);
    EXPECT_EQ(t.state().submergence, 0);
    for (unsigned i = 0; i < 4; ++i)
        EXPECT_EQ(t.state().wheels[i].waterDepth, 0);
}
TEST(VehicleMedium, AnalyticHalfImmersionBalancesWeightAndDryPumpCannotDrive) {
    auto spec = v::utilityBoat();
    Basin t(spec, 0, -6, 0);
    t.run(1);
    EXPECT_NEAR(t.state().submergence, .5, 1.e-6);
    EXPECT_NEAR(t.state().velocity.z, 0, 1.e-6);
    auto &cell = spec.buoyancy.cells.front();
    cell.volume *= 2;
    Basin asymmetric(spec, 0, -6, 0);
    asymmetric.run(1);
    EXPECT_LT(asymmetric.state().spin.x, 0);
    EXPECT_GT(asymmetric.state().spin.y, 0);
    Basin dry(spec, -6, -9, 0);
    dry.run(8, {.throttle = 1, .steer = 1});
    EXPECT_EQ(dry.state().thrust, 0);
    EXPECT_EQ(dry.state().velocity.x, 0);
    EXPECT_LT(dry.state().velocity.z, 0);
}
TEST(VehicleMedium, WaterBoundaryAndHullContracts) {
    auto spec = v::utilityBoat();
    auto bad = spec;
    bad.marine.reset();
    EXPECT_THROW(v::validate(bad), std::invalid_argument);
    bad = spec;
    bad.marine->radius = 0;
    EXPECT_THROW(v::validate(bad), std::invalid_argument);
    bad = spec;
    bad.marine->thrust = invalid;
    EXPECT_THROW(v::validate(bad), std::invalid_argument);
    bad = spec;
    bad.buoyancy.cells[0].volume = -2;
    EXPECT_THROW(v::validate(bad), std::invalid_argument);
    bad = spec;
    bad.buoyancy.intakePoint.y = invalid;
    EXPECT_THROW(v::validate(bad), std::invalid_argument);
    bad = spec;
    bad.buoyancy.angularDamping.z = -1;
    EXPECT_THROW(v::validate(bad), std::invalid_argument);
    bad = spec;
    for (auto &c : bad.buoyancy.cells)
        c.center.y = 0;
    EXPECT_THROW(v::validate(bad), std::invalid_argument);
    Basin boat(spec, 0, -5, 0);
    for (int i = 0; i < 5; ++i) {
        boat.query = [i](D pnt, V up, std::uint64_t) {
            p::Submerged wet{1, pnt + D(up), up, 1, 1, {}, 1000};
            if (i == 0)
                wet.density = 0;
            if (i == 1)
                wet.depth = invalid;
            if (i == 2)
                wet.flow.x = invalid;
            if (i == 3)
                wet.normal = {};
            if (i == 4)
                wet.surface.z = invalid;
            return wet;
        };
        EXPECT_THROW(boat.advance(), std::invalid_argument);
        EXPECT_EQ(boat.world.revision(), 0u);
    }
}
TEST(VehicleMedium, PendingAtEveryProbeRollsBackClocksAndMotion) {
    for (auto s : {v::trailSuv(), v::utilityBoat()}) {
        const double height = s.count ? .605 : 0., floor = s.count ? 0. : -5., water = s.count ? .19 : 0.;
        Basin a(s, water, floor, height, 5), b(s, water, floor, height, 5);
        constexpr v::VehicleInput drive{.throttle = .64f, .steer = .11f};
        for (auto *t : {&a, &b}) {
            t->run(50, drive);
            if (s.count) {
                t->level = 1.25;
                t->run(5, drive);
                ASSERT_GT(t->state().exposure, 0);
            }
        }
        const auto before = digest(a.state()), rev = a.world.revision();
        const auto count = s.buoyancy.count + 1 + s.count + unsigned(s.marine.has_value());
        ASSERT_EQ(a.queries, count);
        for (unsigned i = 0; i < 600; ++i) {
            a.pendingAt = 1 + i % count;
            ASSERT_EQ(a.advance(drive), waitingForCoverage);
            ASSERT_EQ(a.queries, a.pendingAt);
            ASSERT_EQ(a.tick, rev);
            ASSERT_EQ(a.world.revision(), rev);
            for (double alpha : {0., .25, .5, .75, 1.})
                ASSERT_EQ(digest(v::interpolate(a.system.previous(a.car), a.state(), alpha)), before);
        }
        a.pendingAt = 0;
        for (unsigned i = 0; i < 60; ++i) {
            ASSERT_EQ(a.advance(drive), advanced);
            ASSERT_EQ(b.advance(drive), advanced);
            ASSERT_EQ(digest(a.state()), digest(b.state()));
        }
        std::cout << "pending probes=" << count << " replay=" << digest(a.state()) << '\n';
    }
}
TEST(VehicleMedium, WheelLoadDragAndCurrent) {
    auto s = v::electricSedan();
    for (double h : {-.5, .18, .45, .86}) {
        Basin t(s, h, 0, .54, 9);
        t.run(40, {.throttle = .18f});
        double load = 0;
        for (unsigned i = 0; i < 4; ++i)
            load += t.state().wheels[i].load;
        std::cout << "depth=" << h << " speed=" << t.state().velocity.x << " load=" << load
                  << " immersion=" << t.state().submergence << '\n';
        if (h < 0) {
            EXPECT_GT(t.state().velocity.x, 8.5);
            EXPECT_GT(load, 15500);
        }
        if (h == .18) {
            EXPECT_GT(t.state().velocity.x, 3);
            EXPECT_LT(t.state().velocity.x, 7.9);
            EXPECT_GT(load, 11000);
        }
        if (h == .45) {
            EXPECT_LT(load, 13800);
            EXPECT_GT(load, 1000);
        }
        if (h == .86)
            EXPECT_LT(load, 1000);
    }
    Basin t(s, 1.1, 0, .54);
    t.flow = {0, 2.8f, 0};
    t.run(240);
    EXPECT_GT(t.state().pose.center.y, 4);
    EXPECT_GT(t.state().pose.center.z, .65);
    EXPECT_EQ(t.state().fault, v::EngineFault::none);
}
TEST(VehicleMedium, IntakeAttitudeLatchingAndDryRestart) {
    auto s = v::trailSuv();
    Basin level(s, .76, -6, .605),
        nose(s, .76, -6, .605, 0, {}, glm::dmat3(1), glm::angleAxis(.2f, V(0, 1, 0)));
    level.run(1);
    nose.run(1);
    EXPECT_EQ(level.state().intakeDepth, 0);
    EXPECT_GT(nose.state().intakeDepth, .22);
    Basin a(s, 1.35, 0, .605, 5), b(s, 1.35, 0, .605, 5);
    for (auto *t : {&a, &b}) {
        t->run(10);
        ASSERT_EQ(t->state().fault, v::EngineFault::none);
        t->run(1);
        ASSERT_EQ(t->state().fault, v::EngineFault::flooded);
        t->restart();
        t->run(1);
        ASSERT_EQ(t->state().restart, v::RestartResult::submerged);
        t->level = -1;
    }
    a.run(160, {.throttle = 1});
    b.run(160);
    EXPECT_EQ(a.state().fault, v::EngineFault::flooded);
    EXPECT_EQ(a.state().rpm, 0);
    EXPECT_EQ(a.state().velocity, b.state().velocity);
    EXPECT_EQ(a.state().pose.center, b.state().pose.center);
    a.restart();
    a.pendingAt = 2;
    ASSERT_EQ(a.advance(), waitingForCoverage);
    a.pendingAt = 0;
    a.run(1);
    EXPECT_EQ(a.state().restart, v::RestartResult::restarted);
    a.run(60, {.throttle = 1});
    EXPECT_EQ(a.state().fault, v::EngineFault::none);
    EXPECT_GT(a.state().velocity.x, b.state().velocity.x + 1);
    Basin ev(v::electricSedan(), 1.15, 0, .54);
    ev.run(60);
    EXPECT_EQ(ev.state().fault, v::EngineFault::none);
    ev.level = 5;
    ev.run(30);
    EXPECT_EQ(ev.state().fault, v::EngineFault::isolated);
}
TEST(VehicleMedium, HydrostaticDampingInStillWater) {
    for (auto s : {v::utilityBoat(), v::amphibiousSuv()}) {
        Basin t(s, 0, -8, .39, 0, {}, glm::dmat3(1), glm::angleAxis(.24f, V(1, 0, 0)));
        double worst = 0;
        for (unsigned i = 0; i < 600; ++i) {
            ASSERT_EQ(t.advance(), advanced);
            if (i >= 540)
                worst =
                    std::max(worst, double(glm::length(t.state().velocity) + glm::length(t.state().spin)));
        }
        std::cout << "draft height=" << t.state().pose.center.z << " submerged=" << t.state().submergence
                  << " residual=" << worst << '\n';
        auto vel = t.state().velocity, spin = t.state().spin;
        std::cout << "vel " << vel.x << " " << vel.y << " " << vel.z << " spin " << spin.x << " " << spin.y
                  << " " << spin.z << '\n';
        EXPECT_LT(worst, .001);
        EXPECT_GT(t.state().submergence, .25);
        EXPECT_LT(t.state().submergence, .8);
        EXPECT_GT((t.state().pose.rotation * V(0, 0, 1)).z, .999);
        if (!s.count)
            EXPECT_NEAR(t.state().pose.center.z, 0., .001);
    }
}
TEST(VehicleMedium, PoweredCruiseSymmetricRudderReverseAndDrift) {
    for (auto s : {v::utilityBoat(), v::amphibiousSuv()}) {
        Basin t(s, 0, -8, 0);
        t.run(900, {.throttle = 1});
        const auto speed = t.state().velocity.x;
        t.run(120, {.throttle = 1});
        std::cout << "speed=" << speed << " final=" << t.state().velocity.x
                  << " thrust=" << t.state().thrust << '\n';
        EXPECT_GT(speed, s.count ? 2.f : 8.f);
        EXPECT_LT(speed, 16);
        EXPECT_NEAR(t.state().velocity.x, speed, .05);
        EXPECT_GT(t.state().thrust, 0);
        Basin left(s, 0, -8, 0, 4), right(s, 0, -8, 0, 4);
        left.run(130, {.throttle = .82f, .steer = .7f});
        right.run(130, {.throttle = .82f, .steer = -.7f});
        std::cout << "rudder " << left.state().pose.center.y << " " << right.state().pose.center.y
                  << " angular=" << left.state().spin.z
                  << " heading=" << (left.state().pose.rotation * V(1, 0, 0)).y << '\n';
        EXPECT_GT(left.state().pose.center.y, .5);
        EXPECT_NEAR(left.state().pose.center.y, -right.state().pose.center.y, .001);
        Basin drift(s, 0, -8, 0);
        drift.flow = {0, 2, 0};
        drift.run(240);
        EXPECT_GT(drift.state().pose.center.y, 4);
        Basin back(s, 0, -8, 0);
        back.run(240, {.throttle = .8f, .reverse = true});
        EXPECT_LT(back.state().velocity.x, -1);
        EXPECT_LT(back.state().thrust, 0);
    }
}
TEST(VehicleMedium, ArbitraryRadialFrameAndPlanetaryPrecision) {
    const auto frame = glm::mat3_cast(glm::angleAxis(1.24, glm::normalize(D(3, 4, 1))));
    auto s = v::utilityBoat();
    const D far = frame[2] * 1.e7;
    Basin a(s, 0, -9, 0), b(s, 0, -9, 0, 0, far, frame);
    auto ocean = [](Basin &t, D centre) {
        t.gravity = r::Gravity(centre, 9.81f);
        t.query = [centre](D pnt, V up, std::uint64_t) -> p::WaterResult {
            const double d = 1.e7 - glm::distance(centre, pnt);
            if (d <= 0)
                return p::Dry{};
            return p::Submerged{15, pnt + D(up) * d, up, float(d), float(std::min(1., d)), {}, 1025};
        };
    };
    ocean(a, {0, 0, -1.e7});
    ocean(b, {});
    double error = 0;
    for (int i = 0; i < 600; ++i) {
        ASSERT_EQ(a.advance({.throttle = .72f}), advanced);
        ASSERT_EQ(b.advance({.throttle = .72f}), advanced);
        error = std::max(error, glm::length(a.state().pose.center -
                                            glm::transpose(frame) * (b.state().pose.center - far)));
    }
    std::cout << "radial error m=" << error << " traveled=" << a.state().pose.center.x << '\n';
    EXPECT_GT(a.state().pose.center.x, 50);
    EXPECT_LT(error, .001);
}
} // namespace
