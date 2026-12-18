#pragma once
#include "engine/planet/types.hpp"
#include <array>
#include <span>
namespace omg::env {
using D = glm::dvec3;
struct Orbit {
    double rotationHours = 24, yearDays = 365.25, tilt = .4091, flux = 1361;
};
struct Sun {
    D direction{};
    double elevation{}, azimuth{}, daylightHours{}, irradiance{};
};
struct Moon {
    D direction{};
    double phase{}, illumination{}; // cycles from new moon, illuminated fraction
};
enum class Soil { sand, clay, loam, rocky, frozen, organic };
struct Cell {
    planet::Tile tile{};
    D up{}, normal{}, wind{};
    std::array<unsigned, 4> adjacent{};
    double area{}, height{}, rock{}, sand{}, slope{};
    bool ocean{}, closed{};
    // Weather, K, Pa, kg/m2, fractions, m/s, W/m2
    double air = 285, surface = 285, soilK = 285, pressure = 101325, density = 1.2, vapor = 10, cloud{},
           rh = .5, specific{}, vaporPressure{}, irradiance{}, daylight{}, precip{}, evap{};
    // Liquid and snow stores kg/m2. Precip and evap per step.
    double snow{}, water{}, moisture = 60, groundwater = 10, infiltration{}, runoff{};
    Soil soil = Soil::loam;
    double grain{}, porosity{}, permeability{}, capacity = 120, organic = .03, nutrients = .5;
    int receiver = -1;
    unsigned basin{};
    double spill{}, catchment{}, flow{}, sediment{}, weathered{}, deposited{}, erosion{};
    double vegetation = .3;
};
struct Budget {
    double oceanEvap{}, oceanRain{}, discharge{}, sedimentExport{}; // cumulative kg
};
Sun sunlight(const Orbit &, double hours, const Cell &, double horizon = 0);
Moon moonlight(const Orbit &, double hours, const Cell &);
void weather(std::span<Cell>, const Orbit &, double hours, Budget &);
void drainage(std::span<Cell>);
void hydrology(std::span<Cell>, uint64_t hour, Budget &);
} // namespace omg::env
