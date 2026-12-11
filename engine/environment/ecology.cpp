#include "engine/environment/ecology.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
namespace omg::env {
namespace {
double sat(double x) { return std::clamp(x, 0., 1.); }
double fit(double x, double target, double width) {
    double d = (x - target) / width;
    return std::exp(-d * d);
}
} // namespace
void ecology(Cell &c, Community &b, uint64_t hour) {

    b.dailyK += c.air / 24;
    b.dailySun += c.irradiance / 24;
    b.dailyRain += c.precip;
    if (hour % 24)
        return;
    double t = b.dailyK;
    b.days++;
    const double rate = 1. / std::min(b.days, 365u);
    b.mean += (t - b.mean) * rate;
    b.warm = std::max(t, b.warm - .03);
    b.cold = b.days == 1 ? t : std::min(t, b.cold + .03);
    b.rain += (b.dailyRain - b.rain) * rate;
    auto &season = c.daylight >= 12 ? b.summerRain : b.winterRain;
    season += (b.dailyRain - season) / std::min(90u, b.days);
    b.sun += (b.dailySun - b.sun) / std::min(14u, b.days);
    b.dailySun = b.dailyK = b.dailyRain = 0;
    const double soil = sat(c.moisture / std::max(1., c.capacity));
    const double wet = sat(.45 * soil + .55 * b.rain / 3.);
    const double mean = b.mean - 273.15, cold = b.cold - 273.15;
    b.zone = mean < 0    ? Zone::polar
             : mean < 6  ? Zone::boreal
             : cold < 16 ? Zone::temperate
                         : Zone::tropical;
    if (c.ocean) {
        c.vegetation = 0;
        return;
    }
    const double alpine = sat((c.height - 2300) / 1600), polar = sat((std::abs(c.up.y) - .75) * 4);
    const double trees = (1 - alpine) * sat(1. - c.slope) * (.5 + c.nutrients * .5);
    const double drySummer = sat((b.winterRain - b.summerRain) / 1.5) * sat((1. - b.summerRain) / .6);
    b.weights = {trees * fit(mean, 26, 7) * fit(wet, 1, .35) * sat((cold - 10) / 8),
                 trees * fit(mean, 13, 8) * fit(wet, .75, .3),
                 trees * fit(mean, 3, 8) * fit(wet, .6, .37) * sat((b.warm - b.cold) / 12 + .2),
                 fit(mean, 14, 14) * fit(wet, .4, .24) * .75,
                 fit(mean, 26, 8) * fit(wet, .38, .27),
                 fit(wet, 0, .25) * sat((mean + 8) / 12),
                 fit(mean, -4, 7) * (.4 + polar) * (1 - alpine),
                 alpine * fit(mean, 1, 18),
                 drySummer * fit(mean, 17, 7),
                 sat(c.water / 60) * sat((mean + 2) / 8) * sat(1. - 3 * c.slope),
                 sat((-mean + 1) / 10) * (.3 + polar + sat(c.snow / 150))};
    double sum = std::accumulate(b.weights.begin(), b.weights.end(), 0.);
    for (auto &w : b.weights)
        w /= sum;
    b.dominant = std::ranges::max_element(b.weights) - b.weights.begin();
    const double light = sat(b.sun / 220);
    b.growingLight = light;
    double total = 0;
    for (unsigned i = 0; i < species.size(); ++i) {
        auto &p = b.plants[i];
        const auto &s = species[i];
        p.suitability = fit(t, s.optimum, s.width) * fit(soil, s.water, .42) * sat(soil / (.3 * s.water)) *
                        sat(light / s.light) * sat(c.nutrients / s.richness) *
                        sat((s.altitude - c.height) / 500 + .5) * sat(1. - c.slope) *
                        std::exp(-c.water / 150.);
        const bool freeze = t < 274 || c.daylight < 7;
        p.stress = std::clamp(p.stress + (freeze ? .025 : p.suitability < .05 ? 1. : -2.), 0., 80.);
        if (p.stress >= 55) {
            p.stage = Stage::dead;
            p.biomass = 0;
        } else if (freeze)
            p.stage = Stage::dormant;
        else if (p.suitability < .05) {
            p.stage = Stage::wilting;
            p.biomass *= .971;
        } else {
            p.biomass += s.rate * (p.suitability - p.biomass);
            p.stage = t < 284 && b.warm > t + 4 ? Stage::autumn
                      : p.biomass < .1          ? Stage::seedling
                      : p.biomass > .42         ? Stage::mature
                                                : Stage::vigorous;
        }
        total += p.biomass;
    }
    b.best = std::ranges::max_element(b.plants, {}, &Plant::biomass) - b.plants.begin();
    c.vegetation = 1. - std::exp(-total);
}
} // namespace omg::env
