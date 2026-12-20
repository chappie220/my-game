#include "engine/memory/counting_resource.hpp"
#include "engine/planet/coordinates.hpp"
#include "game/runtime/highway_stream.hpp"
#include "game/runtime/planet_physics.hpp"
#include "game/runtime/planet_water.hpp"
#include "tools/physics_allocations.hpp"

#include <chrono>
#include <gtest/gtest.h>
#include <iostream>
#include <thread>

namespace {
using namespace omg::planet;
namespace city = omg::city;
namespace p = omg::physics;
namespace r = p::rigid;
using D = glm::dvec3;
using V = glm::vec3;
using Clock = std::chrono::steady_clock;

struct Lane {
    D center, up, tangent, side;
    double width;
};

// Sample the interior of a real span rather than a joint or a portal apron.
Lane lane(const city::ContinentalNetwork &network, city::Crossing kind) {
    for (const auto &route : network.routes) {
        if (route.edge.road != city::Road::Highway)
            continue;
        for (std::size_t i = 2; i + 1 < route.nodes.size(); ++i) {
            const auto &a = route.nodes[i - 1], &b = route.nodes[i];
            if (a.incoming != kind || b.incoming != kind || route.nodes[i + 1].incoming != kind ||
                b.distance - a.distance < 40. || std::abs(b.grade) > .02)
                continue;
            const D center = .5 * (a.position + b.position);
            const D up = glm::normalize(center), tangent = glm::normalize(b.position - a.position);
            return {center, up, tangent, glm::normalize(glm::cross(tangent, up)), b.halfWidth};
        }
    }
    throw std::logic_error("missing continental span for the road coverage audit");
}

void audit(const Definition &world, const Lane &site, std::shared_ptr<const HighwayAtlas> atlas) {
    omg::TaskSystem tasks(2);
    omg::ResourceManager resources(tasks);
    TileStream tiles(resources, world, 16, 32, 128, [atlas](const Definition &w, Patch patch) {
        auto tile = playableTerrain(w, patch);
        atlas->grade(tile);
        return tile;
    }, "b2/");
    std::vector<Request> area;
    const auto t = locate(site.up, 19);
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            area.push_back({{{t.face, t.level, t.x + x, t.y + y}, 0}, 1, 0});
    HighwayStream road(tasks, world, atlas);
    auto settle = [&] {
        const auto end = Clock::now() + std::chrono::seconds(30);
        do {
            tiles.update(area);
            tiles.submitted();
            road.update(site.center, 350.);
            std::this_thread::yield();
        } while ((!tiles.settled() || !road.settled()) && Clock::now() < end);
        ASSERT_TRUE(road.settled() && tiles.settled());
        ASSERT_FALSE(road.cover().pending);
        ASSERT_FALSE(road.cover().chunks.empty());
    };
    ASSERT_NO_FATAL_FAILURE(settle());
    const D lanePoint = site.center + 4. * site.side;
    const auto deck = road.deck(lanePoint, 1.);
    ASSERT_TRUE(deck);
    PlanetPhysics player(world, tiles, *deck, site.tangent, road.cover());
    const r::WorldRay ray{deck->position + site.up, -site.up, 2.};
    const auto contact = r::cast(player.view(), ray);
    ASSERT_TRUE(std::holds_alternative<r::Hit>(contact));
    const auto id = std::get<r::Hit>(contact).object;
    ASSERT_NE(id >> 63, 0u);
    EXPECT_NEAR(std::get<r::Hit>(contact).distance, 1., 1.e-5);

    // A rolling load and the player's own cargo see exactly the same StaticView.
    omg::CountingResource memory;
    r::World loads(1, {64, 128, 384, 16}, {site.center}, memory);
    const r::Gravity gravity(D(0), 9.81f);
    const auto handle = loads.create({100, {{r::Ball{.34f}}}, {deck->position + site.up}});
    const auto initial = memory.allocations();
    std::size_t allocations = 0, contacts = 0;
    double mountUs = 0.;
    bool stopped = false;
    unsigned reloads = 0;
    for (unsigned tick = 0; tick < 300; ++tick) {
        if (tick == 50)
            loads.setVelocity(handle, V(site.side * 4.), {});
        if (tick % 60 == 15) {
            const auto before = *loads.state(handle);
            const auto actor = player.committed();
            const auto epoch = player.view().epoch();
            road.update(site.center, 0.);
            ASSERT_TRUE(road.cover().chunks.empty());
            road.update(site.center, 350.);
            ASSERT_TRUE(road.cover().pending);
            player.sync(tiles, road.cover());
            ASSERT_TRUE(std::holds_alternative<r::Pending>(r::cast(player.view(), ray)));
            for (unsigned i = 0; i < 20; ++i) {
                ASSERT_EQ(player.step({1}), p::CharacterStepStatus::waitingForCoverage);
                ASSERT_EQ(loads.step(gravity, player.view()).status, r::Status::waitingForCoverage);
                ASSERT_EQ(player.committed().sample(.5).foot, actor.current.foot);
                ASSERT_EQ(loads.state(handle)->current.center, before.current.center);
                ASSERT_EQ(loads.state(handle)->velocity, before.velocity);
            }
            ASSERT_NO_FATAL_FAILURE(settle());
            const auto start = Clock::now();
            player.sync(tiles, road.cover());
            mountUs += std::chrono::duration<double, std::micro>(Clock::now() - start).count();
            ++reloads;
            ASSERT_GT(player.view().epoch(), epoch);
            ASSERT_EQ(std::get<r::Hit>(r::cast(player.view(), ray)).object, id);
        }
        const auto prior = newCalls.load();
        const auto status = player.step({.forward = .2f});
        const auto result = loads.step(gravity, player.view());
        allocations += newCalls.load() - prior;
        ASSERT_EQ(status, p::CharacterStepStatus::advanced);
        ASSERT_EQ(player.committed().support, p::Support::grounded);
        ASSERT_EQ(result.status, r::Status::advanced);
        contacts += result.contacts;
        const D offset = loads.state(handle)->current.center - deck->position;
        const double x = glm::dot(offset, site.side) + 4.;
        ASSERT_LT(x, site.width);
        ASSERT_GT(glm::dot(offset, site.up), .1);
        for (auto &c : loads.contacts())
            if (c.streamed && (c.b >> 63) && x > site.width - 2. &&
                std::abs(glm::dot(D(c.normal), site.side)) > .45)
                stopped = true;
    }
    EXPECT_TRUE(stopped);
    EXPECT_GT(contacts, 0u);
    EXPECT_GT(player.walked(), 1.);
    EXPECT_EQ(memory.allocations(), initial);
    EXPECT_EQ(allocations, 0u);
    EXPECT_GE(road.work().retired, reloads);
    std::cout << "road=" << id << " contacts=" << contacts << " reloads=" << reloads
              << " mount_us=" << mountUs / reloads << " step_new=" << allocations << std::endl;
}

TEST(PlanetHighwayRuntime, PendingRoadCover) {
    auto plan = city::planSettlements();
    city::planHighways(plan);
    auto atlas = std::make_shared<const HighwayAtlas>(plan.transport.highways);
    for (auto kind : {city::Crossing::Surface, city::Crossing::RiverBridge, city::Crossing::Tunnel}) {
        SCOPED_TRACE(unsigned(kind));
        audit(plan.config.world, lane(*plan.transport.highways, kind), atlas);
    }
}
} // namespace
