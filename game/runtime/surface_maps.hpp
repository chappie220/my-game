#pragma once
#include "engine/renderer/material.hpp"

namespace omg::env {
// Repeat in both axes. One tile spans 3 m for asphalt and meadow, 2 m for concrete.
const Material &asphalt();
const Material &concrete();
const Material &meadow();
const Material &cladding();
// Planet terrain uses eight height-bearing charts in a single 2x4 material atlas.
const Material &planetGround();
} // namespace omg::env
