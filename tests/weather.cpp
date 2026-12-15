#include "engine/environment/fields.hpp"
#include <cmath>
#include <gtest/gtest.h>

namespace {
using namespace omg::env;
Cell site(D up = {1., 0., 0.}) {
    Cell c;
    c.up = c.normal = glm::normalize(up);
    c.area = 1.e11;
    return c;
}
TEST(Weather, SunRotationSolsticeAndSlope) {
    Orbit orbit;
    auto eq = site();
    double solstice = 24. * orbit.yearDays / 4;
    EXPECT_NEAR(sunlight(orbit, 0, eq).daylightHours, 12., 1e-9);
    EXPECT_GT(sunlight(orbit, 0, eq).irradiance, 1000.);
    EXPECT_EQ(sunlight(orbit, 12, eq).irradiance, 0.);
    EXPECT_NEAR(sunlight(orbit, 6, site({0, 0, 1})).direction.z, 1., 1.e-4);
    EXPECT_EQ(sunlight(orbit, solstice, site({0, 1, 0})).daylightHours, 24.);
    EXPECT_EQ(sunlight(orbit, solstice, site({0, -1, 0})).irradiance, 0.);
    EXPECT_EQ(sunlight(orbit, solstice * 3, site({0, -1, 0})).daylightHours, 24.);
    auto slope = eq;
    slope.normal = {0, 0, 1};
    EXPECT_EQ(sunlight(orbit, 0, slope).irradiance, 0.);
    EXPECT_GT(sunlight(orbit, 5, eq).irradiance, 0.);
    EXPECT_EQ(sunlight(orbit, 5, eq, .5).irradiance, 0.);
    eq.cloud = 1.;
    EXPECT_LT(sunlight(orbit, 0, eq).irradiance, 500.);
}
TEST(Weather, WaterBudgetAndAdvection) {
    std::array cells{site(), site({.99, 0, .1})};
    cells[0].adjacent[0] = 1;
    cells[1].adjacent = {0, 1, 1, 1};
    cells[0].area = 1.e10;
    cells[1].area = 4.e10;
    cells[0].ocean = true;
    cells[0].vapor = 50;
    cells[1].vapor = 0;
    cells[1].moisture = 0;
    auto store = [&] {
        double w = 0;
        for (auto &c : cells)
            w += c.area * (c.vapor + c.moisture + c.water);
        return w;
    };
    Budget b;
    double base = store(), rain = 0;
    for (unsigned k = 0; k < 240; ++k) {
        weather(cells, {}, k, b);
        EXPECT_GT(cells[1].vapor, 0.);
        for (auto &c : cells) {
            rain += c.area * c.precip;
            EXPECT_GE(c.vapor, 0.);
            EXPECT_NEAR(glm::dot(c.up, c.wind), 0., 1.e-9);
            EXPECT_NEAR(c.rh * 611.2 * std::exp(17.67 * (c.air - 273.15) / (c.air - 29.65)),
                        c.vaporPressure, 1.e-6);
        }
    }
    EXPECT_GT(rain, 0.);
    EXPECT_GT(b.oceanEvap, 0.);
    EXPECT_NEAR(store() + rain, base + b.oceanEvap, base * 1.e-12);
}
TEST(Weather, AnnualResponseAndAltitude) {
    std::array cells{site(), site(), site(), site({0, 1, 0})};
    cells[1].ocean = true;
    cells[2].height = 4000.;
    for (unsigned i = 0; i < 4; i++)
        cells[i].adjacent.fill(i);
    Budget b;
    weather(cells, {}, 0, b);
    EXPECT_GT(cells[0].surface, cells[1].surface);
    EXPECT_LT(cells[2].pressure, cells[0].pressure);
    double summer = 0;
    for (unsigned k = 1; k <= 8766; k++) {
        weather(cells, {}, k, b);
        if (k == 2700)
            summer = cells[3].air;
        if (k == 7100) {
            EXPECT_GT(summer, cells[3].air + 15.);
        }
        for (auto &c : cells) {
            ASSERT_GT(c.air, 160.);
            ASSERT_LT(c.air, 350.);
            ASSERT_GT(c.density, 0.);
        }
    }
    EXPECT_GT(cells[0].air, cells[2].air + 10.);
    EXPECT_GT(cells[0].air, cells[3].air + 20.);
}
TEST(Weather, InvalidInputBeforeUpdate) {
    std::array cells{site(), site()};
    Budget b;
    cells[1].area = 0;
    EXPECT_THROW(weather(cells, {}, 0, b), std::invalid_argument);
    EXPECT_EQ(cells[0].air, 285.);
    cells[1].area = 1.e10;
    cells[1].adjacent[2] = 3;
    EXPECT_THROW(weather(cells, {}, 0, b), std::invalid_argument);
    EXPECT_THROW(sunlight({}, NAN, cells[0]), std::invalid_argument);
    EXPECT_THROW(sunlight(Orbit{0}, 0, cells[0]), std::invalid_argument);
}
} // namespace
