#pragma once

#include "engine/environment/weather_state.hpp"

namespace omg::env {
enum class WeatherTrend : std::uint8_t { Steady, Clearing, Clouding, Storming, Freezing, Warming };
std::string_view weatherTrendName(WeatherTrend);

// Integrals of the changing flash frequency and advective velocity.
struct WeatherTransport {
    double cycles{};
    D windTravel{};
};

// The five surface fields in current are stores, not instant coverage targets.
// elapsedSeconds tracks the local physical timeline across save/resume.
struct WeatherEvolutionState {
    WeatherSnapshot current, target;
    WeatherTrend trend{};
    double elapsedSeconds{};
    WeatherTransport transport{};
};

class WeatherEvolution {
    WeatherEvolutionState state_;

public:
    explicit WeatherEvolution(WeatherSnapshot initial);
    explicit WeatherEvolution(WeatherEvolutionState restored) : state_(restored) {}
    const WeatherEvolutionState &state() const { return state_; }
    const WeatherSnapshot &step(const WeatherSnapshot &target, double dtSeconds, double solarIrradiance);
};
} // namespace omg::env
