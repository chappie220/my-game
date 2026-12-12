#pragma once
#include "engine/settlement/global.hpp"
#include <filesystem>

namespace omg::city {
// Publish a new immutable strategic plan recipe. Never replace an existing
// destination. Apply local CITY1 journals separately after replay.
void saveRecipe(const std::filesystem::path &, const GlobalPlan &);
GlobalPlan replay(const std::filesystem::path &);
} // namespace omg::city
