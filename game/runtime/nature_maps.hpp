#pragma once
#include "engine/renderer/material.hpp"
#include <filesystem>

namespace omg::env {
// Raw RGBA8, increasing V along PNG rows. Data sheets bypass gamma conversion.
Material readNatureMaps(const std::filesystem::path &directory, unsigned side, bool cutout);
Material planetMaterial(const char *recipe, unsigned side, bool cutout = false);
} // namespace omg::env
