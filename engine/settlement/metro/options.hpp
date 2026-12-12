#pragma once

namespace omg::city::metro {
inline constexpr unsigned version = 1;
struct Options {
  // Zero selects demand-driven area. Explicit requests still require enough
  // land, population and a reachable site. All area inputs are in km².
  double target{}, development{}, jurisdiction{};
  unsigned extraCenters{};
  unsigned generator{version};
};
} // namespace omg::city::metro
