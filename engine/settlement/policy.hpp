#pragma once
#include "engine/settlement/region.hpp"
#include <map>

namespace omg::city {
enum class Identity {
  Auto,
  Guangxi,
  Nanning,
  Liuzhou,
  Guilin,
  Guangdong,
  Delta,
  Guangzhou,
  Shenzhen,
  Foshan,
  Zhuhai,
  Xiangzhou,
  North
};
std::string_view name(Identity);

struct Preferences {
  // Independent intensities, not shares of the land budget.
  double urban{}, agriculture{}, industry{}, commerce{}, housing{}, green{},
      protection{};
  bool operator==(const Preferences &) const = default;
};
struct AdministrativeLevel {
  Id id{}, parent{};
  Identity identity{};
  planet::Tile tile;
  std::array<glm::dvec3, 4> boundary{}; // corners on the unit sphere
  double weight{}; // fraction contributed by this level before site constraints
  Preferences demand;
};
struct Policy {
  Identity identity{};
  unsigned version{1}, year{2026}; // model vintage, not a census date
  std::string_view source{"OMG procedural planning model"};
  double confidence{}; // heuristic evidence score
  std::array<AdministrativeLevel, 4>
      levels{}; // province through functional zone
  Preferences demand;
  Architecture architecture;
  std::array<double, 3> blockSize{},
      density{}; // small/medium/large; low/mid/high
};
Policy policy(const RegionProfile &, Identity = Identity::Auto);
std::vector<Policy>
policies(std::span<const RegionProfile>,
         const std::map<unsigned, Identity> &overrides = {});
} // namespace omg::city
