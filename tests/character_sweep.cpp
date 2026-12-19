#include "engine/physics/static_stream.hpp"
#include <cmath>
#include <gtest/gtest.h>
#include <limits>

namespace {
using namespace omg::physics::rigid;
using D = glm::dvec3;

void mount(StaticTable &table, std::initializer_list<Mount> commands) {
    std::vector<Command> batch(commands.begin(), commands.end());
    PagePair pages(batch.size());
    ASSERT_EQ(seal(pages, {1, 1, batch}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, 1), Commit::applied);
}

auto floorTile(D origin, double height, ChunkKey key = {1, 5}) {
    const D p = origin + D{0, 0, height};
    const WorldTriangle floor[]{{p, p + D(4, 0, 0), p + D(0, 4, 0), 18}};
    return cook(key, 1, {origin}, floor);
}

TEST(CharacterPresentation, SphereSweepPlaneDistanceAndClosedFeatures) {
    const D home(1.e7, -1.e7, 6371000.);
    StaticTable table(Grid{home - D(12), 24, {1, 1, 1}}, 1);
    mount(table, {{Slot{0, 1}, floorTile(home, 0)}});
    const auto view = table.view();
    double peak = 0;
    for (int i = 0; i < 1000; ++i) {
        const double radius = .05 + i * .0004;
        const D direction(.1, -.1, -1.);
        const auto result = cast(view, WorldSphereSweep{home + D(1, 1, 4), 7. * direction, 6, radius});
        ASSERT_TRUE(std::holds_alternative<Hit>(result));
        const auto &hit = std::get<Hit>(result);
        peak = std::max(peak, std::abs(hit.distance - (4. - radius) * glm::length(direction)));
        EXPECT_EQ(hit.feature, 18u);
        EXPECT_NEAR(hit.point.z, home.z, .0001);
        EXPECT_NEAR(hit.normal.z, 1., 1.e-6);
    }
    EXPECT_LT(peak, .0001);
    RecordProperty("plane_error_um", std::to_string(peak * 1.e6));

    auto drop = [&](D p, double length) {
        return cast(view, WorldSphereSweep{home + p, {0, 0, -1}, length, .5});
    };
    EXPECT_NEAR(std::get<Hit>(drop({1, -.3, 2}, 4)).distance, 1.6, .0001); // edge
    EXPECT_NEAR(std::get<Hit>(drop({-.5, 0, 2}, 4)).distance, 2., .0001); // tangent vertex
    EXPECT_TRUE(std::holds_alternative<Miss>(drop({1, -.51, 2}, 4)));
    EXPECT_EQ(std::get<Hit>(drop({1, 1, .25}, 0)).distance, 0.);
    EXPECT_EQ(std::get<Hit>(drop({1, 1, 2}, 1.5)).distance, 1.5);
    EXPECT_TRUE(std::holds_alternative<Miss>(drop({1, 1, 2}, 1.49)));
    EXPECT_NEAR(std::get<Hit>(cast(view, WorldSphereSweep{home + D(1, -2, 0), {0, 1, 0}, 4, .5}))
                    .distance, 1.5, .0001);
}

TEST(CharacterPresentation, SphereSweepOrdersUnknownCoverageByRadius) {
    StaticTable table(Grid{D(0), 4, {1, 1, 3}}, 3);
    mount(table, {{Slot{0, 1}, floorTile({}, 2)}, {Slot{2, 1}, floorTile({0, 0, 8}, 2)}});
    const auto view = table.view();
    auto probe = [&](D p, double distance) {
        return cast(view, WorldSphereSweep{p, {0, 0, -1}, distance, .25});
    };
    EXPECT_EQ(std::get<Hit>(probe({1, 1, 11}, 20)).distance, .75); // unknown after first hit
    EXPECT_TRUE(std::holds_alternative<Miss>(probe({1, 1, 9}, .7)));
    EXPECT_EQ(std::get<Pending>(probe({1, 1, 9}, .8)).required.level, 1u);
    EXPECT_EQ(std::get<Pending>(probe({1, 1, 9}, 10)).required.level, 1u);
    EXPECT_EQ(std::get<Pending>(probe({1, 1, 8.125}, 0)).required.level, 1u);
    EXPECT_TRUE(std::holds_alternative<Pending>(probe({.1, 1, 11}, 2)));
    EXPECT_TRUE(std::holds_alternative<Pending>(probe({1, 1, 1}, .8)));
}

TEST(CharacterPresentation, PlanetSphereSweepTouchesAdjacentFaceBeforeCentreRay) {
    const ChunkKey north{1, 3, 4};
    const D planet(-5.e6, 0, -5.e6);
    StaticTable table(PlanetCover{planet, {&north, 1}}, 1);
    mount(table, {{Slot{0, 1}, floorTile({-4, 0, 0}, 0, north)}});
    const auto view = table.view();
    const D origin{-.125, 1, .125};
    const D along{0, 1, 0};
    EXPECT_TRUE(std::holds_alternative<Miss>(cast(view, WorldRay{origin, along, 1})));
    EXPECT_TRUE(std::holds_alternative<Pending>(cast(view, WorldSphereSweep{origin, along, 1, .25})));
}

TEST(CharacterPresentation, InvalidSphereSweepFailsAtQueryBoundary) {
    StaticTable table(Grid{D(0), 4, {1, 1, 1}}, 1);
    const auto view = table.view();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const D p(1), v(0, 1, 0);
    for (WorldSphereSweep invalid : {WorldSphereSweep{D(nan), v, 1, .2}, {p, D(nan), 1, .2},
                                    {p, D(0), 1, .2}, {p, v, -1, .2}, {p, v, nan, .2},
                                    {p, v, 1, 0}, {p, v, 1, -.2}, {p, v, 1, nan}})
        EXPECT_THROW({ const auto result = cast(view, invalid); FAIL() << result.index(); },
                     std::invalid_argument);
}
} // namespace
