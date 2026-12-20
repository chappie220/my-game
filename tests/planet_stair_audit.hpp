#pragma once
#include "engine/physics/interior_motion.hpp"
#include <gtest/gtest.h>
#include <numeric>

namespace omg::city::home::audit {
inline void climb(const Plan &p, std::span<const Box> furniture) {
  std::vector<double> apertures(p.doors.size(), 1.);
  Collision c{p, furniture, apertures, {}};
  for (const auto &stair : p.stairs) {
    const auto x = stair.well.center().x, y = stair.well.lo.y - .43;
    auto turn = std::midpoint(stair.landing, stair.well.hi.y);
    auto z = stair.well.lo.z, high = stair.well.hi.z;
    ASSERT_LE((high - z) / (2 * stair.count), stepHeight);
    Vec start{x + .59, y, z}, at = start;
    ASSERT_TRUE(canStand(c, at)) << at.x << "," << at.y << "," << at.z
                                 << " door " << p.doors.front().hinge.x;
    for (auto to : {Vec{x + .59, turn, (z + high) * .5},
                    Vec{x - .59, turn, (z + high) * .5}, Vec{x - .59, y, high},
                    Vec{x - .59, turn, (z + high) * .5},
                    Vec{x + .59, turn, (z + high) * .5}, start}) {
      at = walk(c, at, city::Point(to - at));
      auto volume = roomAt(p, at);
      ASSERT_TRUE(volume == stair.lower || volume == stair.upper);
      ASSERT_LT(glm::distance(at, to), 1.e-5)
          << "stair " << z << " at " << at.x << "," << at.y << "," << at.z;
    }
  }
}

} // namespace omg::city::home::audit
