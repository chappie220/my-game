#pragma once
#include "engine/geology/geology.hpp"
namespace omg::geology {
enum class Rock { Limestone, Shale, Basalt, Granite, Sandstone };
struct Bed {
  Rock rock;
  double horizon, thickness;
};
Bed strata(const Survey &, V);
} // namespace omg::geology
