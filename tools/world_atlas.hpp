#pragma once
#include <filesystem>

namespace omg::city {
struct GlobalPlan;
// Export the current plan without instantiating local buildings or fields.
// The destination must be absent or empty.
void worldAtlas(const GlobalPlan &, const std::filesystem::path &directory);
} // namespace omg::city
