#pragma once
#include "engine/settlement/metro/plan.hpp"
#include <filesystem>
#include <iosfwd>

namespace omg::city::metro {
struct Leg {
  Id id, from, to, corridor;
  std::string_view road;
  double meters;
  bool ramp, transfer;
};
struct Journey {
  Id center{}, departure{}, destination{};
  unsigned region{none};
  double meters{}, seconds{};
  std::vector<Leg> legs;
};
Journey externalRoute(const GlobalPlan &, const Plan &);

struct Report {
  std::string_view scenario;
  const Plan &plan;
  double wallMs;
  long peakKiB;
  Options requested;
  Journey journey;
};
void printSummary(std::ostream &, const Report &);
void writeAtlas(const std::filesystem::path &, const Report &);
} // namespace omg::city::metro
