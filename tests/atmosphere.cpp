#include "engine/environment/atmosphere.hpp"
#include "engine/environment/weather_state.hpp"
#include "engine/environment/world.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string_view>

namespace {
using namespace omg::env;
constexpr double radius = 6371000.;
constexpr double freezing = 273.15;
constexpr double invalid = std::numeric_limits<double>::quiet_NaN();

Cell site() {
    Cell c;
    c.up = c.normal = {1., 0., 0.};
    c.area = 1.e11;
    return c;
}

TEST(Atmosphere, SolarExtinctionAndColor) {
    const D noon = opticalTransmittance(1., 1.75, radius, 1.);
    const D sunset = opticalTransmittance(.04, 1.75, radius, 1.);
    const D haze = opticalTransmittance(1., 1.75, radius, 4.);
    const D mountain = opticalTransmittance(1., 4500., radius, 1.);
    // Reference quadrature with 10,000 uniformly spaced chord samples.
    const D noonReference{.94038, .86764, .76236};
    const D sunsetReference{.35780, .10057, .00888};
    for (int i = 0; i < 3; ++i) {
        EXPECT_NEAR(noon[i], noonReference[i], .001);
        EXPECT_NEAR(sunset[i], sunsetReference[i], .003);
        EXPECT_LT(noon[i], mountain[i]);
        EXPECT_LE(mountain[i], 1.);
        EXPECT_LT(haze[i], noon[i]);
    }
    EXPECT_GT(sunset.r, sunset.g);
    EXPECT_GT(sunset.g, sunset.b);
    EXPECT_GT(sunset.r * noon.b, 2. * sunset.b * noon.r);
    D previous{};
    for (double mu : {.01, .04, .12, .4, .7, 1.}) {
        D sunlightRGB = opticalTransmittance(mu, 1.75, radius, 1.);
        EXPECT_TRUE(glm::all(glm::greaterThan(sunlightRGB, previous))) << mu;
        previous = sunlightRGB;
    }
}

TEST(Atmosphere, SpaceAndPlanetOcclusion) {
    constexpr double orbit = 10000000.;
    EXPECT_EQ(opticalTransmittance(1., orbit, radius, 1.), D(1.));
    EXPECT_EQ(opticalTransmittance(0., orbit, radius, 1.), D(1.));
    EXPECT_EQ(opticalTransmittance(-1., orbit, radius, 1.), D(0.));
    EXPECT_EQ(opticalTransmittance(-.1, 1.75, radius, 1.), D(0.));
    // A grazing ray from orbit traverses atmosphere without hitting ground.
    const double impact = (radius + 12000.) / (radius + orbit);
    const auto limb = opticalTransmittance(-std::sqrt(1. - impact * impact), orbit, radius, 1.);
    EXPECT_GT(limb.b, 0.);
    EXPECT_LT(limb.b, limb.r);
    EXPECT_LT(limb.r, 1.);
}

TEST(Atmosphere, LunarOrbitAndPhase) {
    constexpr double cycle = 29.530588 * 24.;
    const auto c = site();
    const auto initial = moonlight({}, 0., c);
    for (double h : {0., 11.5, 123., 674., 3660.}) {
        const auto moon = moonlight({}, h, c);
        const auto repeat = moonlight({}, h, c);
        EXPECT_EQ(moon.direction, repeat.direction);
        EXPECT_EQ(moon.phase, repeat.phase);
        EXPECT_EQ(moon.illumination, repeat.illumination);
        EXPECT_NEAR(glm::length(moon.direction), 1., 1.e-12);
        EXPECT_GE(moon.phase, 0.);
        EXPECT_LT(moon.phase, 1.);
        EXPECT_NEAR(std::remainder(moon.phase - initial.phase - h / cycle, 1.), 0., 1.e-10);
        EXPECT_NEAR(moon.illumination, .5 * (1. - glm::dot(moon.direction, sunlight({}, h, c).direction)),
                    1.e-12);
    }
    const double nextNew = (1. - initial.phase) * cycle;
    EXPECT_LT(moonlight({}, nextNew, c).illumination, .003);
    EXPECT_GT(moonlight({}, nextNew + cycle * .5, c).illumination, .997);

    // Removing the axial tilt makes the ecliptic normal the Y axis.
    Orbit equatorial;
    equatorial.tilt = 0.;
    double peak = 0.;
    for (int h = 0; h < cycle; ++h)
        peak = std::max(peak, std::abs(moonlight(equatorial, h, c).direction.y));
    EXPECT_NEAR(std::asin(peak) * 180. / std::numbers::pi, 5.145, .001);
}

using Kind = WeatherKind;
struct Regime {
    std::string_view name;
    Kind kind;
    double air, ground, rh, cloud, precipitation, speed;
};
// Synthetic observations are independent of the preset profiles. Hourly
// precipitation is measured as liquid equivalent, including snow and hail.
constexpr std::array<Regime, 18> observations{{
    {"clear", Kind::clear, 293., 295., .43, 0., 0., 2.},
    {"overcast", Kind::overcast, 289., 289., .8, .95, 0., 5.},
    {"light-rain", Kind::lightRain, 288., 289., .87, .65, 1., 3.},
    {"moderate-rain", Kind::moderateRain, 289., 289., .9, .8, 5., 4.},
    {"heavy-rain", Kind::heavyRain, 291., 291., .92, .95, 12., 8.},
    {"thunderstorm", Kind::thunderstorm, 298., 305., .87, .9, 10., 9.},
    {"rainstorm", Kind::rainstorm, 294., 294., .94, .99, 30., 13.},
    {"extreme-rainstorm", Kind::extremeRainstorm, 294., 294., .95, 1., 65., 21.},
    {"light-snow", Kind::lightSnow, 268., 266., .85, .8, .2, 3.},
    {"moderate-snow", Kind::moderateSnow, 269., 268., .88, .85, 1., 5.},
    {"heavy-snow", Kind::heavySnow, 269., 268., .9, 1., 3., 8.},
    {"blizzard", Kind::blizzard, 264., 263., .94, 1., 4., 20.},
    {"hail", Kind::hail, 294., 301., .89, 1., 15., 15.},
    {"frost", Kind::frost, 271., 267., .88, .05, 0., 1.},
    {"gale", Kind::gale, 291., 293., .55, .4, 0., 21.},
    {"fog", Kind::fog, 281., 280., .95, .15, 0., 1.},
    {"sandstorm", Kind::sandstorm, 306., 314., .12, .03, 0., 20.},
    {"freezing-rain", Kind::freezingRain, 274., 271., .94, 1., 2., 4.},
}};

void checkBounds(const WeatherSnapshot &w) {
    for (double fraction : {w.humidity, w.cloudCover, w.cirrusCover, w.convection, w.darkness, w.dust,
                            w.aurora, w.lightPollution, w.wetness, w.snowCover, w.frostCover, w.hailCover,
                            w.glazeCover}) {
        EXPECT_GE(fraction, 0.);
        EXPECT_LE(fraction, 1.);
    }
    EXPECT_GE(w.temperature, 150.);
    EXPECT_LE(w.temperature, 365.);
    EXPECT_GT(w.pressure, 0.);
    EXPECT_GT(w.fogHeight, 0.);
    EXPECT_GT(w.visibility, 0.);
    EXPECT_NEAR(w.fogDensity * w.visibility, 3.912, .001);
    EXPECT_GE(w.turbidity, 0.);
    if (w.cloudCover >= .03) {
        EXPECT_GT(w.cloudThickness, 0.);
    }
    for (double value : {w.rainRate, w.snowRate, w.hailRate, w.lightningRate, w.cloudThickness,
                         glm::length(w.wind)}) {
        EXPECT_TRUE(std::isfinite(value));
        EXPECT_GE(value, 0.);
    }
}

void checkPhase(const WeatherSnapshot &w, const Regime &r) {
    const double total = w.rainRate + w.snowRate + w.hailRate;
    if (r.precipitation == 0.) {
        EXPECT_EQ(total, 0.);
        return;
    }
    EXPECT_GT(total, 0.);
    EXPECT_GT(w.cloudCover, .4);
    EXPECT_GT(w.cloudThickness, 0.);
    if (r.kind == Kind::hail) {
        EXPECT_GT(w.hailRate, 0.);
        EXPECT_GT(w.hailCover, 0.);
        EXPECT_GT(w.convection, 0.);
    } else if (r.kind == Kind::freezingRain) {
        EXPECT_EQ(w.rainRate, total);
        EXPECT_LT(w.surfaceTemperature, freezing);
        EXPECT_GT(w.glazeCover, 0.);
    } else if (r.air < freezing) {
        EXPECT_EQ(w.snowRate, total);
        EXPECT_LT(w.temperature, freezing);
        EXPECT_GT(w.snowCover, 0.);
    } else {
        EXPECT_EQ(w.rainRate, total);
        EXPECT_GT(w.temperature, freezing);
        EXPECT_GT(w.wetness, 0.);
    }
}

TEST(Atmosphere, ClassifiesAllObservedRegimes) {
    for (const auto &r : observations) {
        SCOPED_TRACE(r.name);
        auto c = site();
        c.air = r.air;
        c.surface = r.ground;
        c.rh = r.rh;
        c.cloud = r.cloud;
        c.precip = r.precipitation;
        c.wind = {0., 0., r.speed};
        if (r.kind == Kind::sandstorm)
            c.sand = .9;
        const auto w = classifyWeather(c, sunlight({}, r.kind == Kind::frost ? 12. : 0., c));
        EXPECT_EQ(w.kind, r.kind);
        checkBounds(w);
        checkPhase(w, r);
        EXPECT_EQ(w.temperature, c.air);
        EXPECT_EQ(w.humidity, c.rh);
        EXPECT_EQ(w.pressure, c.pressure);
        EXPECT_EQ(w.wind, c.wind);
        EXPECT_NEAR(w.rainRate + w.hailRate + w.snowRate, c.precip, 1.e-10);
    }
}

TEST(Atmosphere, PreservesWeatherCellCloudFraction) {
    auto c = site();
    for (double fraction : {0., .002, .029, .36, .63, .9}) {
        c.cloud = fraction;
        const auto w = classifyWeather(c, sunlight({}, 0., c));
        EXPECT_DOUBLE_EQ(w.cloudCover, fraction);
        if (fraction < .03) {
            EXPECT_EQ(w.kind, Kind::clear);
            EXPECT_LT(w.cirrusCover, .03);
        }
    }
}

TEST(Atmosphere, PlanetCellsPreservePrecipitationAndWind) {
    World world({}, 1, 0);
    world.advance(24);
    for (const auto &cell : world.grid()) {
        const auto w = classifyWeather(cell, sunlight(world.orbit(), world.time(), cell));
        checkBounds(w);
        EXPECT_NEAR(glm::dot(w.wind, cell.up), 0., 1.e-9);
        EXPECT_NEAR(w.rainRate + w.hailRate + w.snowRate, cell.precip, 1.e-10);
    }
}

TEST(Atmosphere, PresetsReplaceIncompatibleConditions) {
    auto base = site();
    base.up = base.normal = glm::normalize(D(1., 1., 1.));
    base.wind = {-2., 1., 1.};
    base.precip = 5.;
    base.cloud = base.rh = 1.;
    base.snow = 10.;
    base.air = base.surface = 268.;
    const auto clear = weatherPreset(Kind::clear, base);
    for (const auto &r : observations) {
        SCOPED_TRACE(r.name);
        EXPECT_EQ(parseWeatherKind(r.name), r.kind);
        EXPECT_EQ(weatherKindName(r.kind), r.name);
        const auto w = weatherPreset(r.kind, base);
        EXPECT_EQ(w.kind, r.kind);
        checkBounds(w);
        checkPhase(w, r);
        EXPECT_NEAR(glm::dot(w.wind, base.up), 0., 1.e-9);
        if (r.precipitation > 0.) {
            EXPECT_GT(w.humidity, .7);
            EXPECT_LT(w.visibility, clear.visibility);
        }
    }
    EXPECT_EQ(clear.cloudCover, 0.);
    EXPECT_EQ(clear.cloudThickness, 0.);
    EXPECT_EQ(clear.cirrusCover, 0.);
    EXPECT_EQ(clear.lightningRate, 0.);
    EXPECT_EQ(clear.dust, 0.);
    EXPECT_GT(clear.visibility, 20000.);
    EXPECT_GE(weatherPreset(Kind::overcast, base).cloudCover, .9);
    const auto storm = weatherPreset(Kind::thunderstorm, base);
    EXPECT_GT(storm.lightningRate, 0.);
    EXPECT_GT(storm.convection, .5);
    const auto blizzard = weatherPreset(Kind::blizzard, base);
    EXPECT_GE(glm::length(blizzard.wind), 15.);
    EXPECT_LT(blizzard.visibility, 1000.);
    EXPECT_GE(glm::length(weatherPreset(Kind::gale, base).wind), 17.);
    const auto fog = weatherPreset(Kind::fog, base);
    EXPECT_GT(fog.humidity, .95);
    EXPECT_LT(fog.visibility, 1000.);
    EXPECT_LT(glm::length(fog.wind), 4.);
    const auto dust = weatherPreset(Kind::sandstorm, base);
    EXPECT_GT(dust.dust, .5);
    EXPECT_GT(dust.turbidity, clear.turbidity);
    EXPECT_LT(dust.humidity, .35);
    EXPECT_LT(dust.visibility, 1000.);
    EXPECT_GT(glm::length(dust.wind), 12.);
    const auto frost = weatherPreset(Kind::frost, base);
    EXPECT_GT(frost.frostCover, 0.);
    EXPECT_LT(frost.surfaceTemperature, freezing);
    EXPECT_EQ(frost.wetness, 0.);
    EXPECT_LT(weatherPreset(Kind::freezingRain, base).temperature, freezing);
}

TEST(Atmosphere, PolarSkyAndWinds) {
    EXPECT_EQ(weatherPreset(Kind::clear, site()).aurora, 0.);
    for (double hemisphere : {-1., 1.}) {
        auto c = site();
        c.up = c.normal = {0., hemisphere, 0.};
        const auto gale = weatherPreset(Kind::gale, c);
        EXPECT_GE(glm::length(gale.wind), 17.);
        EXPECT_NEAR(glm::dot(gale.wind, c.up), 0., 1.e-9);
        c.up = c.normal = glm::normalize(D{.35, hemisphere, 0.});
        EXPECT_GT(weatherPreset(Kind::clear, c).aurora, 0.);
    }
}

TEST(Atmosphere, PresetSeverityIncreasesWaterFlux) {
    const auto base = site();
    double previous = 0.;
    for (Kind kind : {Kind::lightRain, Kind::moderateRain, Kind::heavyRain, Kind::rainstorm,
                      Kind::extremeRainstorm}) {
        auto w = weatherPreset(kind, base);
        EXPECT_GT(w.rainRate, previous);
        previous = w.rainRate;
    }
    previous = 0.;
    for (Kind kind : {Kind::lightSnow, Kind::moderateSnow, Kind::heavySnow, Kind::blizzard}) {
        auto w = weatherPreset(kind, base);
        EXPECT_GT(w.snowRate, previous);
        previous = w.snowRate;
    }
}

TEST(Atmosphere, RejectsInvalidInputs) {
    for (auto text : {"", "auto", "sunny", "fog ", "CLEAR", "light_rain"})
        EXPECT_THROW(parseWeatherKind(text), std::invalid_argument);
    EXPECT_THROW(opticalTransmittance(1.1, 0., radius, 1.), std::invalid_argument);
    EXPECT_THROW(opticalTransmittance(invalid, 0., radius, 1.), std::invalid_argument);
    EXPECT_THROW(opticalTransmittance(1., -1., radius, 1.), std::invalid_argument);
    EXPECT_THROW(opticalTransmittance(1., 0., 0., 1.), std::invalid_argument);
    EXPECT_THROW(opticalTransmittance(1., 0., radius, -1.), std::invalid_argument);
    EXPECT_THROW(moonlight({}, invalid, site()), std::invalid_argument);
    EXPECT_THROW(moonlight(Orbit{0.}, 0., site()), std::invalid_argument);
    EXPECT_THROW(moonlight({}, 0., Cell{}), std::invalid_argument);
    const auto sun = sunlight({}, 0., site());
    auto bad = site();
    bad.rh = invalid;
    EXPECT_THROW(classifyWeather(bad, sun), std::invalid_argument);
    bad = site();
    bad.precip = -1.;
    EXPECT_THROW(classifyWeather(bad, sun), std::invalid_argument);
    auto invalidSun = sun;
    invalidSun.elevation = invalid;
    EXPECT_THROW(classifyWeather(site(), invalidSun), std::invalid_argument);
    bad = site();
    bad.wind.z = invalid;
    EXPECT_THROW(weatherPreset(Kind::gale, bad), std::invalid_argument);
}
} // namespace
