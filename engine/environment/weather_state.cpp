#include "engine/environment/weather_state.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::env {
namespace {
using enum WeatherKind;
constexpr double ice = 273.15;
struct Profile {
    std::string_view name;
    double airC, skinC, humidity, seaHpa, speed, cloud, precip;
    double depth, cirrusRatio, convection; // representative cloud column for this synoptic regime
};
// Precipitation is hourly water equivalent, including for snow and hail.
constexpr Profile profiles[] = {
    {"clear",             23,   26,   .41, 1021,  2.5, .00,  0.,     0, .00, .00},
    {"overcast",          17,   17,   .82, 1011,  4.0, .97,  0., 2400, .46, .00},
    {"light-rain",        18,   18,   .87, 1009,  4.5, .51,  1., 3350, .73, .14},
    {"moderate-rain",     16,   16,   .90, 1006,  6.0, .84,  5., 3600, .61, .18},
    {"heavy-rain",        16,   16,   .94, 1002,  9.0, .96, 13., 4200, .60, .30},
    {"thunderstorm",      24,   28,   .89,  997, 15.0, .89, 18., 5800, .83, .96},
    {"rainstorm",         19,   19,   .96,  993, 14.0, .99, 32., 4800, .66, .56},
    {"extreme-rainstorm", 20,   20,   .99,  981, 21.0, 1.0, 74., 5500, .78, .88},
    {"light-snow",        -3,   -4,   .86, 1014,  3.0, .74,   .3, 2100, .49, .00},
    {"moderate-snow",     -4,   -5,   .91, 1008,  5.0, .86,   .9, 2700, .49, .00},
    {"heavy-snow",        -5,   -6,   .94, 1001,  8.0, .98,  2.5, 3400, .51, .08},
    {"blizzard",          -9,  -10,   .92,  987, 22.0, 1.0,  4., 3700, .56, .12},
    {"hail",              16,   22,   .86,  995, 17.0, .94, 24., 5800, .85, 1.0},
    {"frost",             -2,   -5,   .87, 1028,   .7, .00,  0., 1500, .35, .00},
    {"gale",              13,   14,   .57,  996, 23.0, .43,  0., 2050, .72, .06},
    {"fog",                8,    8,  1.00, 1019,   .8, .00,  0., 1600, .27, .00},
    {"sandstorm",         32,   40,   .13, 1002, 21.0, .00,  0., 1800, .20, .00},
    {"freezing-rain",     -1.5, -3,   .97, 1003,  6.0, .94,  3., 3100, .55, .00}
};
static_assert(std::size(profiles) == static_cast<unsigned>(freezingRain) + 1);

const Profile &profile(WeatherKind kind) { return profiles[static_cast<unsigned>(kind)]; }

void validateSite(const Cell &c) {
    if (!(std::abs(glm::dot(c.up, c.up) - 1.) < 1.e-6 && std::abs(c.height) <= 20000. &&
          glm::length(c.wind) < 1000.))
        throw std::invalid_argument("invalid weather site");
}

WeatherKind regime(const Cell &c, const Sun &sun) {
    const double speed = glm::length(c.wind);
    if (c.precip > 0.) {
        // A shallow warm layer over frozen pavement is the one-column
        // proxy for liquid reaching a subfreezing surface.
        if (c.air >= ice && c.air <= ice + 3. && c.surface < ice)
            return freezingRain;
        if (c.air < ice) {
            if (c.precip < .5) return lightSnow;
            if (c.precip < 1.5) return moderateSnow;
            return speed >= 15. ? blizzard : heavySnow;
        }
        const double instability = c.surface - c.air;
        if (c.air >= 286. && c.air <= 302. && instability >= 5. && speed >= 12. && c.precip >= 8.)
            return hail;
        if (c.air >= 288. && instability >= 3. && c.precip >= 5.)
            return thunderstorm;
        if (c.precip < 2.5) return lightRain;
        if (c.precip < 7.5) return moderateRain;
        if (c.precip < 20.) return heavyRain;
        return c.precip < 50. ? rainstorm : extremeRainstorm;
    }
    if (!c.ocean && c.sand > .42 && speed >= 13. && c.rh < .35 && c.air > ice)
        return sandstorm;
    if (speed >= 17.) return gale;
    if (!c.ocean && speed < 4. && c.surface < ice && sun.elevation < .1) {
        const double t = c.air - ice, skin = c.surface - ice;
        const double liquid = 17.67 * t / (t + 243.5);
        const double solid = 22.46 * skin / (skin + 272.62);
        if (c.rh * std::exp(liquid) >= std::exp(solid)) return frost;
    }
    if (speed < 4. && c.rh >= .93) return fog;
    // There is no separate broken-cloud CLI name. Retain measured cloud
    // fraction in this dry sky class, even for scattered cloud.
    return c.cloud < .03 ? clear : overcast;
}

WeatherSnapshot derive(WeatherKind kind, const Cell &c) {
    const auto &p = profile(kind);
    WeatherSnapshot w;
    w.kind = kind;
    w.temperature = c.air;
    w.surfaceTemperature = c.surface;
    w.humidity = c.rh;
    w.pressure = c.pressure;
    w.wind = c.wind;
    w.cloudCover = c.cloud;
    if (c.cloud >= .03) {
        w.cloudThickness = p.depth;
        w.cirrusCover = p.cirrusRatio * c.cloud;
        w.convection = p.convection;
        w.darkness = 1. - std::exp(-.00021 * p.depth * c.cloud - .025 * c.precip);
    }

    if (kind == lightSnow || kind == moderateSnow || kind == heavySnow || kind == blizzard)
        w.snowRate = c.precip;
    else {
        if (kind == hail) w.hailRate = .55 * c.precip;
        w.rainRate = c.precip - w.hailRate;
    }
    if (w.convection > .75)
        w.lightningRate = .02 + .1 * w.convection * (1. - std::exp(-c.precip / 18.));
    w.wetness = std::min(1., .15 * c.water + .6 * w.rainRate);
    w.snowCover = std::min(1., c.snow / 30. + .5 * w.snowRate);
    w.hailCover = std::min(1., .055 * w.hailRate);
    if (kind == frost) w.frostCover = c.rh;
    if (kind == freezingRain) w.glazeCover = std::min(1., w.rainRate * .3);

    const double speed = glm::length(c.wind);
    if (kind == sandstorm) w.dust = std::min(1., (speed - 8.) / 13.);
    w.turbidity = 1. + 1.8 * glm::smoothstep(.45, 1., c.rh) + 15. * w.dust;
    // Add extinction from hydrometeors and suspended particles, then
    // invert the two-percent contrast threshold for meteorological range.
    w.fogDensity = 3.912 / 100000. * w.turbidity + .00024 * std::pow(w.rainRate, .75) +
                   .002 * w.snowRate + .00013 * w.hailRate + .029 * w.dust;
    if (kind == blizzard) w.fogDensity += .00072 * speed;
    if (kind == fog) w.fogDensity += .008 + .013 * glm::smoothstep(.93, 1., c.rh);
    w.visibility = 3.912 / w.fogDensity;
    w.fogHeight = kind == fog ? 72. : kind == sandstorm ? 750. : 1200.;
    w.aurora = glm::smoothstep(.80, .93, std::abs(c.up.y));
    return w;
}
} // namespace

