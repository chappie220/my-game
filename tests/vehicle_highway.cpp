#include "engine/physics/vehicle_controller.hpp"
#include "engine/planet/coordinates.hpp"
#include "game/runtime/highway_stream.hpp"
#include "game/runtime/planet_water.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <limits>
#include <thread>

namespace {
using namespace omg::planet;
namespace city = omg::city;
namespace r = omg::physics::rigid;
namespace v = omg::physics::vehicle;
using D = glm::dvec3;
using Clock = std::chrono::steady_clock;

// Pick a straight river crossing with a production page boundary on the
// bridge and asphalt approaches on both sides. No synthetic support planes.
std::span<const city::HighwayStation> crossing(const city::ContinentalNetwork &network) {
    std::span<const city::HighwayStation> best;
    double leastBend = std::numeric_limits<double>::infinity();
    for (const auto &p : network.pages) {
        if (!p.first)
            continue;
        const auto &rte = network.routes[p.route];
        if (rte.edge.road != city::Road::Highway)
            continue;
        const auto &nodes = rte.nodes;
        for (const auto &s : rte.structures) {
            if (s.kind != city::Crossing::RiverBridge || s.first > p.first || p.first > s.last ||
                s.meters < 160. || s.meters > 700. || !s.first || s.last + 1 >= nodes.size() ||
                nodes[s.first].incoming != city::Crossing::Surface ||
                nodes[s.last + 1].incoming != city::Crossing::Surface)
                continue;
            auto path = std::span(nodes).subspan(s.first - 1, s.last - s.first + 3);
            if (path[1].distance - path.front().distance < 30. ||
                path.back().distance - nodes[s.last].distance < 30.)
                continue;
            const D left = glm::normalize(glm::cross(path.front().up, path[1].up));
            double bend = 0., deviation = 0.;
            for (auto &n : path) {
                bend = std::max(bend, std::abs(n.grade));
                deviation = std::max(deviation, std::abs(glm::dot(left, n.position)));
            }
            if (deviation < .01 && bend < leastBend) {
                leastBend = bend;
                best = path;
            }
        }
    }
    return best;
}

void driveAcross(const city::GlobalPlan &plan, const v::VehicleSpec &spec, unsigned count, double height) {
    const auto &def = plan.config.world;
    auto atlas = std::make_shared<HighwayAtlas>(plan.transport.highways);
    auto path = crossing(*plan.transport.highways);
    ASSERT_FALSE(path.empty());
    const auto &entry = path[1], &exit = path[path.size() - 2];
    const D left = glm::normalize(glm::cross(path.front().up, entry.up));
    const D forward = glm::normalize(entry.position - path.front().position);
    const D normal = glm::cross(forward, left);
    const D start = entry.position - 24. * forward - 4. * left;
    const double distance = glm::dot(exit.position - entry.position, forward) + 48.;

    // Use planetary grading, asynchronous deck cook and the production
    // supplemental StaticTable slots. Recenter the streamed cover as we drive.
    omg::TaskSystem workers(2);
    omg::ResourceManager resources(workers);
    TileStream tiles(
        resources, def, 16, 32, 128,
        [atlas](const Definition &d, Patch patch) {
            auto tile = playableTerrain(d, patch);
            atlas->grade(tile);
            return tile;
        },
        "vehicle/");
    PlanetCollision collision(def);
    HighwayStream roads(workers, def, atlas);
    std::optional<Tile> current;
    auto stream = [&](D where) {
        auto tile = locate(glm::normalize(where), 17);
        if (current == tile)
            return;
        current = tile;
        std::vector<Request> area;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                area.push_back({{{tile.face, tile.level, tile.x + x, tile.y + y}, 0}, 1., 0});
        auto until = Clock::now() + std::chrono::seconds(60);
        do {
            tiles.update(area);
            tiles.submitted();
            roads.update(where, 500.);
            std::this_thread::yield();
        } while ((!tiles.settled() || !roads.settled()) && Clock::now() < until);
        ASSERT_TRUE(tiles.settled() && roads.settled());
        ASSERT_FALSE(roads.cover().pending);
        collision.sync(tiles, roads.cover());
    };

    ASSERT_NO_FATAL_FAILURE(stream(start));
    auto deck = roads.deck(start, 1.);
    ASSERT_TRUE(deck);
    const glm::dmat3 axes(forward, left, normal);
    r::World world(1, {64, 128, 384, 16}, {start, axes});
    r::Gravity gravity(D(0), 9.81f);
    v::VehicleSystem cars(world);
    constexpr float target = 12.f;
    auto car = cars.spawn({1,
                           spec,
                           {deck->position + height * normal, glm::quat_cast(glm::mat3(axes))},
                           glm::vec3(forward) * target});
    unsigned tick = 0, seams = 0;
    std::optional<omg::physics::BodyId> previousPage;
    double progress = 0., maxHeave = 0.;
    while (progress < distance) {
        ASSERT_LT(++tick, unsigned(distance * 12.)) << "stalled at " << progress;
        const auto &state = cars.current(car);
        ASSERT_NO_FATAL_FAILURE(stream(state.pose.center));
        const auto view = collision.view();
        const float speed = glm::dot(state.velocity, glm::vec3(forward));
        const float throttle = std::clamp(.1f + .35f * (target - speed), 0.f, 1.f);
        ASSERT_EQ(cars.setInput(car, {.throttle = throttle}), v::CommandStatus::applied);
        ASSERT_EQ(cars.step(gravity, view), v::StepStatus::advanced) << "tick=" << tick;
        const auto &next = cars.current(car);
        const D pos = next.pose.center;
        const double along = glm::dot(pos - start, forward);
        ASSERT_GT(along, progress) << "tick=" << tick;
        progress = along;
        ASSERT_LT(std::abs(glm::dot(pos - start, left)), 1.) << "s=" << progress;
        ASSERT_EQ(next.count, count);
        for (unsigned i = 0; i < next.count; ++i) {
            ASSERT_NE(next.wheels[i].contact, v::WheelContactState::airborne)
                << "s=" << progress << " wheel=" << i;
            ASSERT_GT(next.wheels[i].load, 0.f) << "s=" << progress << " wheel=" << i;
        }
        const auto support = r::cast(view, r::WorldRay{pos, -glm::normalize(pos), height + .46});
        ASSERT_TRUE(std::holds_alternative<r::Hit>(support));
        const auto &hit = std::get<r::Hit>(support);
        ASSERT_TRUE(std::ranges::any_of(roads.cover().chunks,
                                        [&](const auto &chunk) { return chunk->key.object == hit.object; }))
            << "lost deck at " << progress;
        if (previousPage && *previousPage != hit.object)
            ++seams;
        previousPage = hit.object;
        maxHeave = std::max(maxHeave, std::abs(hit.distance - height));
        ASSERT_LT(maxHeave, .10) << "s=" << progress;
    }
    EXPECT_GT(seams, 0u);
    std::cout << "wheels=" << count << " driven_m=" << progress
              << " river_m=" << exit.distance - entry.distance << " deck_page_seams=" << seams
              << " grounded_ticks=" << tick << " max_heave_m=" << maxHeave << '\n';
}
TEST(VehicleKernel, ContinentalAsphaltAndRiverBridgePageSeam) {
    auto plan = city::planSettlements();
    city::planHighways(plan);
    driveAcross(plan, v::electricSedan(), 4, .54);
}

TEST(VehicleMedium, BusAndTruckCrossContinentalRiverBridgePageSeam) {
    auto plan = city::planSettlements();
    city::planHighways(plan);
    auto drive = [&](const v::VehicleSpec &spec, unsigned count) {
        SCOPED_TRACE(count);
        const auto &wheel = spec.wheels.front();
        const double ride = wheel.staticLength + wheel.radius - wheel.mount.z + spec.com.z;
        driveAcross(plan, spec, count, ride);
    };
    ASSERT_NO_FATAL_FAILURE(drive(v::cityBus(), 6));
    ASSERT_NO_FATAL_FAILURE(drive(v::heavyTruck8x4(), 8));
}
} // namespace
