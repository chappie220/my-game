#include "engine/environment/weather_evolution.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::env {
namespace {
constexpr double ice = 273.15;
using W = WeatherSnapshot;

W normalizedSky(W w) {
    // The classifier also labels trace cloud (<3%) clear.
    if (w.kind == WeatherKind::clear)
        w.cloudCover = w.cloudThickness = w.cirrusCover = w.darkness = w.convection = 0.;
    return w;
}

WeatherTrend tendency(const W &a, const W &b) {
    using enum WeatherTrend;
    const double change = (b.rainRate + b.hailRate + b.snowRate) - (a.rainRate + a.hailRate + a.snowRate);
    if (b.surfaceTemperature < ice && a.surfaceTemperature > b.surfaceTemperature + .25)
        return Freezing;
    if (change > .25) return Storming;
    if (change < -.05 || b.cloudCover < a.cloudCover - .01 || b.fogDensity < .8 * a.fogDensity ||
        (a.wetness > b.wetness && b.rainRate == 0.))
        return Clearing;
    if (b.cloudCover > a.cloudCover + .01 || b.fogDensity > 1.25 * a.fogDensity) return Clouding;
    if (b.surfaceTemperature > a.surfaceTemperature + .25) return Warming;
    return Steady;
}

void relax(W &w, const W &target, double dt) {
    const auto smooth = [&](double seconds, std::initializer_list<double W::*> fields) {
        const double fraction = -std::expm1(-dt / seconds);
        for (auto field : fields) {
            double &v = w.*field;
            v = std::lerp(v, target.*field, fraction);
            // End a vanishing source below measurable resolution. Particle
            // selection depends on exactly zero when a phase disappears.
            if (target.*field == 0. && v < 1.e-6) v = 0.;
        }
    };
    smooth(18., {&W::cloudCover, &W::cloudThickness, &W::cirrusCover, &W::darkness, &W::convection});
    smooth(6., {&W::rainRate, &W::snowRate, &W::hailRate, &W::lightningRate});
    smooth(12., {&W::fogDensity, &W::fogHeight, &W::dust, &W::turbidity});
    smooth(24., {&W::temperature, &W::surfaceTemperature, &W::humidity, &W::pressure});
    w.visibility = 3.912 / w.fogDensity;
    w.wind += (target.wind - w.wind) * (-std::expm1(-dt / 8.));
    w.aurora = target.aurora;
    w.lightPollution = target.lightPollution;
    if (target.kind != WeatherKind::clear) {
        w.kind = target.kind;
    } else if (w.cloudCover < .001 && w.rainRate + w.hailRate + w.snowRate == 0.) {
        w.kind = WeatherKind::clear;
        w = normalizedSky(w);
    }
}

// Subgrid exposure model, independent of the hourly water budget. Capacities
// are mm water equivalent. Excess film drains into the pavement/runoff.
void surface(W &w, double dt, double solar) {
    constexpr double film = .05, snow = 1., frost = .05, hail = .6, glaze = .2;
    const double hours = dt / 3600.;
    const double frozen = .8 * glm::smoothstep(0., 2., ice - w.surfaceTemperature);
    w.glazeCover = std::min(1., w.glazeCover + frozen * w.rainRate * hours / glaze);
    w.snowCover = std::min(1., w.snowCover + w.snowRate * hours / snow);
    w.hailCover = std::min(1., w.hailCover + w.hailRate * hours / hail);
    if (w.kind == WeatherKind::frost && w.surfaceTemperature < ice)
        w.frostCover = std::min(1., w.frostCover + w.humidity * dt / 240.);

    // Sensible heat and absorbed shortwave flux, W/m². Share melt
    // energy among all exposed solid stores (latent heat 334 kJ/kg).
    const double above = std::max(0., w.surfaceTemperature - ice);
    const double mass = snow*w.snowCover + frost*w.frostCover + hail*w.hailCover + glaze*w.glazeCover;
    const double energy = std::max(0., 24. * (w.surfaceTemperature - ice) + .35 * solar);
    const double melt = std::min(mass, dt * energy / 334000.);
    if (mass > 0.) {
        const double remaining = 1. - melt / mass;
        w.snowCover *= remaining;
        w.frostCover *= remaining;
        w.hailCover *= remaining;
        w.glazeCover *= remaining;
    }
    const double air = (1. - w.humidity) * (1. + .28 * glm::length(w.wind)) * (20. + 8. * above);
    const double evaporation = dt * (.55 * solar + air) / 2450000.;
    const double rain = .05 * (1. - frozen) * w.rainRate * hours;
    w.wetness = std::clamp(w.wetness + (rain + melt - evaporation) / film, 0., 1.);
}
} // namespace

std::string_view weatherTrendName(WeatherTrend trend) {
    constexpr std::string_view names[]{"STEADY", "CLEARING", "CLOUDING", "STORMING", "FREEZING", "WARMING"};
    return names[static_cast<unsigned>(trend)];
}

WeatherEvolution::WeatherEvolution(W initial) : state_{normalizedSky(initial), normalizedSky(initial)} {}

const WeatherSnapshot &WeatherEvolution::step(const W &target, double dtSeconds, double solarIrradiance) {
    if (!(dtSeconds >= 0. && dtSeconds <= 86400. && solarIrradiance >= 0. && std::isfinite(solarIrradiance)))
        throw std::invalid_argument("invalid weather time or irradiance");
    if (dtSeconds == 0.) return state_.current;
    state_.target = normalizedSky(target);
    state_.elapsedSeconds += dtSeconds;
    // Bound integration error during fast-forward and demo seek.
    while (dtSeconds > 0.) {
        const double dt = std::min(dtSeconds, 1.);
        const auto wind = state_.current.wind;
        const double rate = state_.current.lightningRate;
        relax(state_.current, state_.target, dt);
        state_.transport.cycles += .5 * (rate + state_.current.lightningRate) * dt;
        state_.transport.windTravel += .5 * (wind + state_.current.wind) * dt;
        surface(state_.current, dt, solarIrradiance);
        dtSeconds -= dt;
    }
    state_.trend = tendency(state_.current, state_.target);
    return state_.current;
}
} // namespace omg::env
