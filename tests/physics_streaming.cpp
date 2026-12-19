#include "engine/physics/static_stream.hpp"
#include "engine/memory/counting_resource.hpp"
#include <gtest/gtest.h>
#include <array>
#include <random>

namespace {
using namespace omg::physics::rigid;
using D = glm::dvec3;
using V = glm::vec3;
constexpr D anchor{1.e7, -1.e7, 1.e7};
constexpr Budget budget{128, 256, 768, 64};
const Gravity vacuum(V(0)), gravity(V(0, 0, -9.81f));
using Lease = std::shared_ptr<const CookedChunk>;

void quad(std::vector<WorldTriangle> &mesh, D p, D u, D v) {
    mesh.push_back({p, p + u, p + u + v, mesh.size()});
    mesh.push_back({p, p + u + v, p + v, mesh.size()});
}

Lease floorChunk(ChunkKey key, double start, double width, std::initializer_list<double> levels,
                 std::uint64_t revision = 1) {
    std::vector<WorldTriangle> triangles;
    for (const auto z : levels)
        quad(triangles, anchor + D(start, -16, z), {width, 0, 0}, {0, 32, 0});
    return cook(key, revision, {anchor, glm::dmat3(1)}, triangles);
}
Lease walls(std::initializer_list<double> planes) {
    std::vector<WorldTriangle> triangles;
    for (double x : planes)
        quad(triangles, anchor + D(x, -3, -3), {0, 6, 0}, {0, 0, 6});
    return cook({1, 99}, 1, {anchor, glm::dmat3(1)}, triangles);
}
void applyBatch(StaticTable &table, PagePair &pages, std::uint64_t tick,
                std::initializer_list<Command> commands) {
    ASSERT_EQ(seal(pages, {tick, tick, {commands.begin(), commands.size()}}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, tick), Commit::applied);
}
Body ball(omg::physics::BodyId id, D position, float vx) {
    return {id, {{Ball{.01f}}}, {anchor + position}, {vx, 0, 0}};
}

TEST(PhysicsStreaming, TenThousandThinWallImpacts) {
    StaticTable table(Grid{anchor - D(4), 8, {1, 1, 1}}, 2);
    PagePair pages(2);
    applyBatch(table, pages, 1, {Mount{{0, 1}, walls({-.01, .01})}});
    auto scene = table.view();
    World w(1, budget);
    std::mt19937 rng(1701);
    auto fraction = [&] { return double(rng() & 65535) / 65536; };
    unsigned misses = 0;
    double error = 0;
    for (int i = 0; i < 10000; ++i) {
        const double sign = i % 2 ? 1. : -1.;
        auto bullet = ball(1, {sign * (.15 + 1.3 * fraction()), 4 * fraction() - 2, 4 * fraction() - 2},
                           float(-100 * sign));
        const auto h = w.create(std::move(bullet));
        const auto r = w.step(vacuum, scene);
        ASSERT_EQ(r.status, Status::advanced) << i;
        const auto &s = w.snapshot().bodies.front();
        const auto x = (s.current.center.x - anchor.x) * sign;
        misses += r.toiEvents != 1 || r.ccdBodies != 1 || x < .01999;
        error = std::max(error, std::abs(x - .02));
        w.destroy(h);
    }
    RecordProperty("misses", int(misses));
    RecordProperty("max_error_mm", std::to_string(error * 1000));
    EXPECT_EQ(misses, 0u);
    EXPECT_LT(error, .00001);
}

TEST(PhysicsStreaming, BudgetExhaustionRollsBackThenSubdivides) {
    StaticTable table(Grid{anchor - D(4), 8, {1, 1, 1}}, 2);
    PagePair pages(2);
    applyBatch(table, pages, 1, {Mount{{0, 1}, walls({-.16, .16})}});
    World w(2, budget);
    auto bullet = ball(1, {0, .4, 0}, 100);
    bullet.material = {0, 0, 1};
    w.create(bullet);
    w.create(ball(2, {1, 0, 0}, 1));
    const auto scene = table.view();
    const auto failed = w.step(vacuum, scene);
    ASSERT_EQ(failed.status, Status::ccdBudgetExhausted);
    EXPECT_EQ(failed.toiEvents, 4u);
    EXPECT_EQ(w.snapshot().bodies[0].current.center, bullet.pose.center);
    EXPECT_EQ(w.snapshot().bodies[0].velocity, bullet.velocity);
    EXPECT_EQ(w.snapshot().bodies[1].current.center, anchor + D(1, 0, 0));
    EXPECT_TRUE(w.contacts().empty());
    w.configure({1. / 120, 1, 8});
    unsigned impacts = 0;
    for (int i = 0; i < 2; ++i) {
        const auto r = w.step(vacuum, scene);
        ASSERT_EQ(r.status, Status::advanced);
        impacts += unsigned(r.toiEvents);
    }
    EXPECT_EQ(impacts, 6u);
    EXPECT_NEAR(w.snapshot().bodies[0].current.center.x - anchor.x, 100. / 60 - 1.8, 1.e-5);
}

TEST(PhysicsStreaming, DiscreteBounceRequeriesTheOutgoingSweep) {
    World w(3, budget);
    auto bullet = ball(1, {.15, 0, 0}, -120);
    bullet.parts[0].shape = Ball{.1f};
    bullet.material = {0, 0, 1};
    w.create(bullet);
    w.create({2, {{Box{{.05f, 1, 1}}}}, {anchor}, {}, {}, Motion::fixed});
    w.create({3, {{Box{{.05f, 1, 1}}}}, {anchor + D(1.4, 0, 0)}, {}, {}, Motion::fixed});
    const auto r = w.step(vacuum, [](const auto &) { return omg::physics::Coverage::ready; });
    ASSERT_EQ(r.status, Status::advanced);
    EXPECT_EQ(r.toiEvents, 1u);
    EXPECT_NEAR(w.snapshot().bodies[0].current.center.x - anchor.x, .35, .0001);
    EXPECT_NEAR(w.snapshot().bodies[0].velocity.x, -120, .001);
}

TEST(PhysicsStreaming, FixedDebrisCannotStopFastCore) {
    World w(2, budget);
    w.create(ball(1, {-.5, 0, 0}, 100));
    Body obstacle{2, {{Box{{.01f, 1, 1}}}}, {anchor}, {}, {}, Motion::fixed};
    obstacle.filter.layer = Layer::debris;
    w.create(obstacle);
    const auto r = w.step(vacuum, [](const auto &) { return omg::physics::Coverage::ready; });
    ASSERT_EQ(r.status, Status::advanced);
    EXPECT_EQ(r.toiEvents, 0u);
    EXPECT_NEAR(w.snapshot().bodies[0].current.center.x - anchor.x, 100. / 60 - .5, .0001);
}

TEST(PhysicsStreaming, ImpulseExpandingIntoMissingCellFreezesBeforeQuery) {
    StaticTable table(Grid{{}, 1, {2, 1, 1}}, 2);
    PagePair pages(2);
    std::array tris{WorldTriangle{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, 1}};
    auto base = cook({1, 100}, 1, {}, tris);
    applyBatch(table, pages, 1, {Mount{{0, 1}, base}});
    World w(2, budget);
    w.configure({1. / 60, 4, 2});
    w.create({1, {{Ball{.1f}}}, {{.8262, .5, .5}}});
    w.create({2, {{Box{{.05f, .1f, .1f}}}}, {{.6962, .5, .5}}, {}, {}, Motion::fixed});
    const auto r = w.step(vacuum, table.view());
    EXPECT_EQ(r.status, Status::waitingForCoverage);
    EXPECT_DOUBLE_EQ(w.snapshot().bodies.front().current.center.x, .8262);
    EXPECT_TRUE(w.contacts().empty());
    const std::array<Command, 1> wrong{Mount{{1, 1}, base}};
    ASSERT_EQ(seal(pages, {2, 2, wrong}), Publish::accepted);
    EXPECT_THROW({ [[maybe_unused]] const auto status = commit(table, pages, 2); }, std::invalid_argument);
    EXPECT_EQ(table.view().epoch(), 1u);
}

TEST(PhysicsStreaming, DynamicRelativeSweepConservesMomentum) {
    World w(2, budget);
    auto a = ball(1, {-.5, 0, 0}, 70), b = ball(2, {.5, 0, 0}, -30);
    a.material.restitution = b.material.restitution = 1;
    w.create(b);
    w.create(a);
    const auto r = w.step(vacuum, [](const auto &) { return omg::physics::Coverage::ready; });
    ASSERT_EQ(r.status, Status::advanced);
    EXPECT_EQ(r.toiEvents, 1u);
    EXPECT_NEAR(w.snapshot().bodies[0].velocity.x, -30, 1.e-4);
    EXPECT_NEAR(w.snapshot().bodies[1].velocity.x, 70, 1.e-4);
}

void checkStack(StaticTable &table, const char *property) {
    auto view = table.view();
    World w(8, budget);
    for (unsigned i = 0; i < 8; ++i)
        w.create({i + 1, {{Box{{.5f, .5f, .5f}}}}, {anchor + D{0, 0, i + .5}}});
    float peak = 0;
    for (int i = 0; i < 3600; ++i) {
        const auto r = w.step(gravity, view);
        ASSERT_EQ(r.status, Status::advanced) << i;
        if (i >= 3000) {
            ASSERT_EQ(r.staticPoints, 4u) << i;
            peak = std::max(peak, r.maxDepth);
        }
    }
    testing::Test::RecordProperty(property, std::to_string(peak * 1000));
    EXPECT_LT(peak, .001);
    EXPECT_NEAR(w.snapshot().bodies.back().current.center.z - anchor.z, 7.5, .002);
}

TEST(PhysicsStreaming, EightBoxStackAcrossGridAndPlanetSeams) {
    const ChunkKey a{1, 91, 4, 0, 0, 0, 0}, b{1, 92, 0, 0, 0, 0, 0};
    const auto left = floorChunk(a, -32, 32, {0}), right = floorChunk(b, 0, 32, {0});
    PagePair gridPages(2), planetPages(2);
    StaticTable grid(Grid{anchor - D(32, 16, 16), 32, {2, 1, 1}}, 2);
    applyBatch(grid, gridPages, 1, {Mount{{0, 1}, left}, Mount{{1, 1}, right}});
    checkStack(grid, "grid_depth_mm");
    // Intersect +Z and +X face cones through the centre of the stack.
    const std::array catalog{a, b};
    StaticTable planet(PlanetCover{anchor - D(5.e6, 0, 5.e6), catalog}, 2);
    applyBatch(planet, planetPages, 1, {Mount{{1, 1}, right}, Mount{{0, 1}, left}});
    checkStack(planet, "face_depth_mm");
}

TEST(PhysicsStreaming, DistinctDecksAndFloorsSupportBodies) {
    StaticTable table(Grid{anchor - D(16), 32, {1, 1, 1}}, 1);
    PagePair pages(1);
    applyBatch(table, pages, 1, {Mount{{0, 1}, floorChunk({1, 90}, -16, 32, {0, 3, 6, 9})}});
    auto view = table.view();
    World w(4, budget);
    for (int i = 0; i < 4; ++i) {
        const auto ray = cast(view, {anchor + D(1, 0, 3 * i + 1), {0, 0, -1}, 2});
        ASSERT_TRUE(std::holds_alternative<Hit>(ray));
        EXPECT_NEAR(std::get<Hit>(ray).distance, 1., 1.e-8);
        w.create({unsigned(i + 1), {{Ball{.25f}}}, {anchor + D(1, 0, 3 * i + .25)}});
    }
    for (int i = 0; i < 120; ++i) {
        const auto r = w.step(gravity, view);
        ASSERT_EQ(r.status, Status::advanced);
        ASSERT_EQ(r.staticPoints, 4u);
    }
    for (int i = 0; i < 4; ++i)
        EXPECT_NEAR(w.snapshot().bodies[i].current.center.z - anchor.z, 3 * i + .25, .0001);
}

TEST(PhysicsStreaming, TenThousandRemountsFreezeAndInvalidateSupports) {
    StaticTable table(Grid{anchor - D(32, 16, 16), 32, {2, 1, 1}}, 2);
    PagePair pages(2);
    const auto left = floorChunk({1, 91}, -32, 32, {0, 4});
    const auto right = floorChunk({1, 92}, 0, 32, {0, 4});
    const auto revision = floorChunk({1, 92}, 0, 32, {0, 4}, 2);
    applyBatch(table, pages, 1, {Mount{{0, 1}, left}, Mount{{1, 1}, right}});
    World w(2, budget);
    w.create({1, {{Ball{.25f}}}, {anchor + D(0, 0, .25)}});
    w.create({2, {{Ball{.25f}}}, {anchor + D(0, 0, 4.25)}});
    const auto initial = w.step(gravity, table.view());
    ASSERT_EQ(initial.status, Status::advanced);
    ASSERT_EQ(initial.staticPoints, 2u);
    for (std::uint64_t i = 1; i <= 10000; ++i) {
        const auto before = w.snapshot().bodies[0].current.center;
        applyBatch(table, pages, 2 * i, {Unmount{{1, i}, right->key}});
        ASSERT_EQ(w.step(gravity, table.view()).status, Status::waitingForCoverage);
        ASSERT_EQ(w.snapshot().bodies[0].current.center, before);
        ASSERT_TRUE(w.contacts().empty());
        ASSERT_EQ(table.reclaim(), 1u);
        applyBatch(table, pages, 2 * i + 1, {Mount{{1, i + 1}, i % 2 ? revision : right}});
        const auto r = w.step(gravity, table.view());
        ASSERT_EQ(r.status, Status::advanced);
        ASSERT_EQ(r.staticPoints, 2u);
        ASSERT_EQ(r.warmStarts, 0u);
    }
}
} // namespace
