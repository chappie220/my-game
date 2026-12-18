#include "engine/environment/weather_evolution.hpp"
#include <gtest/gtest.h>
#include <limits>

namespace omg::env {
namespace {
WeatherSnapshot preset(WeatherKind kind) {
    Cell cell;
    cell.up = {0., 0., 1.};
    return weatherPreset(kind, cell);
}

TEST(WeatherDynamics, NoTraceCloudInClearSky) {
    auto clear = preset(WeatherKind::clear);
    clear.cloudCover = .02;
    WeatherEvolution model(clear);
    for (int i = 0; i < 100; ++i) {
        const auto &w = model.step(clear, .1, 500.);
        EXPECT_EQ(w.cloudCover, 0.);
        EXPECT_EQ(w.cloudThickness, 0.);
        EXPECT_EQ(w.cirrusCover, 0.);
    }
}

TEST(WeatherDynamics, ContinuousFrontAndRestart) {
    const auto clear = preset(WeatherKind::clear);
    const auto storm = preset(WeatherKind::rainstorm);
    WeatherEvolution model(clear);
    const auto w = model.step(storm, 1. / 60., 80.);
    EXPECT_GT(w.cloudCover, 0.);
    EXPECT_LT(w.cloudCover, .001);
    EXPECT_GT(w.rainRate, 0.);
    EXPECT_LT(w.rainRate, .1);
    EXPECT_GT(w.fogDensity, clear.fogDensity);
    EXPECT_GT(glm::length(w.wind), glm::length(clear.wind));
    EXPECT_EQ(model.state().trend, WeatherTrend::Storming);
    model.step(storm, 180., 80.);
    const auto saved = model.state();
    WeatherEvolution restored(saved);
    EXPECT_GT(saved.current.wetness, .85);
    const auto a = model.step(clear, 3., 500.);
    EXPECT_EQ(model.state().trend, WeatherTrend::Clearing);
    restored.step(clear, 0., 500.);
    for (int i = 0; i < 3; ++i) restored.step(clear, 1., 500.);
    const auto &b = restored.state().current;
    EXPECT_EQ(a.wetness, b.wetness);
    EXPECT_EQ(a.rainRate, b.rainRate);
    EXPECT_EQ(a.cloudCover, b.cloudCover);
    EXPECT_GT(a.cloudCover, .7);
    EXPECT_EQ(model.step(clear, 300., 500.).cloudCover, 0.);
    EXPECT_EQ(model.state().current.kind, WeatherKind::clear);
}

TEST(WeatherDynamics, EvaporationDependsOnSunWindAndTemperature) {
    const auto wet = [](double solar, double wind, double temperature) {
        auto w = preset(WeatherKind::clear);
        w.wetness = 1.;
        w.wind = {wind, 0., 0.};
        w.temperature = w.surfaceTemperature = temperature;
        WeatherEvolution model(w);
        return model.step(w, 30., solar).wetness;
    };
    const double base = wet(0., 1., 285.);
    EXPECT_LT(base, 1.);
    EXPECT_GT(base, wet(900., 1., 285.));
    EXPECT_GT(base, wet(0., 20., 285.));
    EXPECT_GT(base, wet(0., 1., 305.));
}

TEST(WeatherDynamics, SnowFrostGlazeAndHailFeedTheFilm) {
    for (auto store : {&WeatherSnapshot::snowCover, &WeatherSnapshot::frostCover,
                       &WeatherSnapshot::glazeCover, &WeatherSnapshot::hailCover}) {
        auto warm = preset(WeatherKind::clear);
        warm.*store = .75;
        WeatherEvolution model(warm);
        const auto &w = model.step(warm, 5., 0.);
        EXPECT_GT(w.wetness, 0.);
        EXPECT_LT(w.*store, .75);
        EXPECT_GT(w.*store, 0.);
    }
    const auto freezing = preset(WeatherKind::freezingRain);
    auto clean = freezing;
    clean.glazeCover = 0.;
    WeatherEvolution model(clean);
    EXPECT_GT(model.step(freezing, 60., 0.).glazeCover, 0.);
}

TEST(WeatherDynamics, StormArrivalDoesNotReplayPastFlashes) {
    const auto clear = preset(WeatherKind::clear);
    const auto storm = preset(WeatherKind::thunderstorm);
    WeatherEvolution model(clear);
    model.step(clear, 3600., 0.);
    for (int i = 0; i < 600; ++i) model.step(storm, 1./60., 0.);
    EXPECT_GT(model.state().transport.cycles, 0.);
    EXPECT_LT(model.state().transport.cycles, storm.lightningRate * 10.);
    EXPECT_LT(glm::length(model.state().transport.windTravel - clear.wind * 3600.), 150.);
}

TEST(WeatherDynamics, InvalidStepIsAnError) {
    auto w = preset(WeatherKind::clear);
    WeatherEvolution model(w);
    EXPECT_THROW(model.step(w, -1., 0.), std::invalid_argument);
    EXPECT_THROW(model.step(w, std::numeric_limits<double>::quiet_NaN(), 0.), std::invalid_argument);
    EXPECT_THROW(model.step(w, 1., -1.), std::invalid_argument);
}
} // namespace
} // namespace omg::env
