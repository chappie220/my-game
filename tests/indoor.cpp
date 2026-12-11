#include "engine/environment/indoor.hpp"
#include <array>
#include <gtest/gtest.h>
#include <limits>

namespace {
using namespace omg::env;

TEST(Indoor, OccupantsAndEnergyInSealedSpace) {
    const auto r = room(90.);
    EXPECT_NEAR(r.pressure(), 101325., 1.e-8);
    EXPECT_NEAR(r.humidity(), .5, 1.e-12);
    std::array rooms{r, r, r};
    rooms[1].occupants = 1;
    rooms[2].occupants = 3;
    indoorStep(rooms, {}, {}, 3600.);
    EXPECT_EQ(rooms[0], r);
    EXPECT_LT(rooms[2].oxygen(), rooms[1].oxygen());
    EXPECT_GT(rooms[2].co2Ppm(), rooms[1].co2Ppm());
    EXPECT_GT(rooms[2].pressure(), rooms[1].pressure());
    EXPECT_NEAR(rooms[2].o2, r.o2 - .000225 * 10800, 1.e-9);
    EXPECT_NEAR(rooms[2].co2, r.co2 + .00019 * 10800, 1.e-9);
    EXPECT_NEAR(rooms[2].vapor + rooms[2].condensate, r.vapor + .00062 * 10800, 1.e-9);
    EXPECT_NEAR(rooms[2].energy() - r.energy(), (75 + .00062 * 44000.) * 10800, 1.e-5);
}

TEST(Indoor, DoorsConserveSpeciesAndEnergyAcrossVolumes) {
    std::array rooms{room(35., {285., 92000., .85}), room(80., {300., 104000., .35}), room(105.)};
    rooms[0].capacity = 120000.;
    rooms[0].tracer = 110.;
    const auto before = rooms;
    const std::array doors{Door{0, 1, .16}, Door{1, 2, .044}};
    indoorStep(rooms, doors, {}, 7200.);
    EXPECT_GT(rooms[2].tracer, 0.);
    EXPECT_GT(rooms[0].kelvin, before[0].kelvin);
    auto sum = [](const auto &set) {
        std::array<double, 6> total{};
        for (const Room &r : set) {
            total[0] += r.o2;
            total[1] += r.co2;
            total[2] += r.inert;
            total[3] += r.vapor + r.condensate;
            total[4] += r.tracer;
            total[5] += r.energy();
        }
        return total;
    };
    const auto a = sum(before), b = sum(rooms);
    for (std::size_t i = 0; i < a.size(); ++i)
        EXPECT_NEAR(a[i], b[i], a[i] * 1.e-11);
    auto replay = before;
    indoorStep(replay, doors, {}, 7200.);
    EXPECT_EQ(replay, rooms);
}

TEST(Indoor, CondensationAndSolarRewarming) {
    std::array rooms{room(60., {300., 101325., .95})};
    auto &r = rooms[0];
    const auto water = r.vapor;
    r.conductance = 100.;
    indoorStep(rooms, {}, {273., 101325., .7}, 3600.);
    EXPECT_GT(r.condensate, 0.);
    EXPECT_NEAR(r.humidity(), 1., 1.e-10);
    EXPECT_NEAR(r.condensate + r.vapor, water, 1.e-9);
    r.glazing = 4.;
    r.equipment = 60.;
    indoorStep(rooms, {}, {300., 101325., .2, 500.}, 3600.);
    EXPECT_LT(r.humidity(), 1.);
    EXPECT_NEAR(r.vapor, water, 1.e-9);
}

TEST(Indoor, ExchangeAndThermalInertia) {
    auto r = room(50.);
    r.occupants = 1;
    r.emission = .1;
    std::array rooms{r, r, r, r, r};
    rooms[1].leakage = .005;
    rooms[2].window = .08;
    rooms[3].ventilation = .08;
    rooms[3].filter = .05;
    rooms[4].capacity = 500000.;
    indoorStep(rooms, {}, {}, 3600.);
    EXPECT_LT(rooms[2].co2Ppm(), rooms[1].co2Ppm());
    EXPECT_LT(rooms[1].co2Ppm(), rooms[0].co2Ppm());
    EXPECT_EQ(rooms[2].co2Ppm(), rooms[3].co2Ppm());
    EXPECT_LT(rooms[3].tracer, rooms[2].tracer);
    EXPECT_LT(rooms[4].kelvin, rooms[0].kelvin);
    EXPECT_GT(rooms[4].humidity(), r.humidity());
    rooms[2].window = 0.;
    rooms[3].ventilation = 0.;
    auto previous = rooms[2].co2Ppm();
    indoorStep(rooms, {}, {}, 600.);
    EXPECT_GT(rooms[2].co2Ppm(), previous);
}

TEST(Indoor, BudgetAndFailureAtomicity) {
    std::array rooms{room(60.), room(20.)};
    rooms[0].occupants = 1;
    auto invalid = [&](Door d, Outdoor o, double dt) {
        const auto before = rooms;
        EXPECT_THROW(indoorStep(rooms, std::array{d}, o, dt), std::invalid_argument);
        EXPECT_EQ(rooms, before);
    };
    invalid({0, 2, 0.}, {}, 10.);
    invalid({1, 1, .02}, {}, 10.);
    invalid({0, 1, -1.}, {}, 10.);
    invalid({0, 1, 1.e8}, {}, 3600.);
    invalid({0, 1, .01}, {273., 90000., 1.1}, 5.);
    invalid({0, 1, .01}, {}, std::numeric_limits<double>::quiet_NaN());
    EXPECT_THROW(room(0.), std::invalid_argument);
    rooms[1].equipment = 1.e8;
    invalid({0, 1, .01}, {}, 60.);
}
} // namespace
