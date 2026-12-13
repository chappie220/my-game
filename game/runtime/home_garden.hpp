#pragma once

#include "engine/settlement/furnishing.hpp"
#include "engine/settlement/site.hpp"

namespace omg::city::home {
// Site-specific street frontage in the same local frame as the interior.
// Solid obstacles are part of the player collision scene.
Fitout garden(const Plan &, const Building &, const Parcel &, const Grid &,
              double kelvin, double wetness);
} // namespace omg::city::home
