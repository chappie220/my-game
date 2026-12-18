#include "engine/environment/fields.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::env {
namespace {
constexpr double pi = std::numbers::pi;
constexpr double dt = 3600., g = 9.81, gas = 287., sigma = 5.67e-8;
double fraction(double x) { return std::clamp(x, 0., 1.); }
double squared(double x) { return x * x; }
double saturation(double kelvin) {
    // Bolton liquid-water fit in Pa.
    double t = kelvin - 273.15;
    return 611.2 * std::exp(17.67 * t / (t + 243.5));
}
D star(const Orbit &orbit, double h) {
    if (!(orbit.rotationHours >= 1 && orbit.rotationHours <= 1e5 && orbit.yearDays >= 1 &&
          orbit.yearDays <= 1e6 && std::abs(orbit.tilt) <= pi / 2 && orbit.flux >= 0 &&
          orbit.flux <= 3000 && std::isfinite(h)))
        throw std::invalid_argument("invalid orbit");
    double declinationSin =
        std::sin(orbit.tilt) *
        std::sin(2 * pi * std::remainder(h, 24 * orbit.yearDays) / (24 * orbit.yearDays));
    double r = std::sqrt(std::max(0., 1. - squared(declinationSin)));
    double angle = 2 * pi * std::remainder(h, orbit.rotationHours) / orbit.rotationHours;
    return {r * std::cos(angle), declinationSin, r * std::sin(angle)};
}
bool validSite(const Cell &c) {
    return std::abs(glm::dot(c.up, c.up) - 1.) < 1.e-6 &&
           std::abs(glm::dot(c.normal, c.normal) - 1.) < 1.e-6 && std::abs(c.height) <= 20000 &&
           c.cloud >= 0 && c.cloud <= 1;
}
Sun insolation(const Orbit &o, D sun, const Cell &c, double horizon) {
    double up = std::clamp(glm::dot(c.up, sun), -1., 1.);
    double elevation = std::asin(up);
    D east = glm::cross(D{0, 1, 0}, c.up);
    east = glm::length(east) < 1e-12 ? D{0, 0, -1} : glm::normalize(east);
    double azimuth = std::atan2(glm::dot(sun, east), glm::dot(sun, glm::cross(c.up, east)));
    double amplitude = std::sqrt(std::max(0., (1. - squared(c.up.y)) * (1. - squared(sun.y))));
    double cosine = std::clamp(-c.up.y * sun.y / std::max(1e-12, amplitude), -1., 1.);
    double transmission = std::exp(-.16 * std::exp(-c.height / 8400.) / std::max(.05, up));
    double flux = elevation > std::max(0., horizon)
                      ? o.flux * std::max(0., glm::dot(c.normal, sun)) * transmission * (1. - .65 * c.cloud)
                      : 0.;
    return {sun, elevation, azimuth, o.rotationHours * std::acos(cosine) / pi, flux};
}
struct Step {
    double length, seaPressure, horizon{}, heat{}, vapor{}, lift{};
    D wind{};
};
} // namespace
Sun sunlight(const Orbit &o, double hours, const Cell &c, double horizon) {
    if (!validSite(c) || !std::isfinite(horizon))
        throw std::invalid_argument("invalid solar site");
    return insolation(o, star(o, hours), c, horizon);
}
Moon moonlight(const Orbit &o, double hours, const Cell &c) {
    if (!validSite(c))
        throw std::invalid_argument("invalid lunar site");
    const D sun = star(o, hours);
    constexpr double synodicHours = 29.530588 * 24.;
    constexpr double inclination = 5.145 * pi / 180.;
    constexpr double epoch = .24;
    const double cycles = epoch + std::remainder(hours, synodicHours) / synodicHours;
    const double phase = cycles - std::floor(cycles);

    // Circular orbit with descending node at the equinox. Convert ecliptic
    // longitude to the same rotating equatorial frame as star().
    const double year = 24. * o.yearDays;
    const double longitude = 2. * pi * std::remainder(hours, year) / year;
    const double lunar = longitude + 2. * pi * phase;
    const double ra = std::atan2(std::cos(o.tilt) * std::sin(longitude), std::cos(longitude));
    const double spin = ra + 2. * pi * std::remainder(hours, o.rotationHours) / o.rotationHours;
    const double x = std::cos(lunar), z = -std::cos(o.tilt - inclination) * std::sin(lunar);
    const D direction{x * std::cos(spin) - z * std::sin(spin), std::sin(o.tilt - inclination) * std::sin(lunar),
                      x * std::sin(spin) + z * std::cos(spin)};
    return {direction, phase, fraction(.5 * (1. - glm::dot(direction, sun)))};
}
void weather(std::span<Cell> cells, const Orbit &o, double hours, Budget &budget) {
    const D sun = star(o, hours);
    std::vector<Step> s;
    s.reserve(cells.size());
    for (const auto &c : cells) {
        if (!validSite(c) ||
            !(c.area >= 1 && c.area < 1.e20 && std::isfinite(c.area) && c.air >= 150 && c.air <= 365 &&
              c.surface >= 150 && c.surface <= 365 && c.soilK >= 150 && c.soilK <= 365 && c.vapor >= 0 &&
              c.moisture >= 0 && c.water >= 0 && c.snow >= 0 && c.capacity > 0 && c.vapor <= 1e6 &&
              c.vegetation >= 0 && c.vegetation <= 1 &&
              std::isfinite(c.vapor + c.moisture + c.water + c.snow + c.capacity + c.vegetation + c.sand +
                            c.slope) &&
              glm::length(c.wind) < 1e3))
            throw std::invalid_argument("invalid weather state");
        for (auto n : c.adjacent)
            if (n >= cells.size() ||
                (n != s.size() && (std::ranges::count(c.adjacent, n) != 1 ||
                                   std::ranges::count(cells[n].adjacent, s.size()) != 1)))
                throw std::invalid_argument("invalid weather neighbor");
        s.push_back({std::sqrt(c.area), 101325. - 27. * (c.air + .006 * c.height - 288.)});
    }
    for (size_t i = 0; i < cells.size(); ++i) {
        auto &a = cells[i];
        auto &x = s[i];
        D zonal = glm::cross(D{0, 1, 0}, a.up);
        double y = a.up.y;
        // Trade winds and midlatitude westerlies, taper to zero at the poles.
        D wind = zonal * (-5. + 15. * squared(std::sin(pi * y))) -
                 glm::cross(a.up, zonal) * (3. * std::sin(2 * pi * y));
        for (auto j : a.adjacent) {
            const auto &b = cells[j];
            D tangent = b.up - a.up * glm::dot(a.up, b.up);
            if (glm::length(tangent) < 1e-12)
                continue;
            tangent = glm::normalize(tangent);
            double distance = std::max(1., .5 * (x.length + s[j].length));
            wind += tangent * (.00085 * (x.seaPressure - s[j].seaPressure) * std::min(4., 1.e6 / distance));
            double rise = b.height - a.height;
            x.horizon =
                std::max(x.horizon, std::atan2(rise, distance) * std::max(0., glm::dot(tangent, sun)));
            x.lift += std::max(0., -rise) * std::max(0., -glm::dot(a.wind, tangent)) * dt / distance;
            x.heat += .0024 * (b.air - a.air + .006 * rise);
            wind -= tangent * (.5 * fraction(rise / 2500.) * std::max(0., glm::dot(wind, tangent)));
        }
        double drag = 1. + .5 * a.vegetation + fraction(2 * a.slope);
        x.wind = .75 * a.wind + .25 * wind / std::max(1., drag);
        x.wind -= a.up * glm::dot(x.wind, a.up);
        x.wind *= std::min(1., 25. / std::max(.01, glm::length(x.wind)));
    }
    // Each edge is visited once. Limit each outgoing share to 20% of
    // the donor column, even for an unusually small or distorted cell.
    for (size_t i = 0; i < cells.size(); ++i) {
        for (auto j : cells[i].adjacent) {
            if (j <= i)
                continue;
            D delta = cells[j].up - cells[i].up;
            double speed =
                glm::dot(.5 * (s[i].wind + s[j].wind), delta) / std::max(1e-12, glm::length(delta));
            const auto &donor = cells[speed >= 0 ? i : j];
            double mass = donor.vapor * std::clamp(speed * dt * std::min(s[i].length, s[j].length),
                                                   -.2 * donor.area, .2 * donor.area);
            // Unresolved lateral mixing, limited to 0.6% of the smaller column area.
            mass += .006 * std::min(cells[i].area, cells[j].area) * (cells[i].vapor - cells[j].vapor);
            s[i].vapor -= mass / cells[i].area;
            s[j].vapor += mass / cells[j].area;
        }
    }
    for (size_t i = 0; i < cells.size(); ++i) {
        auto &a = cells[i];
        const auto &x = s[i];
        auto light = insolation(o, sun, a, x.horizon);
        a.irradiance = light.irradiance;
        a.daylight = light.daylightHours;
        a.wind = x.wind;
        double speed = glm::length(a.wind);
        double wet = fraction(a.moisture / a.capacity);
        double source = (a.ocean || a.water > 0.) ? 1. : wet * (.4 + .6 * a.vegetation);
        a.vapor += x.vapor;
        double deficit = std::max(0., saturation(a.surface) - a.vapor * g / (.3 * .622));
        a.evap = std::min(.6, source * (.000027 + .000008 * speed) * deficit);
        if (a.ocean)
            budget.oceanEvap += a.evap * a.area;
        else {
            a.evap = std::min(a.evap, a.water + a.moisture);
            double pond = std::min(a.evap, a.water);
            a.water -= pond;
            a.moisture = std::max(0., a.moisture - (a.evap - pond));
        }
        a.vapor += a.evap;
        double albedo =
            std::lerp(a.ocean ? .07 : .21 + .12 * a.sand - .07 * a.vegetation, .74, fraction(a.snow / 20.));
        double sensible = (9. + speed) * (a.surface - a.air);
        double soilFlux = 4. * (a.surface - a.soilK);
        double longwave =
            sigma * (squared(squared(a.surface)) - (.81 + .13 * a.cloud) * squared(squared(a.air)));
        double capacity = a.ocean ? 2.e7 : 8.e5 + 9.e5 * wet;
        double seaT = a.air + .006 * a.height;
        double cooling = 209. + 2.1 * (seaT - 288.) + 6. * std::max(0., seaT - 299.) - 15. * a.cloud;
        double atmosphere = longwave + sensible + .14 * o.flux * std::max(0., glm::dot(a.up, sun)) -
                            cooling + 2.7 * (288. - seaT);
        a.surface = std::clamp(a.surface + dt *
                                               (a.irradiance * (1. - albedo) - longwave - sensible -
                                                soilFlux - 2.45e6 * a.evap / dt) /
                                               capacity,
                               150., 365.);
        a.soilK = std::clamp(a.soilK + dt * soilFlux / 4.e6, 150., 365.);
        a.air = std::clamp(a.air + x.heat + dt * atmosphere / 4.e6, 150., 365.);
        a.pressure = x.seaPressure * std::exp(-g * a.height / (gas * (a.air + .003 * a.height)));
        double column = .30 * a.pressure / g;
        double sat = std::min(.45 * a.pressure, saturation(a.air));
        double convection = fraction((a.air - 288.) / 12.) * fraction((a.surface - a.air) / 6.);
        double threshold = sat * (.95 - .25 * fraction(x.lift / 300.) - .48 * convection);
        a.precip = std::max(0., a.vapor - column * .622 * threshold / (a.pressure - .378 * threshold));
        a.vapor -= a.precip;
        // Condensation returns the latent heat removed by evaporation.
        a.air = std::clamp(a.air + 2.45e6 * a.precip / 4.e6, 150., 365.);
        a.pressure = x.seaPressure * std::exp(-g * a.height / (gas * (a.air + .003 * a.height)));
        column = .30 * a.pressure / g;
        a.specific = a.vapor / column;
        a.vaporPressure = a.pressure * a.specific / (.622 + .378 * a.specific);
        a.rh = fraction(a.vaporPressure / saturation(a.air));
        a.cloud = .75 * a.cloud + .25 * fraction((a.rh - .55) * 2. + a.precip);
        a.density = a.pressure / (gas * a.air * (1. + .608 * a.specific));
    }
}
} // namespace omg::env
