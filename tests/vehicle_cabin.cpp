#include "engine/physics/vehicle_controller.hpp"

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>

namespace {
namespace p = omg::physics;
namespace v = p::vehicle;
namespace r = p::rigid;
using D = glm::dvec3;
using V = glm::vec3;
constexpr D base{0., 0., 1.e7};

struct Voyage {
    v::VehicleSpec spec;
    r::StaticTable cover{r::Grid{base - D(512), 1024, {1, 1, 1}}, 2};
    r::World world{2, {64, 128, 384, 16}, {base}};
    v::VehicleSystem fleet{world};
    r::Gravity gravity{D(0), 9.81f};
    v::VehicleHandle handle;
    bool missing{};
    p::WaterQuery water = [this](D point, V up, std::uint64_t) -> p::WaterResult {
        if (missing)
            return p::Pending{};
        const double depth = base.z - glm::length(point);
        if (!spec.marine || depth <= 0)
            return p::Dry{};
        return p::Submerged{7,   point + depth * D(up), up, float(depth), float(std::min(depth, 1.)), {},
                            1000};
    };

    void pavement(bool mount, unsigned epoch) {
        const double z = spec.marine ? -8. : 0.;
        const D a = base + D(-460, -460, z), b = base + D(460, -460, z);
        const D c = base + D(460, 460, z), d = base + D(-460, 460, z);
        const std::array<r::WorldTriangle, 2> faces{{{a, b, c, 1}, {a, c, d, 2}}};
        r::PagePair pages(1);
        const r::ChunkKey key{2, 17};
        r::Command cmd = r::Unmount{{0, 1}, key};
        if (mount)
            cmd = r::Mount{{0, (epoch + 1) / 2}, r::cook(key, epoch, {base}, faces)};
        ASSERT_EQ(r::seal(pages, {epoch, epoch, {&cmd, 1}}), r::Publish::accepted);
        ASSERT_EQ(r::commit(cover, pages, epoch), r::Commit::applied);
        cover.reclaim();
    }
    explicit Voyage(v::VehicleSpec s) : spec(s) {
        pavement(true, 1);
        const auto &w = spec.wheels[0];
        const double ride = spec.count ? w.radius + w.staticLength - w.mount.z + spec.com.z : 0.;
        handle = fleet.spawn({10, spec, {base + D(0, 0, ride)}});
    }
    const auto &state() const { return fleet.current(handle); }
    const auto &grid() const { return state().grid.value(); }
    p::CharacterPose threshold() const {
        auto &f = grid().frame();
        return {f.origin + f.axes * D(spec.cabin->entrance.center), V(f.axes[2]), V(f.axes[0])};
    }
    r::Status tick(v::VehicleInput drive = {}) {
        EXPECT_EQ(fleet.setInput(handle, drive), v::CommandStatus::applied);
        return fleet.step(gravity, cover.view(), {}, water);
    }
};

TEST(VehicleCoupling, CabinSpecsRequireRealFloorGeometry) {
    for (auto s : {v::cityBus(), v::utilityTruck(), v::utilityBoat()}) {
        ASSERT_TRUE(s.cabin);
        EXPECT_NO_THROW(v::validate(s));
        auto bad = s;
        bad.cabin->solids[0].half.z = 0;
        EXPECT_THROW(v::validate(bad), std::invalid_argument);
        bad = s;
        bad.cabin->count = unsigned(bad.cabin->solids.size() + 1);
        EXPECT_THROW(v::validate(bad), std::invalid_argument);
        bad = s;
        bad.cabin->entrance.center.z += .6f;
        EXPECT_THROW(v::validate(bad), std::invalid_argument);
    }
}

TEST(VehicleCoupling, ThousandDoorwayRoundTripsOnMovingBusAndBoat) {
    for (auto s : {v::cityBus(), v::utilityBoat()}) {
        Voyage t(s);
        double position = 0, speed = 0, peakSpin = 0, peakSpeed = 0, peakAcceleration = 0;
        for (unsigned i = 0; i < 1000; ++i) {
            const float steer = i < 160 ? 0 : (i < 650 ? .18f : -.16f);
            const auto brake = i >= 500 && i < 560;
            ASSERT_EQ(t.tick({.throttle = brake ? 0.f : .52f, .brake = brake ? .35f : 0.f, .steer = steer}),
                      r::Status::advanced)
                << i;
            const auto &state = t.state();
            const auto &frame = t.grid().frame();
            peakSpin = std::max(peakSpin, double(std::abs(state.spin.z)));
            peakSpeed = std::max(peakSpeed, double(glm::length(state.velocity)));
            peakAcceleration = std::max(peakAcceleration, glm::length(state.acceleration));
            EXPECT_EQ(frame.origin, state.pose.center);
            const auto prior = t.threshold();
            p::CharacterCoupling person(20, prior);
            const auto &c = person.controller();
            ASSERT_EQ(t.fleet.enterCabin(t.handle, person), v::CabinStatus::entered) << i;
            ASSERT_TRUE(person.inGrid());
            const D arm = frame.axes * c.current().foot;
            const D worldSpeed =
                frame.axes * D(c.velocity()) + D(state.velocity) + glm::cross(D(state.spin), arm);
            speed = std::max(speed, glm::length(worldSpeed));
            for (double alpha : {0., .25, .5, 1.}) {
                position = std::max(
                    position, glm::length(frame.origin + frame.axes * c.sample(alpha).foot - prior.foot));
                EXPECT_LT(glm::length(frame.axes * D(c.sample(alpha).forward) - D(prior.forward)), 1.e-5);
            }
            ASSERT_EQ(t.fleet.transferFromCabin(t.handle, person), v::CabinStatus::left);
            EXPECT_FALSE(person.inGrid());
            speed = std::max(speed, double(glm::length(c.velocity())));
            position = std::max(position, glm::distance(c.current().foot, prior.foot));
            EXPECT_EQ(person.locomotion().tick(), 0u);
        }
        std::cout << "grid_wheels=" << s.count << " crossings=1000 max_position_m=" << position
                  << " max_speed_mps=" << speed << " peak_spin=" << peakSpin << " peak_speed=" << peakSpeed
                  << " peak_accel=" << peakAcceleration << '\n';
        EXPECT_LT(position, .001);
        EXPECT_LT(speed, .001);
        EXPECT_GT(peakSpin, .01);
        EXPECT_GT(peakSpeed, 2.);
        EXPECT_GT(peakAcceleration, .5);
    }
}

TEST(VehicleCoupling, WalkingThroughAftLandingPreservesBothFrames) {
    Voyage t(v::utilityTruck());
    p::CharacterCoupling occupant(12, t.threshold());
    ASSERT_EQ(t.fleet.enterCabin(t.handle, occupant), v::CabinStatus::entered);
    const auto &c = occupant.controller();
    const D origin = c.current().foot;
    auto walk = [&](float sign) {
        ASSERT_EQ(t.fleet.walkCabin(t.handle, occupant, {.move = {sign, 0, 0}, .gait = p::Gait::Walk}),
                  v::CabinStatus::accepted);
        ASSERT_EQ(t.tick({.handbrake = true}), r::Status::advanced);
    };
    for (int i = 0; i < 90; ++i)
        ASSERT_NO_FATAL_FAILURE(walk(1));
    ASSERT_GT(c.current().foot.x - origin.x, 1.8);
    for (int i = 0; i < 150 && c.current().foot.x > origin.x; ++i)
        ASSERT_NO_FATAL_FAILURE(walk(-1));
    ASSERT_NEAR(c.current().foot.x, origin.x, .04);
    ASSERT_NEAR(c.current().foot.z, origin.z, .002);
    const auto local = c;
    const auto &frame = t.grid().frame();
    ASSERT_EQ(t.fleet.transferFromCabin(t.handle, occupant), v::CabinStatus::left);
    for (double alpha : {0., .25, .5, 1.})
        EXPECT_LT(glm::distance(frame.origin + frame.axes * local.sample(alpha).foot, c.sample(alpha).foot),
                  .001);
}

TEST(VehicleCoupling, CabinAisleLandingWallsStandingAndCoverageRollback) {
    for (auto s : {v::cityBus(), v::utilityBoat()}) {
        Voyage t(s);
        auto start = t.threshold();
        auto far = start;
        far.foot.x += 2;
        p::CharacterCoupling invalid(14, far);
        EXPECT_EQ(t.fleet.enterCabin(t.handle, invalid), v::CabinStatus::outsideEntrance);
        EXPECT_FALSE(invalid.inGrid());
        p::CharacterCoupling walker(19, start);
        ASSERT_EQ(t.fleet.enterCabin(t.handle, walker), v::CabinStatus::entered);
        const auto &c = walker.controller();
        auto walk = [&](V move, v::VehicleInput drive = {}) {
            EXPECT_EQ(t.fleet.walkCabin(t.handle, walker, {.move = move, .gait = p::Gait::Walk}),
                      v::CabinStatus::accepted);
            ASSERT_EQ(t.tick(drive), r::Status::advanced);
        };
        for (int tick = 0; tick < 95; ++tick)
            ASSERT_NO_FATAL_FAILURE(walk({1, 0, 0}));
        for (int i = 0; i < 12; ++i)
            ASSERT_NO_FATAL_FAILURE(walk({}));
        const auto anchor = c.current().foot;
        EXPECT_GT(anchor.x, s.cabin->entrance.center.x + 1.8);
        EXPECT_NEAR(anchor.z, s.cabin->entrance.center.z + .16, .002);
        EXPECT_EQ(t.fleet.transferFromCabin(t.handle, walker), v::CabinStatus::outsideEntrance);
        double drift = 0;
        for (unsigned i = 0; i < 600; ++i) {
            auto drive = v::VehicleInput{.throttle = .26f, .steer = i < 90 ? 0.f : .12f};
            if (i >= 300 && i < 335)
                drive = {.brake = .24f};
            ASSERT_EQ(t.tick(drive), r::Status::advanced);
            ASSERT_EQ(c.support(), p::Support::grounded) << i;
            drift = std::max(drift, glm::distance(anchor, c.current().foot));
        }
        std::cout << "grid_wheels=" << s.count << " cabin_drift_m=" << drift << '\n';
        EXPECT_LT(drift, .001);
        const auto tick = walker.locomotion().tick();
        const auto before = c.current();
        const auto grid = t.grid();
        const auto velocity = c.velocity();
        ASSERT_EQ(t.fleet.walkCabin(t.handle, walker, {.move = {0, 1, 0}}), v::CabinStatus::accepted);
        t.missing = bool(s.marine);
        if (!s.marine)
            t.pavement(false, 2);
        for (int i = 0; i < 600; ++i) {
            ASSERT_EQ(t.tick(), r::Status::waitingForCoverage);
            ASSERT_EQ(walker.locomotion().tick(), tick);
            ASSERT_EQ(c.current().foot, before.foot);
            ASSERT_EQ(c.velocity(), velocity);
            ASSERT_EQ(t.grid().frame().origin, grid.frame().origin);
            ASSERT_EQ(t.grid().frame().axes, grid.frame().axes);
            ASSERT_EQ(c.sample(.25).foot, before.foot);
        }
        if (!s.marine)
            t.pavement(true, 3);
        t.missing = false;
        ASSERT_EQ(t.tick(), r::Status::advanced);
        EXPECT_EQ(walker.locomotion().tick(), tick + 1);
        EXPECT_GT(c.current().foot.y, before.foot.y);
        for (unsigned i = 0; i < 120; ++i) {
            ASSERT_NO_FATAL_FAILURE(walk({0, 1, 0}));
            ASSERT_LT(c.current().foot.y, s.half.y - .29);
        }
        EXPECT_GT(c.current().foot.y, .52);
    }
}
TEST(VehicleCoupling, ExteriorTransferChecksSupportBlockersAndCoverage) {
    Voyage t(v::cityBus());
    p::CharacterCoupling visitor(21, t.threshold());
    ASSERT_EQ(t.fleet.enterCabin(t.handle, visitor), v::CabinStatus::entered);
    auto leave = [&] { return t.fleet.leaveCabin(t.handle, visitor, t.cover.view()); };
    EXPECT_EQ(leave(), v::CabinStatus::blocked);
    t.pavement(false, 2);
    EXPECT_EQ(leave(), v::CabinStatus::waitingForCoverage);
    t.pavement(true, 3);
    const auto foot = t.threshold().foot;
    auto wall = t.world.create(
        {100, {{r::Box{{.12f, .12f, .8f}}}}, {foot + D(0, 0, .81)}, {}, {}, r::Motion::fixed});
    EXPECT_EQ(leave(), v::CabinStatus::blocked);
    ASSERT_TRUE(visitor.inGrid());
    t.world.destroy(wall);
    t.world.create({101, {{r::Box{{.55f, .55f, .08f}}}}, {foot - D(0, 0, .081)}, {}, {}, r::Motion::fixed});
    ASSERT_EQ(leave(), v::CabinStatus::left);
    EXPECT_LT(glm::distance(visitor.controller().current().foot, foot), .001);
}
} // namespace
