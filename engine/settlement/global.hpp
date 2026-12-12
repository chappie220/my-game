#pragma once
#include "engine/settlement/policy.hpp"
#include "engine/settlement/site.hpp"
#include <map>

namespace omg::city {
enum class Tier { Village, Town, SmallCity, MediumCity, LargeCity, Megacity };
struct Center {
  Id id{};
  unsigned region{};
  Id population{};
  Tier tier{};
};
struct Corridor {
  Id id{};
  unsigned a{}, b{}; // canonical region indices
  Road road{};
  double meters{}, cost{};
  bool bridge{};
};
struct TransportNetwork {
  std::vector<Corridor> corridors;
  unsigned components{}, expanded{}; // components with centers
};
TransportNetwork connectRegions(const planet::Definition &,
                                std::span<const RegionProfile>,
                                std::span<const Center>);
struct LandUse {
  double urban{}, rural{}, farmland{}, transport{}, reserve{}; // m²
};
struct GlobalConfig {
  planet::Definition world;
  unsigned level{4};
  Id population{300000000};
  // Optional regional style references, keyed by canonical tile index.
  std::map<unsigned, Identity> identities{};
};
struct RegionalBlend {
  Blend climate{}, geography{}, agroEcology{}, settlement{}, morphology{},
      culture{}, geological{}, industrial{}, ecological{};
};
struct GlobalPlan {
  GlobalConfig config;
  Id id{}, unallocated{};
  std::shared_ptr<const PlanningClimate> climate;
  std::vector<RegionProfile> regions;
  std::vector<Policy> policies;
  std::vector<Center> centers;
  TransportNetwork transport;
  std::vector<LandUse> land;
  RegionalBlend sample(glm::dvec3 up) const;
  Config local(Id center) const;
};
GlobalPlan planSettlements(const GlobalConfig & = {});
} // namespace omg::city
