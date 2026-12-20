#include "engine/physics/vehicle_controller.hpp"

#include <algorithm>
#include <gtest/gtest.h>
#include <iostream>

namespace {
namespace r = omg::physics::rigid;
namespace v = omg::physics::vehicle;
using D = glm::dvec3;
using V = glm::vec3;
enum class Space { open, lowCeiling, narrow, missingAbove };

struct Recovery {
    r::World world{4, {64, 128, 384, 16}};
    v::VehicleSystem fleet{world};
    r::StaticTable table;
    r::Gravity gravity{V(0, 0, -9.81f)};
    v::VehicleHandle h;
    int invertedEvents{}, uprightEvents{};

    explicit Recovery(v::VehicleSpec spec, Space space = Space::open, bool upsideDown = true,
                      float speed = 0)
        : table(r::Grid{{-32, -32, space == Space::missingAbove ? -60.5 : -32.}, 64., {1, 1, 2}}, 2) {
        std::vector<r::WorldTriangle> terrain;
        auto slab = [&](double z) {
            D a(-32, -32, z), b(32, -32, z), c(32, 32, z), d(-32, 32, z);
            terrain.push_back({a, b, c, terrain.size() + 1});
            terrain.push_back({a, c, d, terrain.size() + 1});
        };
        slab(0.);
        if (space == Space::lowCeiling)
            slab(2.12);
        publish({r::Mount{{0, 1}, r::cook({1, 802}, 1, {}, terrain)}}, 1);
        if (space == Space::narrow)
            for (float y : {-1.13f, 1.13f})
                world.create({y < 0 ? 12u : 13u,
                              {{r::Box{{4, .07f, 1.75f}}}},
                              {{0, y, 1.75}},
                              {},
                              {},
                              r::Motion::fixed});
        auto q = upsideDown ? glm::quat(0, 1, 0, 0) : glm::quat(1, 0, 0, 0);
        const double z = upsideDown ? spec.half.z - spec.com.z : .54;
        h = fleet.spawn({11, spec, {{0, 0, z}, q}, {speed, 0, 0}});
    }
    void publish(r::Command command, unsigned tick) {
        r::PagePair pages(1);
        ASSERT_EQ(r::seal(pages, {tick, tick, {&command, 1}}), r::Publish::accepted);
        ASSERT_EQ(r::commit(table, pages, tick), r::Commit::applied);
    }
    const auto &body() const { return fleet.current(h); }
    void request() {
        v::VehicleCommandBuffer commands(1);
        auto &cmd = commands.push(h, v::RequestRighting{});
        fleet.consume(commands);
        ASSERT_EQ(cmd.status, v::CommandStatus::applied);
    }
    void advance(unsigned n = 1) {
        auto view = table.view();
        for (unsigned tick = 0; tick < n; ++tick) {
            ASSERT_EQ(fleet.step(gravity, view), v::StepStatus::advanced) << tick;
            for (const auto &e : fleet.events())
                if (auto *roll = std::get_if<v::RolloverEvent>(&e)) {
                    ASSERT_EQ(roll->vehicle, h);
                    if (roll->overturned)
                        ++invertedEvents;
                    else
                        ++uprightEvents;
                }
        }
    }
};
TEST(VehicleCoupling, RolloverRequiresDwellAndPhysicallyRightsBothChassis) {
    for (auto spec : {v::electricSedan(), v::trailSuv()}) {
        SCOPED_TRACE(spec.mass);
        Recovery t(spec);
        t.advance(15);
        EXPECT_FALSE(t.body().overturned);
        t.advance(80);
        ASSERT_TRUE(t.body().overturned);
        EXPECT_EQ(t.invertedEvents, 1);
        t.request();
        double peak = 0;
        unsigned ticks = 0;
        do {
            const auto p = t.body().pose;
            t.advance();
            ++ticks;
            auto &s = t.body();
            ASSERT_LT(glm::distance(s.pose.center, p.center), .085);
            ASSERT_LT(glm::length(s.spin), 3.f);
            ASSERT_GT(std::abs(glm::dot(p.rotation, s.pose.rotation)), .999f);
            peak = std::max(peak, s.pose.center.z);
            ASSERT_LT(ticks, 480u);
        } while (t.body().rightingActive);
        EXPECT_EQ(t.fleet.rightingStatus(t.h), v::RightingStatus::completed);
        EXPECT_GT(ticks, 90u);
        EXPECT_GT(peak, 1.20);
        EXPECT_EQ(t.uprightEvents, 1);
        t.advance(120);
        EXPECT_FALSE(t.body().overturned);
        EXPECT_GT((t.body().pose.rotation * V(0, 0, 1)).z, .999f);
        for (unsigned i = 0; i < spec.count; ++i)
            EXPECT_GT(t.body().wheels[i].load, 0.f);
        auto start = t.body().pose.center;
        ASSERT_EQ(t.fleet.setInput(t.h, {.throttle = .8f}), v::CommandStatus::applied);
        t.advance(120);
        EXPECT_GT(t.body().pose.center.x - start.x, 2.);
        std::cout << "mass=" << spec.mass << " recovery_ticks=" << ticks << " peak_m=" << peak << '\n';
    }
}
TEST(VehicleCoupling, RejectsUnsafeRightingIncludingUnloadedLiftVolume) {
    Recovery upright(v::electricSedan(), Space::open, false);
    upright.request();
    upright.advance();
    EXPECT_EQ(upright.fleet.rightingStatus(upright.h), v::RightingStatus::notOverturned);
    Recovery fast(v::electricSedan(), Space::open, true, 4);
    fast.request();
    fast.advance();
    EXPECT_EQ(fast.fleet.rightingStatus(fast.h), v::RightingStatus::movingTooFast);
    for (auto space : {Space::lowCeiling, Space::narrow}) {
        Recovery blocked(v::electricSedan(), space);
        blocked.advance(90);
        ASSERT_TRUE(blocked.body().overturned);
        blocked.request();
        blocked.advance();
        EXPECT_EQ(blocked.fleet.rightingStatus(blocked.h), v::RightingStatus::obstructed);
        EXPECT_FALSE(blocked.body().rightingActive);
        EXPECT_TRUE(blocked.body().overturned);
    }
    Recovery pending(v::electricSedan(), Space::missingAbove);
    pending.advance(90);
    ASSERT_TRUE(pending.body().overturned);
    const auto pose = pending.body().pose;
    pending.request();
    ASSERT_EQ(pending.fleet.step(pending.gravity, pending.table.view()), v::StepStatus::waitingForCoverage);
    EXPECT_EQ(pending.fleet.rightingStatus(pending.h), v::RightingStatus::waitingForCoverage);
    EXPECT_EQ(pending.body().pose.center, pose.center);
    EXPECT_EQ(pending.body().pose.rotation, pose.rotation);
    EXPECT_FALSE(pending.body().rightingActive);
    std::array<r::WorldTriangle, 1> high{{{{-2, -2, 12}, {2, -2, 12}, {0, 2, 12}, 1}}};
    pending.publish(r::Mount{{1, 1}, r::cook({1, 803}, 1, {}, high)}, 2);
    pending.advance();
    EXPECT_TRUE(pending.body().rightingActive);
}
} // namespace
