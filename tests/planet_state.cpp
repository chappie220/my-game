#include "engine/persistence/planet_state.hpp"
#include "engine/planet/macro_field.hpp"
#include "engine/terrain/collision.hpp"
#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include <unistd.h>

namespace omg::planet {
TEST(PlanetState, ReloadRollbackAndWorldIsolation) {
    auto dir = std::filesystem::temp_directory_path() / ("omg-planet-" + std::to_string(getpid()));
    ASSERT_TRUE(std::filesystem::create_directory(dir));
    const auto path = dir / "slot";
    Definition def;
    EXPECT_FALSE(restore(path, def));
    Expedition state;
    state.up = direction({2, 12, 47, 56});
    const auto address = locate(state.up, 19);
    state.visits[address] = 1;
    checkpoint(path, def, state);
    auto old = state;
    ++state.visits[address];
    checkpoint(path, def, state);
    EXPECT_EQ(restore(path, def)->visits.at(address), 2u);
    EXPECT_THROW(checkpoint(path, def, old), std::runtime_error);
    auto wrong = def;
    wrong.seed++;
    EXPECT_THROW(restore(path, wrong), std::runtime_error);
    wrong = def;
    wrong.topology++;
    EXPECT_THROW(restore(path, wrong), std::invalid_argument);
    std::ofstream(path.string() + ".0") << "truncated";
    auto restored = restore(path, def);
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored->up, state.up);
    EXPECT_EQ(restored->visits, old.visits);
    EXPECT_EQ(restored->revision, 1u);
    checkpoint(path, def, *restored);
    EXPECT_EQ(restored->revision, 2u);
    std::ofstream(path.string() + ".0") << "bad";
    std::ofstream(path.string() + ".1") << "bad";
    EXPECT_THROW(restore(path, def), std::runtime_error);
    std::filesystem::remove_all(dir);
}

TEST(PlanetState, MacroIdentitySeparatesFlightSlotsWithoutChangingLegacyKey) {
    auto temp = (std::filesystem::temp_directory_path() / "omg-planet-macro-XXXXXX").string();
    ASSERT_TRUE(mkdtemp(temp.data()));
    struct Cleanup {
        std::filesystem::path dir;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(dir, error); }
    } cleanup{temp};
    const auto path = cleanup.dir / "slot";
    Definition off, high, ultra;
    high.macro = macroOptions(3);
    ultra.macro = macroOptions(5);
    EXPECT_EQ(off.key(), "1-74821-1-1-4708598820135501824");
    EXPECT_NE(high.key(), off.key());
    EXPECT_NE(high.key(), ultra.key());
    auto alteredModel = high;
    alteredModel.macro.model ^= 1;
    EXPECT_THROW(alteredModel.key(), std::invalid_argument);
    Definition invalid;
    invalid.macro.model = high.macro.model;
    EXPECT_THROW(invalid.key(), std::invalid_argument);

    Expedition state;
    checkpoint(path, high, state);
    auto restored = restore(path, high);
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored->up, state.up);
    EXPECT_EQ(restored->revision, 1u);
    EXPECT_THROW(restore(path, off), std::runtime_error);
    EXPECT_THROW(restore(path, ultra), std::runtime_error);
    EXPECT_THROW(restore(path, alteredModel), std::invalid_argument);
}

TEST(PlanetWalking, RealGroundAcrossSeamReloadAndSlope) {
    const Definition d;
    const auto anchor = glm::normalize(glm::dvec3{1, 0, 1});
    const auto east = glm::normalize(glm::dvec3{1, 0, -1});
    std::optional<Hit> previous;
    unsigned mask = 0;
    std::optional<Terrain> tile;
    for (int step = -80; step <= 80; ++step) {
        auto dir = glm::normalize(anchor + east * (.25 * step / d.radius));
        auto key = locate(dir, 19);
        mask |= 1u << key.face;
        if (!tile || key != tile->patch.tile || step == 1)
            tile = generate(d, {key});
        auto hit = ground(d, *tile, dir);
        ASSERT_TRUE(hit);
        auto eye = hit->position + 1.75 * dir;
        auto contact = raycast(*tile, eye, -dir, 2.);
        ASSERT_TRUE(contact);
        EXPECT_NEAR(contact->distance, 1.75, 1e-6);
        if (previous)
            EXPECT_LT(glm::distance(hit->position, previous->position), .5);
        previous = hit;
    }
    EXPECT_EQ(mask, 17u);
}
} // namespace omg::planet
