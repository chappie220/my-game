#include "engine/environment/indoor.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace omg::env {
namespace {
constexpr double R = 8.314462618, airCapacity = 1200., latent = 44000.;
double saturation(double t) {
    const double c = t - 273.15;
    return 611.2 * std::exp(17.67 * c / (c + 243.5));
}
double thermalMass(const Room &r) { return airCapacity * r.volume + r.capacity; }
double saturationMoles(const Room &r) { return saturation(r.kelvin) * r.volume / (R * r.kelvin); }
double exchange(const Room &r) { return r.leakage + r.window + r.ventilation; }
void require(bool ok) {
    if (!ok)
        throw std::invalid_argument("invalid indoor state or step budget");
}
void validate(const Room &r) {
    require(r.volume >= .01 && r.volume <= 1.e9 && r.kelvin >= 120 && r.kelvin <= 420 && r.moles() > 0 &&
            r.occupants <= 1000000);
    for (const double x :
         {r.o2, r.co2, r.vapor, r.inert, r.condensate, r.tracer, r.leakage, r.window, r.ventilation,
          r.conductance, r.glazing, r.equipment, r.capacity, r.emission, r.filter})
        require(x >= 0 && x <= 1.e18);
}
struct Flux {
    double o2{}, co2{}, vapor{}, inert{}, tracer{}, heat{};
    void add(const Room &here, const Room &there, double flow) {
        const double in = flow / there.volume, out = flow / here.volume;
        o2 += there.o2 * in - here.o2 * out;
        co2 += there.co2 * in - here.co2 * out;
        vapor += there.vapor * in - here.vapor * out;
        inert += there.inert * in - here.inert * out;
        tracer += there.tracer * in - here.tracer * out;
        heat += airCapacity * flow * (there.kelvin - here.kelvin);
    }
};
// Find saturated vapor on the constant-energy line if there is liquid.
// Positive transfer condenses, negative transfer evaporates.
void phaseChange(Room &r) {
    const auto excess = r.vapor - saturationMoles(r);
    if (excess <= 0 && r.condensate == 0)
        return;
    const double gain = latent / thermalMass(r);
    double lo = std::max(-r.condensate, (120. - r.kelvin) / gain);
    double hi = std::min(r.vapor, (420. - r.kelvin) / gain);
    auto residual = [&](double q) {
        const double t = r.kelvin + q * gain;
        return r.vapor - q - saturation(t) * r.volume / (R * t);
    };
    require(residual(hi) <= 0);
    if (residual(lo) <= 0) {
        require(lo == -r.condensate);
        hi = lo;
    } else {
        for (int i = 0; i < 48; ++i) {
            const auto mid = (lo + hi) * .5;
            if (residual(mid) > 0)
                lo = mid;
            else
                hi = mid;
        }
    }
    r.vapor -= hi;
    r.condensate += hi;
    r.kelvin += gain * hi;
}
} // namespace

double Room::pressure() const { return moles() * R * kelvin / volume; }
double Room::humidity() const { return vapor / saturationMoles(*this); }
double Room::energy() const { return thermalMass(*this) * kelvin + latent * vapor; }

Room room(double volume, Outdoor initial) {
    require(initial.kelvin >= 120 && initial.kelvin <= 420 && initial.pressure > 0 &&
            initial.pressure <= 2.e6 && initial.humidity >= 0 && initial.humidity <= 1 &&
            initial.oxygenDry >= 0 && initial.co2Dry >= 0 && initial.oxygenDry + initial.co2Dry <= 1 &&
            initial.solar >= 0 && initial.solar <= 1.e5);
    const auto vaporPressure = initial.humidity * saturation(initial.kelvin);
    require(vaporPressure < initial.pressure);
    const auto scale = volume / (R * initial.kelvin);
    const auto dry = (initial.pressure - vaporPressure) * scale;
    Room r{};
    r.volume = volume;
    r.kelvin = initial.kelvin;
    r.vapor = vaporPressure * scale;
    r.o2 = dry * initial.oxygenDry;
    r.co2 = dry * initial.co2Dry;
    r.inert = dry * (1. - (initial.oxygenDry + initial.co2Dry));
    r.tracer = volume * initial.tracerDensity;
    validate(r);
    return r;
}

void indoorStep(std::span<Room> rooms, std::span<const Door> doors, Outdoor outside, double seconds) {
    require(seconds >= 0 && seconds <= 86400);
    const auto ambient = room(1., outside);
    std::vector<Room> work(rooms.begin(), rooms.end());
    std::vector<double> flows;
    flows.reserve(work.size());
    for (const auto &r : work) {
        validate(r);
        flows.push_back(exchange(r));
    }
    for (const auto &d : doors) {
        require(d.a < work.size() && d.b < work.size() && d.a != d.b && d.flow >= 0);
        flows[d.a] += d.flow;
        flows[d.b] += d.flow;
    }
    double frequency = 1. / 60.;
    for (std::size_t i = 0; i < work.size(); ++i) {
        const auto &r = work[i];
        frequency = std::max({frequency, 8 * (flows[i] + r.filter) / r.volume,
                              8 * (airCapacity * flows[i] + r.conductance) / thermalMass(r)});
    }
    const double count = std::ceil(seconds * frequency);
    require(count <= 100000);
    if (count == 0)
        return;
    const auto dt = seconds / count;
    std::vector<Flux> flux(work.size());
    for (unsigned step = 0; step < static_cast<unsigned>(count); ++step) {
        std::fill(flux.begin(), flux.end(), Flux{});
        for (const auto &d : doors) {
            flux[d.a].add(work[d.a], work[d.b], d.flow);
            flux[d.b].add(work[d.b], work[d.a], d.flow);
        }
        for (std::size_t i = 0; i < work.size(); ++i) {
            auto &r = work[i];
            auto &f = flux[i];
            f.add(r, ambient, exchange(r));
            f.tracer += r.emission - r.filter * r.tracer / r.volume;
            f.heat += r.conductance * (outside.kelvin - r.kelvin) + r.equipment + r.glazing * outside.solar;
            const auto available = r.o2 + dt * f.o2;
            const auto personSeconds = std::min(dt * r.occupants, available / .000225);
            r.o2 = std::max(0., available - .000225 * personSeconds);
            r.co2 += dt * f.co2 + .00019 * personSeconds;
            r.vapor += dt * f.vapor + .00062 * personSeconds;
            r.inert += dt * f.inert;
            r.tracer += dt * f.tracer;
            r.kelvin += (dt * f.heat + 75. * personSeconds) / thermalMass(r);
            validate(r);
            phaseChange(r);
            validate(r);
        }
    }
    std::copy(work.begin(), work.end(), rooms.begin());
}
} // namespace omg::env
