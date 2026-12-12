#pragma once
#include "engine/settlement/metro/plan.hpp"
#include <filesystem>
#include <iosfwd>

namespace omg::city::metro {
struct Report {
  std::string_view scenario;
  const Plan &plan;
  double wallMs;
  long peakKiB;
};
void printSummary(std::ostream &, const Report &);
void writeAtlas(const std::filesystem::path &, const Report &);
} // namespace omg::city::metro
