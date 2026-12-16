#pragma once
#include "engine/renderer/material.hpp"

namespace omg::env {
// Repeat in both axes. One tile spans 3 m for asphalt and meadow, 2 m for concrete.
const Material &asphalt();
const Material &concrete();
const Material &meadow();
const Material &cladding();
} // namespace omg::env
