#pragma once

#include "engine/environment/weather_evolution.hpp"
#include "engine/renderer/frame.hpp"
#include "game/settlement/walkable_plan.hpp"
#include "game/vehicles/vehicles.hpp"
#include <optional>
#include <span>

namespace omg::city { struct Snapshot; }

namespace omg::settlement::walkable {
enum class Particle { None, Rain, Snow, Hail, Sand };

struct LightningFlash {
    std::uint32_t id;
    float distance, pan; // metres from the listener, right-positive
};

struct WeatherBatch {
    Particle particle{};
    unsigned count{};
    float opacity{}, exposure{}; // streak exposure in seconds
    bool lightning{};
};
WeatherBatch weatherBatch(const env::WeatherSnapshot &);

// Rigid street chart in metres, Z up. The survey has already been graded
// and had the buildings replaced by district parcels removed.
class WeatherFx {
public:
    void setShelters(const Plan &, const city::Snapshot &, const glm::mat4 &surveyToStreet);
    // The double pulse of a strike shares a single acoustic event ID.
    std::optional<LightningFlash> append(Frame &, const env::WeatherSnapshot &, float seconds,
                                         std::span<const vehicles::Vehicle> cars = {},
                                         env::WeatherTransport transport = {}) const;

private:
    struct Shelter {
        glm::vec2 center, half;
        glm::mat2 toLocal;
        float roof;
    };
    std::vector<Shelter> shelters_;
    glm::vec3 west_{};
};
} // namespace omg::settlement::walkable
