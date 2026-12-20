#include "game/runtime/environment_view.hpp"
#include "engine/environment/atmosphere.hpp"
#include "engine/environment/weather_state.hpp"
#include "game/runtime/surface_maps.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <glm/packing.hpp>
#include <iostream>
namespace omg::env {
namespace {
// The background aerosol column is already in opticalTransmittance.
// Dense droplets or windblown dust add a shallow near-ground layer.
double directVisibility(const WeatherSnapshot &w, double cosine, double clearance, double radius) {
    if (w.kind != WeatherKind::fog && w.kind != WeatherKind::sandstorm)
        return 1.;
    const double path = w.fogHeight / std::sqrt(cosine * cosine + 2. * w.fogHeight / radius);
    return std::exp(-w.fogDensity * path * std::exp(-clearance / w.fogHeight));
}
}
EnvironmentView::EnvironmentView(TaskSystem &jobs, planet::Definition d, const RuntimeConfig &c, std::optional<double> restoredHour,
                                 std::optional<WeatherEvolutionState> restoredWeather)
    : jobs_(jobs), current_(d), preset_(c.weather), initialHour_(c.planetSolarHour),
      stormToRainbow_(c.stormToRainbow), dryingView_(c.xiangzhouView == "transition-drying") {
    if (restoredWeather && !preset_) {
        evolution_.emplace(*restoredWeather);
        elapsed_ = restoredWeather->elapsedSeconds;
    }
    if (restoredHour)
        current_.tick(*restoredHour, 1.);
    else if (!c.environmentLog.empty() && std::filesystem::exists(c.environmentLog))
        current_ = World::restore(c.environmentLog, d);
    else
        current_.advance(c.weatherHours);
}
void EnvironmentView::initializeSite(D up) {
    if (!initialHour_)
        return;
    const double solarHour = *initialHour_;
    initialHour_.reset();
    // In sunlight(), the subsolar longitude grows along +Z from +X.
    // Advance to the requested time at this longitude, preserving the
    // current simulation and all hourly weather budgets across midnight.
    const double period = current_.orbit().rotationHours;
    const double noon = std::atan2(up.z, up.x) / (2. * std::numbers::pi);
    const double target = period * (noon + (solarHour - 12.) / 24.);
    const double delta = std::fmod(target - std::fmod(current_.time(), period), period);
    current_.tick(delta < 0. ? period + delta : delta, 1.);
    std::clog << "[Atmosphere] local_hour=" << solarHour << " world_hour=" << current_.time() << '\n';
    corners_.clear();
}
Outdoor EnvironmentView::outdoorAt(glm::dvec3 up, double height) const {
    if (preset_ || (stormToRainbow_ && evolution_)) {
        auto site = current_.grid()[current_.index(up)];
        site.up = site.normal = up;
        site.height = height;
        const auto weather = preset_ ? weatherPreset(*preset_, site) : evolution_->state().current;
        site.cloud = weather.cloudCover;
        const auto sun = sunlight(current_.orbit(), hour(), site);
        const double beam = directVisibility(weather, glm::dot(up,sun.direction), 0., current_.radius());
        return {weather.temperature, weather.pressure, weather.humidity, sun.irradiance * beam};
    }
    const auto local = current_.local(up, height);
    return {local.temperature, local.pressure, local.humidity, local.irradiance};
}
void EnvironmentView::publish() {
    update_->get();
    update_.reset();
    inFlight_ = 0;
    current_ = std::move(*next_);
    next_.reset();
    corners_.clear();
}
std::optional<WeatherEvolutionState> EnvironmentView::weatherState() const {
    if (evolution_) return evolution_->state();
    return std::nullopt;
}

void EnvironmentView::tick(double hours, double seconds) {
    pendingSeconds_ += seconds;
    pending_ += hours;
    if (update_ && update_->state() == TaskState::completed)
        publish();
    if (update_ && update_->state() == TaskState::failed)
        update_->get();
    if (update_ || !current_.stepDue(pending_))
        return;
    double batch = std::min(24., pending_);
    next_ = std::make_shared<World>(current_);
    update_ = jobs_.submit([w = next_, batch] { w->tick(batch, 1.); });
    pending_ -= batch;
    inFlight_ = batch;
}
EnvironmentView::Lighting EnvironmentView::light(Frame &f, D up, double groundClearance,
                                                  double urbanDensity, bool ready) {
    const double time = hour();
    const auto &cell = current_.grid()[current_.index(up)];
    const auto sun = sunlight(current_.orbit(), time, cell);
    const auto moon = moonlight(current_.orbit(), time, cell);
    auto weather = preset_ ? weatherPreset(*preset_, cell) : classifyWeather(cell, sun);
    WeatherTrend trend = WeatherTrend::Steady;
    // Loading can draw intermediate orbital views before the district is
    // available. Start the surface history at the first playable site.
    if (ready) {
        if (preset_) {
            elapsed_ += pendingSeconds_;
            evolution_.emplace(WeatherEvolutionState{weather, weather, trend, elapsed_,
                {elapsed_ * weather.lightningRate, elapsed_ * weather.wind}});
        } else {
            if (!evolution_) {
                evolution_.emplace(stormToRainbow_ ? weatherPreset(WeatherKind::thunderstorm, cell) : weather);
                if (dryingView_) pendingSeconds_ += 201.;
            }
            if (stormToRainbow_) {
                auto site = cell;
                site.up = site.normal = up;
                const auto stage = [&](WeatherKind kind, double duration) {
                    const auto target = weatherPreset(kind, site);
                    site.cloud = evolution_->state().current.cloudCover;
                    evolution_->step(target, duration, sunlight(current_.orbit(), time, site).irradiance);
                    pendingSeconds_ -= duration;
                };
                // Integrate exactly across the storm, sunshower and clearing
                // boundaries, including a single-frame headless seek.
                for (auto [until, kind] : {std::pair{8., WeatherKind::thunderstorm},
                                          std::pair{200., WeatherKind::lightRain}}) {
                    const double left = until - evolution_->state().elapsedSeconds;
                    if (left > 0. && pendingSeconds_ > 0.) stage(kind, std::min(left, pendingSeconds_));
                }
                if (pendingSeconds_ > 0.) stage(WeatherKind::clear, pendingSeconds_);
            } else {
                evolution_->step(weather, pendingSeconds_, sun.irradiance);
            }
            weather = evolution_->state().current;
            trend = evolution_->state().trend;
            elapsed_ = evolution_->state().elapsedSeconds;
        }
        pendingSeconds_ = 0.;
    } else if (evolution_ && !preset_) {
        weather = evolution_->state().current;
        trend = evolution_->state().trend;
    }
    const double seconds = elapsed_;
    weather.lightPollution = urbanDensity;
    const double cosine = std::clamp(glm::dot(up, sun.direction), -1., 1.);
    const float day = glm::smoothstep(-.135f, .35f, float(cosine));
    const float moonUp = glm::smoothstep(0.f, .25f, float(glm::dot(up, moon.direction)));
    const float moonLight = moonUp * float(moon.illumination);
    const float atmosphere = 1.f - glm::smoothstep(5000.f, float(atmoThickness), f.altitude);
    const float cover = float(weather.cloudCover);
    const float dark = float(weather.darkness);

    // Linear horizon irradiance for outdoor materials and local visibility.
    const auto night = glm::vec3(.005f,.009f,.021f) * (1.f + 1.65f * moonLight)
                     + glm::vec3(.025f,.014f,.007f) * float(urbanDensity);
    const auto haze = glm::mix(glm::vec3(.53f,.73f,1.03f), glm::vec3(.64f,.70f,.79f), cover)
                    * (1.f - .56f * dark);
    const auto mist = glm::mix(haze, glm::vec3(.72f,.76f,.81f),
                              glm::smoothstep(.003f,.024f,float(weather.fogDensity)));
    const float storm = glm::smoothstep(.51f,.81f,dark) * glm::smoothstep(2.f,14.f,float(weather.rainRate));
    const auto air = glm::mix(mist * glm::mix(glm::vec3(1.f),glm::vec3(.36f,.42f,.54f),storm), glm::vec3(.87f,.40f,.125f), float(weather.dust));
    const auto twilight = glm::vec3(.25f,.085f,.03f)
                        * (1.f - glm::smoothstep(.0f,.22f,std::abs(float(cosine))));
    f.clear = glm::mix(night, air, day) + twilight;
    f.sky = {glm::vec3(up), cover};
    // Orbit rays can intersect a polar oval far from the camera latitude.
    f.fog = {f.clear, glm::mix(1.f, float(weather.aurora), atmosphere)};
    f.light.color = glm::vec3(opticalTransmittance(cosine, f.altitude, current_.radius(), weather.turbidity));
    f.light.intensity = 5.4f * (1.f - .18f * atmosphere * dark)
                      * float(directVisibility(weather, cosine, groundClearance, current_.radius()));

    // Each pair occupies the low 16 bits of an exactly representable integer.
    const auto pair = [](double low, double high) {
        return float(glm::packUnorm4x8(glm::vec4(low,high,0.,0.)));
    };
    auto &a = f.atmosphere;
    a.moonDirection = {glm::vec3(moon.direction), float(moon.illumination)};
    a.cloudParams = {float(weather.cloudThickness), dark, float(weather.cirrusCover), float(weather.convection)};
    a.windPlanet = {glm::vec3(weather.wind - up * glm::dot(weather.wind,up)), float(current_.radius())};
    a.weatherSurface = {pair(weather.wetness,weather.snowCover), pair(std::max(weather.frostCover, .56*weather.snowCover),weather.hailCover),
                        pair(weather.dust,weather.lightPollution), float(groundClearance)};
    const double twilightDemand = 1. - glm::smoothstep(-.075, .16, cosine);
    const double lowVisibility = 1. - glm::smoothstep(1100., 2600., weather.visibility);
    const double overcast = glm::smoothstep(.87, .97, weather.cloudCover)
                          * glm::smoothstep(.24, .37, weather.darkness);
    a.weatherMotion = {float(seconds), float(weather.rainRate), float(weather.glazeCover),
                       float(std::max({twilightDemand, lowVisibility, overcast}))};
    const auto transport = evolution_ ? evolution_->state().transport : WeatherTransport{};
    float flash = 0.f;
    if (weather.kind == WeatherKind::thunderstorm && weather.lightningRate > 0.) {
        const double age = std::fmod(transport.cycles, 1.) / weather.lightningRate;
        flash = float(std::exp(-18.*age) + .58*std::exp(-36.*std::abs(age-.17)));
        f.fog += glm::vec4(.15f,.19f,.31f,0.f)*flash;
    }
    a.fogLightning = {float(weather.fogDensity), float(weather.fogHeight), flash, float(weather.turbidity)};
    // One world hour per real second at default speed. Use the same epoch
    // for celestial rotation and wind animation on both sides of a landing.
    a.starBasis = {0.f, 1.f, 0.f, float(time)};
    if (!initialHour_ && loggedKind_ != weather.kind) {
        std::clog << "[Atmosphere] weather=" << weatherKindName(weather.kind)
                  << " cloud=" << cover << " cirrus=" << weather.cirrusCover
                  << " wetness=" << weather.wetness << " rain_mm_h=" << weather.rainRate
                  << " visibility_m=" << weather.visibility << " sun_cos=" << cosine
                  << " moon_illumination=" << moon.illumination << " hour=" << time << '\n';
        loggedKind_ = weather.kind;
    }
    return {sun.direction,weather,trend,transport};
}
glm::uvec4 EnvironmentView::climate(const planet::Terrain &t) {
    auto [it, inserted] = corners_.try_emplace(t.patch.tile);
    if (inserted) {
        for (unsigned j = 0; j < 4; ++j) {
            auto p = t.collision[((j >> 1) * (planet::cells + 1) + (j & 1)) * planet::cells];
            auto x = current_.local(p, glm::length(p) - current_.radius());
            it->second[j] = glm::packUnorm4x8(glm::vec4(x.wet, x.snow, x.vegetation, x.autumn));
        }
    }
    return it->second;
}
void EnvironmentView::terrain(Frame &f, size_t first, const planet::Terrain &t) {
    if (first == f.draws.size())
        return;
    const auto field=climate(t);
    for (auto i = first; i < f.draws.size(); ++i) {
        auto &d = f.draws[i];
        d.climate = field;
        if (t.patch.tile.level>=15)
            d.material = planetGround();
        d.material.ao =
            .06f + .94f * glm::smoothstep(-.15f, .22f,
                                          float(glm::dot(glm::normalize(t.origin), D(f.light.direction))));
    }
}
NatureCounts EnvironmentView::plants(Frame &f, const planet::Definition &d, std::span<const planet::Lease> cover,
                             D eye, glm::mat4 planetToScene, std::span<const glm::dvec4> reserves) {
    if (corners_.size() > 2048)
        corners_.clear();
    auto first = f.draws.size();
    const auto counts = foliage_.draw(f, current_, d, cover, eye, jobs_, planetToScene, reserves);
    const auto up = glm::mat3(planetToScene) * glm::vec3(glm::normalize(eye));
    float day = glm::smoothstep(-.15f, .22f, glm::dot(up, f.light.direction));
    for (auto i = first; i < f.draws.size(); ++i)
        f.draws[i].material.ao = .06f + .94f * day;
    return counts;
}
void EnvironmentView::finish(const RuntimeConfig &c) {
    if (update_)
        publish();
    current_.tick(pending_, 1.);
    pending_ = 0.;
    if (!c.environmentLog.empty())
        current_.save(c.environmentLog);
    std::clog << "[Environment] hour=" << current_.time() << " cells=" << current_.grid().size()
              << " residual_kg=" << current_.residual() << '\n';
}
} // namespace omg::env
