#pragma once

#include "engine/environment/world.hpp"

namespace omg::env {
enum class Element { canopy, secondary, shrub, fern, boulder, log, rock };

struct Habitat {
    float elevation, slope, east, north, curvature;
    float temperature, humidity, vegetation, autumn, moisture, proximity;

    // Shared with the training simulator. Slope is sin(inclination); aspect is a unit vector.
    std::array<float, 15> encode() const {
        const bool alpine = elevation > 2900 || temperature < 267;
        const bool littoral = proximity > .5f;
        const bool woodland = vegetation > .18f && moisture + humidity > .33f;
        std::array<float, 15> values{elevation / 2000 - 1, slope * 2 - 1, east, north, curvature,
                                     (temperature - 285) / 20, humidity * 2 - 1, vegetation * 2 - 1,
                                     autumn * 2 - 1, moisture * 2 - 1, proximity * 2 - 1};
        values[alpine ? 11 : littoral ? 12 : woodland ? 13 : 14] = 1;
        return values;
    }
};
struct Specimen {
    Element kind;
    D position, normal;
    float scale, spread, lean, yaw;
    double radius;
    unsigned variant;
    float burial; // metres below the stitched contact, along the model Y axis
    float priority; // lower ranks survive longer in the distant canopy
    float tone;
    bool operator==(const Specimen &) const = default;
};
using Stand = std::vector<Specimen>;
Stand diffusionNature(const planet::Definition &, const planet::Terrain &, planet::Tile patch,
                      const Local &, const Community & = {}, float maxPriority = 1.f,
                      std::span<const planet::Lease> cover = {});
} // namespace omg::env
