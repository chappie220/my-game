#pragma once
#include "engine/settlement/global.hpp"
#include <filesystem>
#include <optional>

namespace omg::city {
// Publish a new immutable strategic plan recipe. Never replace an existing
// destination. Apply local CITY1 journals separately after replay.
void saveRecipe(const std::filesystem::path &, const GlobalPlan &);
// An explicit macro override must match the recipe; without one the recipe
// resolves the world, including legacy procedural worlds with no macro block.
GlobalPlan replay(const std::filesystem::path &,
                  std::optional<planet::MacroOptions> expectedMacro = std::nullopt);
} // namespace omg::city