WeatherKind parseWeatherKind(std::string_view name) {
    for (unsigned i = 0; i < std::size(profiles); ++i)
        if (profiles[i].name == name) return static_cast<WeatherKind>(i);
    throw std::invalid_argument("unknown weather kind");
}

std::string_view weatherKindName(WeatherKind kind) { return profile(kind).name; }

WeatherSnapshot classifyWeather(const Cell &c, const Sun &sun) {
    validateSite(c);
    if (!(c.air >= 150. && c.air <= 365. && c.surface >= 150. && c.surface <= 365. &&
          c.rh >= 0. && c.rh <= 1. && c.cloud >= 0. && c.cloud <= 1. && c.sand >= 0. && c.sand <= 1. &&
          c.pressure > 0. && c.pressure <= 2.e6 && c.precip >= 0. && c.snow >= 0. && c.water >= 0. &&
          std::isfinite(c.precip + c.water + c.snow) && std::abs(sun.elevation) <= std::numbers::pi / 2.))
        throw std::invalid_argument("invalid weather observation");
    return derive(regime(c, sun), c);
}

WeatherSnapshot weatherPreset(WeatherKind kind, const Cell &base) {
    validateSite(base);
    const auto &p = profile(kind);
    Cell c;
    c.up = base.up;
    c.air = ice + p.airC;
    c.surface = ice + p.skinC;
    c.rh = p.humidity;
    c.cloud = p.cloud;
    c.precip = p.precip;
    c.pressure = 100. * p.seaHpa * std::exp(-9.81 * base.height / (287. * (c.air + .003 * base.height)));
    // Preserve prevailing headings. Calm cells use zonal wind, with a
    // fixed reference meridian at the poles.
    D tangent = base.wind - c.up * glm::dot(base.wind, c.up);
    if (glm::length(tangent) < 1.e-9) {
        const D axis = std::abs(c.up.y) < .999999 ? D{0., 1., 0.} : D{1., 0., 0.};
        tangent = glm::cross(axis, c.up);
    }
    c.wind = glm::normalize(tangent) * p.speed;
    return derive(kind, c);
}
} // namespace omg::env
