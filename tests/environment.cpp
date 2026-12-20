#include "engine/environment/world.hpp"
#include "engine/environment/paths.hpp"
#include <gtest/gtest.h>
#include <fstream>
#include <numbers>
#include <numeric>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif
namespace omg::env {
namespace {
TEST(Environment, FractionalStepsReachSameBoundary) {
    World a({}, 1, 0), b({}, 1, 0);
    b.tick(1., 1.);
    for (int i = 0; i < 9; ++i)
        a.tick(.1, 1.);
    EXPECT_FALSE(a.stepDue(.0999));
    EXPECT_TRUE(a.stepDue(.1));
    a.tick(.1, 1.);
    EXPECT_EQ(a.time(), b.time());
    ASSERT_EQ(a.hour(), b.hour());
    for (size_t i = 0; i < a.grid().size(); ++i)
        EXPECT_EQ(a.grid()[i].air, b.grid()[i].air);
}
TEST(Environment, SphereAndClosedWaterBudget) {
    World w({}, 3, 0);
    double area = 0;
    for (auto &c : w.grid()) {
        area += c.area;
        EXPECT_NEAR(c.vaporPressure, c.rh * 611.2 * std::exp(17.67 * (c.air - 273.15) / (c.air - 29.65)),
                    1.e-8);
        EXPECT_DOUBLE_EQ(c.irradiance, sunlight({}, 0, c).irradiance);
    }
    EXPECT_NEAR(area, 4 * std::numbers::pi * w.radius() * w.radius(), 4.);
    w.advance(168);
    unsigned ocean = 0, closed = 0, active = 0, confluences = 0;
    std::vector<unsigned> connections(w.grid().size());
    for (auto &c : w.grid()) {
        ocean += c.ocean;
        closed += c.closed;
        active += c.flow > 0;
        auto ptr = &c;
        for (size_t n = 0; ptr->receiver >= 0; ++n) {
            ASSERT_LT(n, w.grid().size());
            const auto &next = w.grid().at(ptr->receiver);
            EXPECT_LE(next.spill, ptr->spill);
            ptr = &next;
        }
        EXPECT_TRUE(ptr->closed || ptr->ocean);
        if (c.receiver >= 0 && ++connections[c.receiver] == 2)
            ++confluences;
    }
    EXPECT_GT(closed, 0u);
    EXPECT_GT(ocean, 0u);
    EXPECT_GT(active, 0u);
    EXPECT_GT(confluences, 0u);
    EXPECT_LT(std::abs(w.residual()), 1.e-11 * w.budget().oceanEvap);
    auto a = w.local({1, 0, 1 + 1.e-9}, 0), b = w.local({1, 0, 1 - 1.e-9}, 0);
    EXPECT_NEAR(a.temperature, b.temperature, .0001);
    EXPECT_LT(glm::length(a.wind - b.wind), .0001);
    EXPECT_THROW(w.local({1, 0, 0}, -1.e300), std::invalid_argument);
}
TEST(Environment, PersistenceClockAndOccupantEvents) {
    namespace fs = std::filesystem;
    auto p = fs::temp_directory_path() / ("omg-env-" + std::to_string(getpid()));
    ASSERT_FALSE(fs::exists(p));
    World w({}, 2, 1);
    w.tick(10, 10, true);
    EXPECT_EQ(w.time(), 0);
    w.tick(2.5, 3);
    EXPECT_EQ(w.time(), 7.5);
    w.save(p);
    auto initial = fs::file_size(p);
    w.save(p);
    EXPECT_EQ(fs::file_size(p), initial);
    w.occupy(0, 4, true);
    w.tick(4, 12);
    w.save(p);
    {
        std::ofstream out(p, std::ios::app);
        out << "torn";
    }
    auto recovered = World::restore(p, {});
    EXPECT_EQ(w.time(), recovered.time());
    EXPECT_EQ(w.buildings()[0].rooms, recovered.buildings()[0].rooms);
    w.advance(24);
    recovered.advance(24);
    for (size_t i = 0; i < w.grid().size(); ++i) {
        EXPECT_EQ(w.grid()[i].moisture, recovered.grid()[i].moisture);
        EXPECT_EQ(w.grid()[i].air, recovered.grid()[i].air);
        EXPECT_EQ(w.communities()[i].plants[0].biomass, recovered.communities()[i].plants[0].biomass);
    }
    recovered.save(p);
    EXPECT_THROW(World::restore(p, {1, 42}), std::runtime_error);
    EXPECT_THROW(World({}, 2, 1).save(p), std::runtime_error);
    auto alias = p.string() + ".alias";
    fs::create_hard_link(p, alias);
    EXPECT_THROW(distinctOutputs({alias, p}), std::invalid_argument);
    fs::remove(alias);
    auto frames = fs::path(p.string() + ".frames");
    EXPECT_THROW(distinctOutputs({frames}, frames), std::invalid_argument);
    EXPECT_THROW(distinctOutputs({frames / "00000.ppm"}, frames), std::invalid_argument);
    EXPECT_THROW(distinctOutputs({frames.parent_path()}, frames), std::invalid_argument);
    EXPECT_NO_THROW(distinctOutputs({p, frames.string() + "2"}, frames));
    fs::create_directory_symlink(frames, alias);
    auto linked = fs::path(alias) / "unmade" / "00000.ppm";
    EXPECT_THROW(distinctOutputs({linked}, frames), std::invalid_argument);
    auto futureLink = frames / ".." / fs::path(alias).filename() / "00000.ppm";
    EXPECT_THROW(distinctOutputs({futureLink}, frames), std::invalid_argument);
    EXPECT_FALSE(fs::exists(frames));
    fs::remove(alias);
    fs::create_directory_symlink(frames.parent_path(), alias);
    EXPECT_THROW(distinctOutputs({fs::path(alias) / frames.filename() / "00000.ppm"}, frames),
                 std::invalid_argument);
    EXPECT_NO_THROW(distinctOutputs({fs::path(alias) / p.filename()}, frames));
    fs::remove(alias);
    {
        std::ofstream out(p);
        out << "private";
    }
    EXPECT_THROW(w.save(p), std::runtime_error);
    EXPECT_EQ(fs::file_size(p), 7u);
    fs::remove(p);
    EXPECT_THROW(w.tick(-1, 1), std::invalid_argument);
    EXPECT_THROW(w.occupy(1, 4, false), std::invalid_argument);
}
TEST(Environment, SeasonalGuildsAndMortality) {
    Cell c;
    c.air = 292;
    c.daylight = 14;
    c.irradiance = 190;
    c.nutrients = .8;
    c.moisture = 65;
    c.precip = .13;
    Community b;
    for (int i = 1; i <= 2400; i++)
        ecology(c, b, i);
    EXPECT_GT(c.vegetation, .75);
    EXPECT_NEAR(std::accumulate(b.weights.begin(), b.weights.end(), 0.), 1., 1e-12);
    EXPECT_GT(b.plants[2].suitability, b.plants[5].suitability);
    EXPECT_EQ(b.plants[2].stage, Stage::mature);
    c.air = 267;
    for (int i = 2401; i <= 2424; i++)
        ecology(c, b, i);
    EXPECT_EQ(b.plants[2].stage, Stage::dormant);
    c.air = 345;
    c.moisture = 0;
    for (int i = 2425; i <= 4104; i++)
        ecology(c, b, i);
    EXPECT_EQ(b.plants[2].stage, Stage::dead);
    EXPECT_EQ(c.vegetation, 0.);
}
TEST(Environment, MediterraneanSeasonalityAndDifferentSeeds) {
    Cell c;
    c.air = 290;
    c.daylight = 10;
    c.precip = .2;
    c.moisture = 60;
    Community b;
    for (unsigned i = 1; i <= 24 * 90; ++i)
        ecology(c, b, i);
    c.precip = 0;
    c.daylight = 14;
    for (unsigned i = 24 * 90 + 1; i <= 24 * 180; ++i)
        ecology(c, b, i);
    EXPECT_EQ(biomes[b.dominant], "mediterranean");
    World a({}, 2, 0), other({1, 861}, 2, 0);
    bool changed = false;
    for (size_t i = 0; i < a.grid().size(); ++i)
        changed |= a.grid()[i].height != other.grid()[i].height;
    EXPECT_TRUE(changed);
}
} // namespace
} // namespace omg::env
