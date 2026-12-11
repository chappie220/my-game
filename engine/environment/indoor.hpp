#pragma once

#include <cstddef>
#include <span>

namespace omg::env {
// Outdoor forcing held constant over one simulation interval.
struct Outdoor {
    double kelvin{293.15}, pressure{101325}, humidity{.5}, solar{}; // K, Pa, fraction, W/m²
    double oxygenDry{.2095}, co2Dry{.00042}, tracerDensity{};       // dry mole fractions, mg/m³
};

struct Room {
    double volume{}, kelvin{};
    double o2{}, co2{}, vapor{}, inert{}, condensate{};       // mol
    double tracer{};                                          // mg
    double leakage{}, window{}, ventilation{};                // outdoor exchange, m³/s
    double conductance{}, glazing{}, equipment{}, capacity{}; // W/K, m² effective, W, J/K added
    double emission{}, filter{};                              // tracer mg/s, equivalent clean m³/s
    unsigned occupants{};

    [[nodiscard]] double moles() const { return o2 + co2 + vapor + inert; }
    [[nodiscard]] double pressure() const;
    [[nodiscard]] double humidity() const;
    [[nodiscard]] double oxygen() const { return o2 / moles(); }
    [[nodiscard]] double co2Ppm() const { return 1.e6 * co2 / moles(); }
    [[nodiscard]] double energy() const; // J, model sensible + latent
    bool operator==(const Room &) const = default;
};

struct Door {
    std::size_t a{}, b{};
    double flow{}; // m³/s in each direction, zero when shut
};

Room room(double volume, Outdoor initial = {});
// The caller owns zone order and simulated time. Failure leaves the whole network unchanged.
void indoorStep(std::span<Room> rooms, std::span<const Door> doors, Outdoor outside, double seconds);
} // namespace omg::env
