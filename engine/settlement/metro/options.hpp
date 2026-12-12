#pragma once

namespace omg::city::metro {
inline constexpr unsigned version = 1;
enum class RuralBasis { Model, Survey, ProtectionAndOrchards };
struct RuralReference {
  RuralBasis basis{};
  unsigned year{};
  double cropland{}, garden{},
      woodland{}; // gross km², zero uses local ecology for woodland
  double paddyShare{}, teaShare{}; // preferences within each viable class
};
struct Options {
  // Zero selects demand-driven area. Explicit requests still require enough
  // land, population and a reachable site. All area inputs are in km².
  double target{}, development{}, jurisdiction{};
  unsigned extraCenters{};
  unsigned generator{version};
  RuralReference rural{};
};
} // namespace omg::city::metro
