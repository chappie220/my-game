#include "engine/environment/diffusion_nature.hpp"
#include "tools/flow_train.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace {
using namespace omg::env;
using Point = glm::vec2;
float sat(float x) { return std::clamp(x, 0.f, 1.f); }
Point polar(float r, float a) { return r * Point(std::cos(a), std::sin(a)); }

omg::train::Example make(std::mt19937 &rng) {
    auto u = [&]() { return std::generate_canonical<float, 24>(rng); };
    auto signedUnit = [&]() { return 2 * u() - 1; };
    constexpr float pi = std::numbers::pi_v<float>;
    const float elevation = u() < .14f ? u() * 35 : 4700 * std::pow(u(), 2.f);
    const float slope = std::pow(u(), 2.3f);
    const Point aspect = polar(1, pi * signedUnit());
    const float temperature = 301 - .006f * elevation - 35 * std::pow(u(), 3.f) + signedUnit() * 5;
    const float humidity = .1f + .9f * u(), moisture = sat(.55f * humidity + .42f * signedUnit());
    const float vegetation = u() < .45f ? .3f : u();
    const float proximity = std::exp(-elevation / 22);
    Habitat h{elevation, slope, aspect.x, aspect.y, signedUnit(), temperature, humidity,
              vegetation, u(), moisture, proximity};
    auto cond = h.encode();
    omg::train::Example example{{cond.begin(), cond.end()}, {}};
    const float water = sat(.5f * moisture + .5f * humidity + .1f * h.curvature + .16f * proximity);
    const float soil = sat(1.24f - 1.7f * slope - .7f * proximity);
    const float growing = sat((temperature - 261) / 16) * sat((3370 - elevation) / 650);
    const float niche = growing * soil * sat(.45f + 2 * vegetation) * sat(.28f + 2.1f * water);
    // Three independent seed shadows, each with a potential overstory and a talus source.
    for (int grove = 0; grove < 3; ++grove) {
        const float angle = 2 * pi * grove / 3 + signedUnit() * .55f;
        const Point root = polar(.18f + .10f * u(), angle);
        const Point young = root + polar(.095f + .05f * u(), angle + 1.5f + signedUnit());
        const Point debris = root + .096f * aspect + polar(.065f, pi * signedUnit());
        const float competition = std::exp(-glm::distance(root, young) * 9.f);
        float canopy = .19f, secondary = .08f, litter = .25f * u(), humus = 0;
        // Annual competition for light, recruitment, senescence and decomposition.
        for (int year = 0; year < 18; ++year) {
            canopy += .22f * (niche * (1 - competition * secondary) - canopy);
            secondary += .13f * (niche * (1 - 1.5f * competition * canopy) - secondary);
            if (year > 7 && u() < .12f * canopy) {
                litter += .65f * canopy;
                canopy *= .75f;
            }
            const float decay = litter * (.035f + .095f * water);
            litter -= decay;
            humus = .92f * humus + decay;
        }
        const bool forest = canopy > .34f;
        for (unsigned slot = 0; slot < 8; ++slot) {
            Element kind;
            Point p;
            float vitality;
            if (slot == 7 || (!forest && (slot < 2 || slot == 6))) {
                p = debris + polar(.11f * u(), pi * signedUnit());
                kind = water > .29f && growing > .3f && proximity < .5f && slope < .6f
                           ? Element::boulder : Element::rock;
                vitality = slot == 7 ? .89f : sat(.48f + .82f * slope + .4f * proximity);
            } else if (slot < 2) {
                p = slot == 0 ? root : young;
                kind = slot == 0 ? Element::canopy : Element::secondary;
                vitality = slot == 0 ? canopy : 1.23f * secondary;
            } else if (slot == 6) {
                kind = Element::log;
                p = root + polar(.12f, angle - 1.6f + .7f * signedUnit());
                vitality = sat(.76f * canopy + litter);
            } else {
                const bool shadeTolerant = slot < 4;
                p = root + polar((shadeTolerant ? .045f : .095f) + .04f * u(), pi * signedUnit());
                const float shade = canopy * std::exp(-6 * glm::distance(root, p))
                                  + secondary * std::exp(-8 * glm::distance(young, p));
                const float light = std::exp(-1.6f * shade);
                kind = shadeTolerant ? Element::shrub : Element::fern;
                vitality = sat(growing * soil * (water + .46f + humus) *
                               (shadeTolerant ? 1.32f - .6f * light : .39f + light));
            }
            const float maturity = sat(.19f + .68f * vitality + .15f * signedUnit());
            auto &out = example.target;
            for (unsigned c = 0; c < 7; ++c)
                out.push_back(c == unsigned(kind) ? 1.7f : -.28f);
            out.insert(out.end(), {4 * p.x, 4 * p.y, 2 * maturity - 1,
                                   .5f * signedUnit() + maturity - .5f, .55f * signedUnit() + .35f * slope,
                                   signedUnit(), u() < sat(1.46f * vitality) ? 1.f : -1.f});
        }
    }
    return example;
}
} // namespace

int main() { return omg::train::run("nature", 24, 7, make); }
