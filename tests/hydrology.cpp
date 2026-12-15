#include "engine/environment/fields.hpp"
#include <algorithm>
#include <gtest/gtest.h>

namespace {
using namespace omg::env;
auto network() {
    std::array<Cell, 6> a{};
    // Sea 0 <- junction 1 <- {2,3}; depression 4 spills to 3. Sink 5 is isolated hydraulically.
    a[0].adjacent = {0, 1, 0, 0};
    a[1].adjacent = {0, 1, 2, 3};
    a[2].adjacent = {1, 2, 2, 2};
    a[3].adjacent = {1, 3, 3, 4};
    a[4].adjacent = {3, 4, 4, 5};
    a[5].adjacent = {4, 5, 5, 5};
    for (unsigned i = 0; i < a.size(); ++i) {
        a[i].area = (i + 1) * 1e4;
        a[i].height = i;
        a[i].moisture = a[i].groundwater = 0;
        a[i].slope = .03;
    }
    a[0].ocean = true;
    a[4].height = 2.99;
    a[5].closed = true;
    drainage(a);
    return a;
}

TEST(Hydrology, WatershedConfluenceAndTrappedLake) {
    auto a = network();
    EXPECT_EQ(a[4].receiver, 3);
    EXPECT_DOUBLE_EQ(a[4].spill, 3);
    EXPECT_EQ(a[4].basin, 0u);
    EXPECT_EQ(a[5].basin, 5u);
    EXPECT_DOUBLE_EQ(a[1].catchment, 14e4);
    EXPECT_DOUBLE_EQ(a[0].catchment, 15e4);
    for (auto &c : a)
        c.moisture = c.ocean ? 0 : c.capacity;
    a[2].water = a[3].water = 10;
    a[4].water = 3;
    a[5].water = 200;
    Budget b;
    hydrology(a, 1, b);
    EXPECT_GT(a[2].flow, 0);
    EXPECT_GT(a[3].flow, 0);
    EXPECT_NEAR(a[1].water, a[2].runoff * 1.5 + a[3].runoff * 2., 1e-11);
    EXPECT_EQ(a[4].flow, 0);
    EXPECT_EQ(a[5].flow, 0);
    a[4].precip = 25;
    hydrology(a, 2, b);
    EXPECT_GT(a[4].flow, 0);
    EXPECT_GT(b.discharge, 0);
    EXPECT_NEAR(a[4].water, 10., 1e-9);
}

TEST(Hydrology, PlateauAndFaults) {
    auto a = network();
    for (auto &c : a) {
        c.height = 3;
        c.closed = c.ocean = false;
    }
    drainage(a);
    EXPECT_TRUE(a[0].closed);
    for (auto &c : a) {
        int n = c.receiver;
        for (size_t i = 0; i < a.size() && n >= 0; ++i)
            n = a[n].receiver;
        EXPECT_EQ(n, -1);
    }
    Budget b;
    a[5].precip = -.1;
    EXPECT_THROW(hydrology(a, 1, b), std::invalid_argument);
    EXPECT_EQ(b.oceanRain, 0);
    a[5].precip = 0;
    a[0].adjacent[0] = 10;
    EXPECT_THROW(drainage(a), std::invalid_argument);
    EXPECT_THROW(drainage({}), std::invalid_argument);
    a[0].area = 0;
    EXPECT_THROW(drainage(a), std::invalid_argument);
}

TEST(Hydrology, SoilPermeabilityStorageAndMelt) {
    auto a = network();
    a[1].sand = .9;
    a[2].rock = .8;
    a[3].deposited = 3;
    a[4].organic = .12;
    a[5].soilK = a[5].air = a[5].surface = 260;
    drainage(a);
    EXPECT_EQ(a[1].soil, Soil::sand);
    EXPECT_EQ(a[2].soil, Soil::rocky);
    EXPECT_EQ(a[3].soil, Soil::clay);
    EXPECT_EQ(a[4].soil, Soil::organic);
    EXPECT_EQ(a[5].soil, Soil::frozen);
    EXPECT_GT(a[3].capacity, a[1].capacity);
    Budget b;
    for (auto &c : a)
        c.precip = 8;
    hydrology(a, 1, b);
    EXPECT_GT(a[1].infiltration, a[3].infiltration);
    EXPECT_DOUBLE_EQ(a[5].snow, 8.);
    a[5].air = 285;
    a[5].precip = 0;
    hydrology(a, 2, b);
    EXPECT_LT(a[5].snow, 8.);
    EXPECT_GT(a[5].water, 0);
}

TEST(Hydrology, AnnualWaterAndSedimentClosure) {
    auto a = network();
    a[2].slope = 1.;
    a[3].rock = .8;
    Budget b;
    double rain = 0.;
    for (unsigned h = 1; h <= 8760; ++h) {
        for (auto &c : a) {
            c.precip = (h % 5 == 0 ? 5. : 0.);
            rain += c.precip * c.area;
            c.air = h % 36 < 9 ? 265 : 287;
        }
        hydrology(a, h, b);
    }
    double wet = b.oceanRain + b.discharge, cut = 0., solids = b.sedimentExport;
    for (auto &c : a) {
        EXPECT_GE(c.water, 0);
        EXPECT_GE(c.sediment, 0);
        if (c.receiver >= 0) {
            EXPECT_GE(c.spill, a[c.receiver].spill);
        }
        wet += (c.moisture + c.groundwater + c.water + c.snow) * c.area;
        cut += c.erosion * c.area;
        solids += (c.sediment + c.deposited) * c.area;
    }
    EXPECT_GT(b.sedimentExport, 0);
    EXPECT_NEAR(rain, wet, rain * 1e-11);
    EXPECT_NEAR(cut, solids, cut * 1e-11);
    EXPECT_LT(a[2].height, 2.);
}
} // namespace
