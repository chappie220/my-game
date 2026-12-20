#pragma once
#include "engine/renderer/material.hpp"
#include <string_view>

namespace omg::vehicles {
// Shared, content-controlled Poly Haven recipes. No file path from a GLB is opened.
const Material &vehicleTrim(std::string_view recipe);
} // namespace omg::vehicles
