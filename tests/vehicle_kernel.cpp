#include "engine/physics/vehicle_controller.hpp"
#include <gtest/gtest.h>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <iostream>
#include <limits>

namespace {
namespace v = omg::physics::vehicle;
namespace r = omg::physics::rigid;
using D = glm::dvec3;
using V = glm::vec3;
using enum r::Status;
constexpr float nanValue = std::numeric_limits<float>::quiet_NaN();
struct Rig {
    D origin;
    r::World world;
    v::VehicleSystem cars;
    r::StaticTable table;
    r::PagePair pages{1};
    r::Gravity gravity{V(0, 0, -9.81f)};
    unsigned epoch = 0;
    double slope;
    v::VehicleHandle car;
    static constexpr int count = 12;
    void change(r::Command command) {
        ++epoch;
        ASSERT_EQ(r::seal(pages, {epoch, epoch, {&command, 1}}), r::Publish::accepted);
        ASSERT_EQ(r::commit(table, pages, epoch), r::Commit::applied);
        table.reclaim();
    }
    void mount(unsigned i, unsigned generation) {
        double x = 64. * i - 32;
        auto point = [&](double u, double y) { return origin + D(u, y, slope * u); };
        D a = point(x, -32), b = point(x + 64, -32), c = point(x + 64, 32), d = point(x, 32);
        std::array<r::WorldTriangle, 2> faces{{{a, b, c, 1}, {a, c, d, 2}}};
        change(r::Mount{{i, generation}, r::cook({1, 200 + i}, generation, {origin}, faces)});
    }
    explicit Rig(float speed = 0, v::VehicleSpec spec = v::electricSedan(), double angle = 0, D anchor = {})
        : origin(anchor), world(4, {128, 512, 1536, 128}, {anchor}), cars(world),
          table(r::Grid{anchor - D(32), 64, {count, 1, 1}}, 2), slope(std::tan(glm::radians(angle))) {
        for (unsigned i = 0; i < (angle ? 1 : count); ++i)
            mount(i, 1);
        auto q = glm::angleAxis(-glm::radians(float(angle)), V(0, 1, 0));
        auto &w = spec.wheels[0];
        double height = w.staticLength + w.radius - w.mount.z + spec.com.z;
        car = cars.spawn({11, spec, {origin + glm::dquat(q) * D(0, 0, height), q}, q * V(speed, 0, 0)});
    }
    const auto &state() const { return cars.current(car); }
    void drive(int n, v::VehicleInput input = {}, v::RoadWeather weather = {}) {
        ASSERT_EQ(cars.setInput(car, input), v::CommandStatus::applied);
        auto view = table.view();
        for (int i = 0; i < n; ++i)
            ASSERT_EQ(cars.step(gravity, view, weather), advanced) << i;
    }
};
void same(const v::VehicleSnapshot &a, const v::VehicleSnapshot &b) {
    EXPECT_EQ(a.pose.center, b.pose.center);
    EXPECT_EQ(a.pose.rotation, b.pose.rotation);
    EXPECT_EQ(a.velocity, b.velocity);
    EXPECT_EQ(a.spin, b.spin);
    EXPECT_EQ(a.rpm, b.rpm);
    EXPECT_EQ(a.gear, b.gear);
    EXPECT_EQ(a.brakeLights, b.brakeLights);
    EXPECT_EQ(a.reverseLights, b.reverseLights);
    for (unsigned i = 0; i < a.count; ++i) {
        const auto &l = a.wheels[i], &r = b.wheels[i];
        EXPECT_EQ(l.contact, r.contact);
        EXPECT_EQ(l.roll, r.roll);
        EXPECT_EQ(l.omega, r.omega);
        EXPECT_EQ(l.steer, r.steer);
        EXPECT_EQ(l.compression, r.compression);
        EXPECT_EQ(l.slip, r.slip);
        EXPECT_EQ(l.slipAngle, r.slipAngle);
        EXPECT_EQ(l.load, r.load);
        EXPECT_EQ(l.friction, r.friction);
    }
}
TEST(VehicleKernel, RejectsInvalidBoundaryData) {
    for (auto s : {v::electricSedan(), v::trailSuv(), v::utilityTruck()}) {
        v::validate(s);
        s.mass = -1;
        EXPECT_THROW(v::validate(s), std::invalid_argument);
        s.mass = 1500;
        s.wheels[0].radius = 0;
        EXPECT_THROW(v::validate(s), std::invalid_argument);
        s.wheels[0].radius = .35f;
        s.wheels[1].axis = {};
        EXPECT_THROW(v::validate(s), std::invalid_argument);
    }
    auto s = v::electricSedan();
    s.drive.curve[1].nm = nanValue;
    EXPECT_THROW(v::validate(s), std::invalid_argument);
    Rig t;
    EXPECT_THROW(t.cars.setInput(t.car, {nanValue}), std::invalid_argument);
    EXPECT_THROW(auto result = t.cars.step(t.gravity, t.table.view(), {nanValue}), std::invalid_argument);
    EXPECT_THROW(v::interpolate(t.state(), t.state(), nanValue), std::invalid_argument);
    t.world.configure({.04});
    EXPECT_THROW(auto result = t.cars.step(t.gravity, t.table.view()), std::invalid_argument);
}
TEST(VehicleKernel, GenerationNeverRevives) {
    Rig t;
    v::VehicleCommandBuffer q(4);
    auto first = t.car;
    for (unsigned i = 0; i < 10000; ++i) {
        q.clear();
        q.push(t.car, v::Destroy{});
        auto &spawn = q.push({}, v::Spawn{11, v::electricSedan(), {{0, 0, .54}}});
        auto &stale = q.push(t.car, v::ApplyImpulse{{1, 0, 0}, {}});
        t.cars.consume(q);
        ASSERT_EQ(stale.status, v::CommandStatus::staleHandle);
        ASSERT_EQ(t.cars.setInput(first, {}), v::CommandStatus::staleHandle);
        ASSERT_EQ(spawn.target.slot, first.slot);
        ASSERT_NE(spawn.target.generation, t.car.generation);
        t.car = spawn.target;
    }
    EXPECT_THROW(t.cars.current(first), std::invalid_argument);
}
TEST(VehicleKernel, RadialGravityAtTenMillionCrossesChunkSeams) {
    Rig t(0, v::electricSedan(), 0, {0, 0, 1.e7});
    t.gravity = r::Gravity(D(0), 9.81f);
    double drift = 0, heave = 0;
    for (int i = 0; i < 600; ++i) {
        t.drive(1, {.throttle = .85f});
        auto p = t.state().pose.center - t.origin;
        drift = std::max(drift, std::abs(p.y));
        heave = std::max(heave, std::abs(p.z - .54));
        for (unsigned j = 0; j < 4; ++j)
            ASSERT_GT(t.state().wheels[j].load, 0);
    }
    std::cout << "distance=" << t.state().pose.center.x << " drift=" << drift << " heave=" << heave << '\n';
    EXPECT_GT(t.state().pose.center.x, 175);
    EXPECT_LT(drift, .001);
    EXPECT_LT(heave, .015);
}
TEST(VehicleKernel, MissingCellsFreezeEntireWorldAndQueuedImpulse) {
    Rig t(15), ref(15);
    for (auto *a : {&t, &ref}) {
        a->drive(119, {.throttle = .17f});
        v::VehicleCommandBuffer q(1);
        q.push(a->car, v::ApplyImpulse{{800, 0, 0}, a->state().pose.center});
        a->cars.consume(q);
        if (a == &t)
            a->cars.consume(q);
    }
    auto saved = t.state();
    ASSERT_LT(saved.pose.center.x, 32);
    t.change(r::Unmount{{1, 1}, {1, 201}});
    for (int i = 0; i < 600; ++i) {
        ASSERT_EQ(t.cars.step(t.gravity, t.table.view()), waitingForCoverage);
        for (auto &state : t.world.snapshot().bodies) {
            EXPECT_EQ(state.previous.center, state.current.center);
            EXPECT_EQ(state.previous.rotation, state.current.rotation);
        }
        for (double alpha : {0., .25, .5, 1.})
            same(saved, v::interpolate(t.cars.previous(t.car), t.state(), alpha));
    }
    t.mount(1, 2);
    t.drive(1);
    ref.drive(1);
    same(ref.state(), t.state());
    EXPECT_GT(t.state().pose.center.x, saved.pose.center.x);
}
TEST(VehicleKernel, WorldRejectAfterTireSolveRollsBackAllVehicles) {
    Rig t(4);
    t.drive(30);
    auto b = t.world.create({14, {{r::Ball{.5f}}}, {{0, 31.49, 2}}, {0, 5, 0}});
    auto original = t.state();
    ASSERT_EQ(t.cars.step(t.gravity, t.table.view()), waitingForCoverage);
    same(original, t.state());
    same(original, t.cars.previous(t.car));
    auto *state = t.world.state(t.cars.chassis(t.car));
    EXPECT_EQ(state->velocity, original.velocity);
    EXPECT_EQ(state->spin, original.spin);
    t.world.destroy(b);
    t.drive(1);
}
TEST(VehicleKernel, ParkingEquilibriumAndIceBreakaway) {
    for (double degrees : {0., 12.}) {
        Rig t(0, v::electricSedan(), degrees);
        const v::VehicleInput park{.handbrake = true};
        t.drive(240, park);
        t.world.reframe({{}, glm::mat3_cast(glm::angleAxis(1.1, D(0, 1, 0)))});
        auto base = t.state();
        double drift = 0, peak = 0, spin = 0;
        for (unsigned k = 0; k < 600; ++k) {
            t.drive(1, park);
            drift = std::max(drift, glm::distance(base.pose.center, t.state().pose.center));
            peak = std::max(peak, double(glm::length(t.state().velocity)));
            spin = std::max(spin, double(glm::length(t.state().spin)));
        }
        std::cout << "park " << degrees << " drift=" << drift << " v=" << peak << " spin=" << spin << '\n';
        EXPECT_EQ(drift, 0);
        EXPECT_EQ(peak, 0);
        EXPECT_EQ(spin, 0);
        if (degrees) {
            t.drive(90, park, {.glaze = 1});
            EXPECT_LT(t.state().pose.center.x, -.2);
        }
    }
}
TEST(VehicleKernel, CompressionStopRecoversByImpulseAndSpawnIsConsumedOnce) {
    Rig t;
    v::VehicleCommandBuffer q(1);
    auto &cmd = q.push({}, v::Spawn{8, v::electricSedan(), {{0, 5, .31}}, {0, 0, -3}});
    t.cars.consume(q);
    t.cars.consume(q);
    ASSERT_EQ(cmd.status, v::CommandStatus::applied);
    ASSERT_EQ(t.world.snapshot().bodies.size(), 2u);
    const auto h = cmd.target;
    t.drive(1);
    const auto &s = t.cars.current(h);
    EXPECT_GT(s.velocity.z, 0);
    EXPECT_NEAR(s.pose.center.z, .31 + s.velocity.z / 60, 1.e-6);
    for (unsigned j = 0; j < 4; ++j)
        EXPECT_EQ(s.wheels[j].compression, v::electricSedan().wheels[j].travel);
    t.drive(240);
    EXPECT_NEAR(t.cars.current(h).pose.center.z, .54, .002);
}
TEST(VehicleKernel, PitchAndAntiRoll) {
    Rig t;
    t.drive(85, {.throttle = 1});
    EXPECT_GT((t.state().pose.rotation * V(1, 0, 0)).z, .006f);
    t.drive(20, {.brake = 1});
    EXPECT_LT((t.state().pose.rotation * V(1, 0, 0)).z, -.006f);
    auto tilt = [](float k) {
        auto s = v::electricSedan();
        for (auto &w : s.wheels)
            w.antiRoll = k;
        Rig a(17, s);
        a.drive(38, {.throttle = .18f, .steer = .37f});
        return (a.state().pose.rotation * V(0, 1, 0)).z;
    };
    auto free = tilt(0), stiff = tilt(35000);
    std::cout << "tilt " << free << " " << stiff << '\n';
    EXPECT_GT(stiff, .005f);
    EXPECT_LT(stiff, .72f * free);
}
TEST(VehicleKernel, WetEmergencySteeringAndTractionControl) {
    for (bool assist : {false, true}) {
        Rig t(22);
        t.drive(45, {.brake = 1, .steer = .5f, .abs = assist}, {.wetness = 1});
        auto &w = t.state().wheels[0];
        std::cout << "abs=" << assist << " y=" << t.state().pose.center.y << " omega=" << w.omega << '\n';
        if (assist) {
            for (unsigned i = 0; i < 4; ++i)
                EXPECT_GT(t.state().wheels[i].omega, 15);
            EXPECT_GT(t.state().pose.center.y, .38);
            EXPECT_TRUE(w.absActive);
        } else {
            EXPECT_EQ(w.omega, 0);
            EXPECT_LT(t.state().pose.center.y, .22);
        }
        Rig a;
        a.drive(40, {.throttle = 1, .tcs = assist}, {.snow = 1});
        EXPECT_EQ(a.state().wheels[0].tcsActive, assist);
        if (assist)
            EXPECT_LT(a.state().wheels[0].slip, .2f);
        else
            EXPECT_GT(a.state().wheels[0].slip, 1.f);
    }
}
TEST(VehicleKernel, WeatherStoppingDistancesAndWind) {
    double last = 0;
    for (auto weather :
         {v::RoadWeather{}, v::RoadWeather{1}, v::RoadWeather{0, 1}, v::RoadWeather{0, 0, 1}}) {
        Rig t(20);
        unsigned steps = 0;
        while (t.state().velocity.x > .01f && ++steps < 1500)
            t.drive(1, {.brake = 1}, weather);
        ASSERT_LT(steps, 1500u);
        auto x = t.state().pose.center.x;
        std::cout << "braking m=" << x << '\n';
        EXPECT_GT(x, last);
        last = x;
        // A locked tire constrains the contact patch. The COM still moves
        // longitudinally while the chassis recovers from brake dive.
        auto footprint = [&] {
            auto up = t.state().pose.rotation * V(0, 0, 1);
            return t.state().pose.center.x - t.state().pose.center.z * up.x / up.z;
        };
        double patch = footprint();
        t.drive(180, {.brake = 1}, weather);
        std::cout << "COM rebound=" << t.state().pose.center.x - x
                  << " patch displacement=" << footprint() - patch << '\n';
        EXPECT_NEAR(footprint(), patch, .001);
        const auto steady = t.state().pose.center;
        t.drive(600, {.brake = 1}, weather);
        EXPECT_LT(glm::distance(steady, t.state().pose.center), 1.e-7);
    }
    Rig t(10);
    t.drive(40, {.throttle = .2f}, {.wind = {0, 25, 0}});
    EXPECT_GT(t.state().velocity.y, 0);
}
TEST(VehicleKernel, RegenerationReverseAndAutomaticHysteresis) {
    Rig t(11);
    t.drive(120);
    EXPECT_LT(t.state().velocity.x, 10);
    EXPECT_TRUE(t.state().brakeLights);
    t.drive(240, {.throttle = .5f, .reverse = true});
    EXPECT_TRUE(t.state().reverseLights);
    EXPECT_LT(t.state().velocity.x, -1);
    Rig fuel(0, v::trailSuv());
    int peak = 1, previous = 1, last = -50;
    for (int i = 0; i < 920; ++i) {
        fuel.drive(1, i < 650 ? v::VehicleInput{1} : v::VehicleInput{.brake = .88f});
        auto gear = fuel.state().gear;
        if (gear != previous) {
            EXPECT_GT(i - last, 15);
            last = i;
            previous = gear;
            peak = std::max(gear, peak);
        }
    }
    std::cout << "peak gear=" << peak << '\n';
    EXPECT_GE(peak, 3);
    EXPECT_EQ(previous, 1);
}
TEST(VehicleKernel, GuardRailDeflectsAndCrateExchangesMomentum) {
    Rig t(15);
    auto q = glm::angleAxis(.32f, V(0, 0, 1));
    t.world.create(
        {18, {{r::Box{{.17f, 12, 1}}}}, {{10, 0, 1}, q}, {}, {}, r::Motion::fixed, {}, {.3f, .19f, .64f}});
    t.drive(39, {.throttle = .15f});
    std::cout << "impact " << t.state().velocity.x << " " << t.state().velocity.y << '\n';
    EXPECT_LT(t.state().velocity.x, 0);
    EXPECT_LT(t.state().velocity.y, -1);
    EXPECT_LT(t.state().pose.center.x, 9);
    Rig b(15);
    auto crate = b.world.create({3, {{r::Box{{.5f, .5f, .5f}}, {}, {1, 0, 0, 0}, 250}}, {{10, 0, .51}}});
    b.drive(42, {.throttle = .15f});
    EXPECT_GT(b.world.state(crate)->velocity.x, 2);
    EXPECT_LT(b.state().velocity.x, 14.5);
}
TEST(VehicleKernel, BallisticModuleWrenchMatchesImpulseAndGravity) {
    r::World world(1, {64, 128, 512, 16});
    v::VehicleSystem cars(world);
    Rig ground;
    auto s = v::electricSedan();
    s.aero = {0, 0, 0};
    auto h = cars.spawn({7, s, {{0, 0, 8}}});
    cars.attach({nullptr, [](const void *, v::VehicleHandle, const v::VehicleSnapshot &, float) {
                     return v::Wrench{{3300, 0, 1650 * 9.81f}, {0, 0, 120}};
                 }});
    for (int i = 0; i < 60; ++i)
        ASSERT_EQ(cars.step(ground.gravity, ground.table.view()), advanced);
    auto &n = cars.current(h);
    EXPECT_NEAR(n.velocity.x, 2., 2.e-6);
    EXPECT_NEAR(n.pose.center.x, 61. / 60., 2.e-6);
    EXPECT_NEAR(n.pose.center.z, 8., 2.e-6);
    EXPECT_NEAR(n.spin.z, 120 * world.inverseInertia(cars.chassis(h))[2][2], 2.e-6);
    for (unsigned i = 0; i < n.count; ++i)
        EXPECT_EQ(n.wheels[i].contact, v::WheelContactState::airborne);
}
TEST(VehicleKernel, MaterialGripAndSixWheelTruck) {
    Rig t(2, v::utilityTruck());
    const v::RoadWeather surface{.grip = [](omg::physics::BodyId object, r::FeatureId feature) {
        return object == 200 && (feature == 1 || feature == 2) ? .51f : .9f;
    }};
    t.drive(50, {.throttle = 1}, surface);
    EXPECT_EQ(t.state().count, 6u);
    EXPECT_GT(t.state().velocity.x, 3);
    for (unsigned i = 0; i < 6; ++i) {
        EXPECT_GT(t.state().wheels[i].load, 0);
        EXPECT_FLOAT_EQ(t.state().wheels[i].friction, .51f);
    }
    const v::RoadWeather invalid{.grip = [](omg::physics::BodyId, r::FeatureId) { return nanValue; }};
    EXPECT_THROW(auto result = t.cars.step(t.gravity, t.table.view(), invalid), std::invalid_argument);
}
TEST(VehicleKernel, ReplayBitwiseAcrossSteeringBrakingAndThrottle) {
    auto replay = []() {
        Rig t;
        std::uint64_t digest = 14695981039346656037ull;
        auto record = [&](auto x) {
            for (auto b : std::bit_cast<std::array<unsigned char, sizeof(x)>>(x))
                digest = (digest ^ b) * 1099511628211ull;
        };
        for (int i = 0; i < 490; ++i) {
            float steer = i < 120 ? 0 : i < 173 ? .04f : i < 242 ? -.04f : 0.f;
            t.drive(1, {.throttle = .85f, .brake = i > 365 ? 1.f : 0.f, .steer = steer}, {.wetness = .4f});
            auto &s = t.state();
            for (int j = 0; j < 3; ++j) {
                record(s.pose.center[j]);
                record(s.velocity[j]);
                record(s.spin[j]);
            }
            for (int j = 0; j < 4; ++j)
                record(s.pose.rotation[j]);
            record(s.gear);
            record(s.rpm);
            record(s.reverseLights);
            record(s.brakeLights);
            for (unsigned j = 0; j < s.count; ++j) {
                auto &w = s.wheels[j];
                record(w.omega);
                record(w.steer);
                record(w.roll);
                record(w.compression);
                record(w.slip);
                record(w.slipAngle);
                record(w.load);
                record(w.friction);
                record(w.contact);
                record(w.absActive);
                record(w.tcsActive);
            }
        }
        return digest;
    };
    auto first = replay();
    EXPECT_EQ(first, replay());
    std::cout << "replay=" << first << '\n';
}
TEST(VehicleKernel, SteeringLimitReturnAndSnapshotInterpolation) {
    Rig slow(2), fast(24);
    for (auto *t : {&slow, &fast}) {
        t->drive(10, {.throttle = .16f, .steer = 2});
        auto &a = t->cars.previous(t->car);
        auto &b = t->state();
        for (double u : {0., .25, .5, .75, 1.}) {
            auto c = v::interpolate(a, b, u);
            EXPECT_NEAR(c.pose.center.x, std::lerp(a.pose.center.x, b.pose.center.x, u), 1.e-10);
            EXPECT_NEAR(glm::length(c.pose.rotation), 1.f, 1.e-5f);
        }
    }
    EXPECT_LT(fast.state().wheels[0].steer, slow.state().wheels[0].steer * .6);
    fast.drive(8);
    EXPECT_EQ(fast.state().wheels[0].steer, 0);
}
TEST(VehicleKernel, ModulesTuningAndReplay) {
    auto simulate = []() {
        Rig t;
        t.cars.attach({nullptr, [](const void *, v::VehicleHandle, const v::VehicleSnapshot &, float) {
                           return v::Wrench{{0, 0, 1650 * 12.f}, {}};
                       }});
        v::VehicleCommandBuffer q(4);
        auto w = v::electricSedan().wheels[0];
        w.maxSteer = .1f;
        q.push(t.car, v::TuneWheel{0, w});
        q.push(t.car, v::trailSuv().drive);
        q.push(t.car, v::ApplyImpulse{{1650, 0, 0}, t.state().pose.center});
        t.cars.consume(q);
        for (auto &c : q.commands())
            EXPECT_EQ(c.status, v::CommandStatus::applied);
        t.drive(60, {.steer = 1});
        EXPECT_GT(t.state().pose.center.x, .5);
        EXPECT_GT(t.state().pose.center.z, 1.5);
        EXPECT_NEAR(t.state().wheels[0].steer, .1, .005);
        EXPECT_GE(t.state().rpm, 850);
        return t.state();
    };
    same(simulate(), simulate());
}
} // namespace
