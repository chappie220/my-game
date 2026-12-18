#pragma once

#include "engine/environment/fields.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::env {
// RGB extinction coefficients at sea level (ozone at peak density), in m^-1.
// Keep these and the vertical profiles in sync with lighting/atmosphere.glsl.
inline constexpr D betaRayleigh{5.802e-6, 13.558e-6, 33.1e-6};
inline constexpr D betaMie{4.44e-6};
inline constexpr D betaOzone{.650e-6, 1.881e-6, .085e-6};
inline constexpr double H_R = 8000., H_M = 1200., atmoThickness = 100000.;

// Direct beam only. A tangent viewed from orbit can still cross the shell.
inline D opticalTransmittance(double sunCos, double altitudeM, double planetRadiusM, double turbidity) {
    if (!(std::abs(sunCos) <= 1. && altitudeM >= 0. && planetRadiusM > 0. && turbidity >= 0. &&
          std::isfinite(altitudeM + planetRadiusM + turbidity)))
        throw std::invalid_argument("invalid atmospheric ray");

    const double r = planetRadiusM + altitudeM;
    const double impact = r * std::sqrt((1. - sunCos) * (1. + sunCos));
    if (sunCos < 0. && impact < planetRadiusM)
        return D(0.);
    const double top = planetRadiusM + atmoThickness;
    if (impact >= top || (sunCos >= 0. && r >= top))
        return D(1.);

    // Signed distance along the chord measured from its closest approach.
    // Integrate each half outwards, concentrating samples in denser air.
    const double edge = std::sqrt((top - impact) * (top + impact));
    const double start = std::max(-edge, r * sunCos);
    D columns{};
    const auto integrate = [&](double from, double to) {
        constexpr int count = 64;
        for (int i = 0; i < count; ++i) {
            const double f = (i + .5) / count;
            const double s = std::lerp(from, to, f * f);
            const double h = std::hypot(impact, s) - planetRadiusM;
            const double ozone = std::max(0., 1. - std::abs(h - 25000.) / 15000.);
            columns += D{std::exp(-h / H_R), std::exp(-h / H_M), ozone} * (2. * f * (to - from) / count);
        }
    };
    if (start < 0.)
        integrate(0., -start);
    integrate(std::max(0., start), edge);
    return glm::exp(-(betaRayleigh * columns.x + betaMie * turbidity * columns.y + betaOzone * columns.z));
}
} // namespace omg::env
