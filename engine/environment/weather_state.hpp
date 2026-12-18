#pragma once

#include "engine/environment/fields.hpp"
#include <cstdint>
#include <string_view>

namespace omg::env {
enum class WeatherKind : std::uint8_t {
    clear, overcast, lightRain, moderateRain, heavyRain, thunderstorm, rainstorm, extremeRainstorm,
    lightSnow, moderateSnow, heavySnow, blizzard, hail, frost, gale, fog, sandstorm, freezingRain
};
WeatherKind parseWeatherKind(std::string_view);
std::string_view weatherKindName(WeatherKind);

struct WeatherSnapshot {
    WeatherKind kind{};
    double cloudCover{}, cloudThickness{}, darkness{}, cirrusCover{}, convection{}; // fractions, thickness m
    double rainRate{}, snowRate{}, hailRate{}, lightningRate{}; // water equivalent mm/h, flashes/s
    double visibility{}, fogDensity{}, fogHeight{}, dust{}, turbidity{}; // m, 1/m, m, fraction, Mie multiplier
    double wetness{}, snowCover{}, frostCover{}, hailCover{}, glazeCover{}; // surface targets
    D wind{}; // tangent vector, m/s
    double temperature{}, surfaceTemperature{}, humidity{}, pressure{}; // K, K, RH fraction, Pa
    double aurora{}, lightPollution{}; // latitude potential and settlement contribution
};

// Both calls leave the hourly mass and energy budgets untouched.
WeatherSnapshot classifyWeather(const Cell &, const Sun &);
WeatherSnapshot weatherPreset(WeatherKind, const Cell &base);
} // namespace omg::env
