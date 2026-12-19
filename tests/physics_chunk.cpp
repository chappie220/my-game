#include "engine/physics/static_stream.hpp"
#include "engine/physics/terrain_cook.hpp"
#include "engine/terrain/collision.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <limits>
#include <random>

namespace {
using namespace omg::physics::rigid;
namespace planet = omg::planet;
using D = glm::dvec3;
constexpr ChunkKey patchKey{7, 1, 4, 18, 131071, 131072, planet::Right};
constexpr planet::Patch patch{{4, 18, 131071, 131072}, planet::Right};

TEST(PhysicsStreaming, RejectsInvalidStaticGeometry) {
    const WorldTriangle good{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, 0};
    EXPECT_THROW(cook(patchKey, 1, {}, {}), std::invalid_argument);
    EXPECT_THROW(cook(patchKey, 1, {}, std::array{good, good}), std::invalid_argument);
    auto bad = good;
    bad.c = D{2, 0, 0};
    EXPECT_THROW(cook(patchKey, 1, {}, std::array{bad}), std::invalid_argument);
    bad.c = {0, 1, std::numeric_limits<double>::infinity()};
    EXPECT_THROW(cook(patchKey, 1, {}, std::array{bad}), std::invalid_argument);
    EXPECT_THROW(cook(patchKey, 1, {{}, glm::dmat3(-1)}, std::array{good}), std::invalid_argument);
}

TEST(PhysicsStreaming, LocalSubtreesPreserveRemoteLayersAndClosedEdges) {
    const D anchor{1.e7, -1.e7, 1.e7};
    const D x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
    std::vector<WorldTriangle> source;
    for (unsigned i = 0; i < 20; ++i) {
        const auto base = anchor + (10000. * i + .137) * x;
        for (unsigned floor = 0; floor < 3; ++floor) {
            const auto p = base + (floor * 1.125) * z;
            source.push_back({p, p + x, p + y, 3 * i + floor});
        }
    }
    const auto cooked = cook(patchKey, 2, {anchor, glm::dmat3(1.)}, source);
    ASSERT_EQ(cooked->leaves.size(), source.size());
    ASSERT_GT(cooked->nodes.size(), 4u);
    EXPECT_EQ(cooked->nodes.front().size, 4u);
    for (const auto &t : source) {
        const auto hit = raycastChunk(*cooked, {t.a + z * .125, -z, .5});
        ASSERT_TRUE(hit);
        EXPECT_EQ(hit->feature, t.feature);
        EXPECT_NEAR(hit->distance, .125, 1.e-8);
        std::vector<FeatureId> seen;
        visit(*cooked, t.a, t.a, &seen, [](void *p, const WorldTriangle &triangle) {
            static_cast<std::vector<FeatureId> *>(p)->push_back(triangle.feature);
        });
        ASSERT_EQ(seen.size(), 1u);
        EXPECT_EQ(seen.front(), t.feature);
    }
}

TEST(PhysicsStreaming, ActiveStitchedSurfaceAgainst100000TerrainRays) {
    omg::TaskSystem pool(2);
    omg::ResourceManager catalog(pool);
    planet::Definition definition{};
    planet::TileStream stream(catalog, definition);
    const std::array requests{planet::Request{patch, 1., 0.}};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (stream.uploads().empty() && std::chrono::steady_clock::now() < deadline) {
        stream.update(requests);
        std::this_thread::yield();
    }
    ASSERT_FALSE(stream.uploads().empty());
    EXPECT_FALSE(ActiveTerrain::capture(stream, patch));
    ASSERT_TRUE(stream.submitted());
    auto captured = ActiveTerrain::capture(stream, patch);
    ASSERT_TRUE(captured);
    const auto &terrain = *stream.active().front();
    std::shared_ptr<const CookedChunk> chunk;
    const planet::PlanetFrame placement{{1.e7, -1.e7, 1.e7}};
    auto bake = pool.submit([&, source = *captured] { chunk = source.cookTerrain(7, 1, placement); });
    bake.get();
    ASSERT_TRUE(captured->current(stream));
    ASSERT_EQ(chunk->key, patchKey);
    ASSERT_EQ(chunk->geometryRevision, terrain.checksum);
    ASSERT_EQ(chunk->leaves.size() * 3, terrain.mesh.indices.size());
    EXPECT_LT(chunk->leaves.size(), 2 * planet::cells * planet::cells);

    const std::array keys{patchKey};
    StaticTable table(PlanetCover{placement.center, keys}, 1);
    PagePair pages(1);
    const std::array<Command, 1> changes{Mount{{0, 1}, chunk}};
    ASSERT_EQ(seal(pages, {1, 1, changes}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 1), Commit::applied);
    auto view = table.view();
    std::mt19937 random(0x40ae53);
    const auto draw = [&] { return .125 + double(random() & 65535) / 65536.; };
    unsigned misses = 0;
    double worst = 0;
    for (unsigned i = 0; i < 100000; ++i) {
        const auto index = (i % chunk->leaves.size()) * 3;
        const auto &id = terrain.mesh.indices;
        const auto &v = terrain.collision;
        const double a = draw(), b = draw(), c = draw();
        const D p = (a * v[id[index]] + b * v[id[index + 1]] + c * v[id[index + 2]]) / (a + b + c);
        const D direction = -glm::normalize(p);
        const D origin = p - (draw() * 4.) * direction;
        const auto reference = planet::raycast(terrain, origin, direction, 5.);
        ASSERT_TRUE(reference);
        const auto result = cast(view, {placement.global(origin), direction, 5.});
        if (const auto *hit = std::get_if<Hit>(&result)) {
            worst = std::max(worst, std::abs(hit->distance - reference->distance));
            ASSERT_GT(glm::dot(hit->normal, reference->normal), .99999);
        } else {
            ++misses;
        }
    }
    RecordProperty("rays", 100000);
    RecordProperty("misses", misses);
    RecordProperty("peak_error_nm", std::to_string(worst * 1.e9));
    EXPECT_EQ(misses, 0u);
    EXPECT_LT(worst, .0005);
    stream.update({});
    ASSERT_TRUE(stream.submitted());
    EXPECT_FALSE(captured->current(stream));
}

TEST(PhysicsStreaming, CrossFaceStitchedEdgeRequiresBothLodLeases) {
    omg::TaskSystem pool(2);
    omg::ResourceManager catalog(pool);
    planet::TileStream stream(catalog, {});
    const planet::Patch fine{{4, 18, (1u << 18) - 1, 131072}, planet::Right};
    const auto next = planet::neighbor(fine.tile, planet::Right);
    ASSERT_NE(next.face, fine.tile.face);
    const planet::Patch coarse{{next.face, next.level - 1, next.x / 2, next.y / 2}, 0};
    const std::array requests{planet::Request{fine, 1., 0.}, planet::Request{coarse, 1., 0.}};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do {
        stream.update(requests);
        stream.submitted();
        std::this_thread::yield();
    } while (!stream.settled() && std::chrono::steady_clock::now() < deadline);
    ASSERT_TRUE(stream.settled());
    const auto a = ActiveTerrain::capture(stream, fine), b = ActiveTerrain::capture(stream, coarse);
    ASSERT_TRUE(a && b);
    const planet::PlanetFrame frame{{1.e7, -1.e7, 1.e7}};
    auto left = a->cookTerrain(7, 10, frame), right = b->cookTerrain(7, 11, frame);
    const std::array keys{left->key, right->key};
    StaticTable table(PlanetCover{frame.center, keys}, 2);
    PagePair pages(2);
    std::array<Command, 1> mount{Mount{{0, 1}, left}};
    ASSERT_EQ(seal(pages, {1, 1, mount}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 1), Commit::applied);
    const auto &tile =
        *std::ranges::find_if(stream.active(), [&](const planet::Lease &t) { return t->patch == fine; });
    const auto edgePoint = [&](unsigned k) {
        return tile->collision[(planet::cells + 1) * k + planet::cells];
    };
    auto castEdge = [&](unsigned k) {
        const D p = edgePoint(k), up = glm::normalize(p);
        return cast(table.view(), {frame.global(p + 2. * up), -up, 4.});
    };
    EXPECT_TRUE(std::holds_alternative<Pending>(castEdge(8)));
    mount.front() = Mount{{1, 1}, right};
    ASSERT_EQ(seal(pages, {2, 2, mount}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 2), Commit::applied);
    for (unsigned k = 2; k < planet::cells; k += 2) {
        const auto result = castEdge(k);
        ASSERT_TRUE(std::holds_alternative<Hit>(result)) << k;
        EXPECT_NEAR(std::get<Hit>(result).distance, 2., .0005);
        const auto center = frame.global(edgePoint(k));
        EXPECT_EQ(table.view().coverage({center, center, .1f}), omg::physics::Coverage::ready);
    }
}

} // namespace
