#pragma once
#include "engine/settlement/global.hpp"
#include <stdexcept>

namespace omg::city {
struct Study {
  std::string_view key;
  unsigned region;
  Identity identity{};
  Id population{300000000};
  GlobalConfig config() const {
    GlobalConfig c;
    c.population = population;
    if (identity != Identity::Auto)
      c.identities.emplace(region, identity);
    return c;
  }
};
// The coordinates select sites in the procedural world, never real maps.
inline constexpr std::array studies{
    Study{"gx-valley", 161, Identity::Guangxi, 1800000},
    Study{"gx-mixed", 377, Identity::Nanning},
    Study{"gx-hills", 375, Identity::Guilin, 4000000},
    Study{"delta", 76, Identity::Delta},
    Study{"manufacturing", 1181, Identity::Foshan},
    Study{"fringe", 1380, Identity::Guangdong, 40000000},
    Study{"north", 1326, Identity::North, 40000000},
    Study{"xiangzhou", 1515, Identity::Xiangzhou, 4000000000},
    Study{"pass", 1483, Identity::Auto},
    Study{"crossing", 832, Identity::Auto},
    Study{"oasis", 382, Identity::Auto, 4000000},
    Study{"tropical", 393, Identity::Auto},
    Study{"polar", 904, Identity::Auto},
    Study{"world", 1394, Identity::Auto}};
Config localStudy(const Study &, GlobalPlan &);
inline const Study &study(std::string_view key) {
  for (const auto &s : studies)
    if (s.key == key)
      return s;
  throw std::invalid_argument("unknown study area");
}
} // namespace omg::city
