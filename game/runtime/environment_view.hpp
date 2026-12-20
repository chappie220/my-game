#pragma once
#include "game/runtime/foliage.hpp"
#include "engine/environment/weather_evolution.hpp"
#include "game/runtime/runtime.hpp"
#include <optional>
#include <map>
namespace omg::env {
class EnvironmentView {
    TaskSystem &jobs_;
    World current_;
    std::optional<WeatherKind> preset_, loggedKind_;
    std::optional<double> initialHour_;
    bool stormToRainbow_, dryingView_;
    std::optional<WeatherEvolution> evolution_;
    double elapsed_{}, pendingSeconds_{};
    Foliage foliage_;
    std::shared_ptr<World> next_;
    std::optional<Task> update_;
    double pending_{}, inFlight_{};
    std::map<planet::Tile, glm::uvec4> corners_;
    void publish();

  public:
    EnvironmentView(TaskSystem &, planet::Definition, const RuntimeConfig &, std::optional<double> restoredHour = {},
                    std::optional<WeatherEvolutionState> restoredWeather = {});
    void roadReserve(std::function<bool(D,double)> test) { foliage_.roadReserve=std::move(test); }
    Outdoor outdoorAt(glm::dvec3 up, double height) const;
    double hour() const { return current_.time()+pending_+inFlight_; }
    void initializeSite(D up);
    void tick(double hours, double seconds);
    std::optional<WeatherEvolutionState> weatherState() const;
    struct Lighting { D sun; WeatherSnapshot weather; WeatherTrend trend; WeatherTransport transport; };
    Lighting light(Frame &, D up, double groundClearance, double urbanDensity, bool ready);
    glm::uvec4 climate(const planet::Terrain &);
    void terrain(Frame &, size_t first, const planet::Terrain &);
    NatureCounts plants(Frame &, const planet::Definition &, std::span<const planet::Lease>, D,
                glm::mat4 planetToScene, std::span<const glm::dvec4> reserves);
    void finish(const RuntimeConfig &);
};
} // namespace omg::env
