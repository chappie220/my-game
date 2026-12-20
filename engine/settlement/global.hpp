#pragma once
#include "engine/settlement/agronomy.hpp"
#include "engine/settlement/generation_queue.hpp"
#include "engine/settlement/land.hpp"
#include "engine/settlement/progress.hpp"
#include "engine/settlement/site.hpp"
#include "engine/settlement/survey.hpp"
#include <map>

namespace omg::city {
enum class Tier { Village, Town, SmallCity, MediumCity, LargeCity, Megacity };
struct Center {
  Id id{};
  unsigned region{};
  Id population{};
  Tier tier{};
};
enum class SettlementType {
  Megacity,
  LargeCity,
  MediumCity,
  SmallCity,
  Town,
  SmallTown,
  Village,
  Hamlet,
  Farmstead
};
enum class Function { Residential, Industrial, Port, Resource, Agricultural };
struct Place {
  Id id{}, parent{};
  unsigned region{};
  glm::dvec3 up{};
  SettlementType type{};
  Function role{};
  Id residents{}, jobs{},
      homes{};     // disjoint residents, employment and dwelling proxies
  double radius{}; // reserved service footprint in meters
  Id capacity{};
};
struct PlanningTimes {
  double climate{}, classification{}, population{}, placement{}, land{},
      routing{}, structures{}, agronomy{}, scan{}, candidates{};
};
struct Corridor {
  Id id{};
  unsigned a{}, b{}; // canonical region indices
  Road road{};
  double meters{}, cost{};
  bool bridge{};
  unsigned bridges{}, tunnels{};
};
struct ContinentalNetwork;
struct TransportNetwork {
  // Adjacent-region reservations used before the settlement hierarchy exists.
  std::vector<Corridor> corridors;
  unsigned components{}, expanded{}; // components with centers
  // Published atomically with the Planet plan after the placement barrier.
  std::shared_ptr<const ContinentalNetwork> highways;
};
TransportNetwork connectRegions(const planet::Definition &,
                                std::span<const RegionProfile>,
                                std::span<const Center>,
                                std::span<const LandUse> = {},
                                GenerationQueue *queue = nullptr);
struct GlobalConfig {
  planet::Definition world;
  unsigned level{4};
  Id population{300000000};
  // Optional regional style references, keyed by canonical tile index.
  std::map<unsigned, Identity> identities{};
  // Optional metropolitan catchments, debited before rank-size allocation.
  // Their villages and satellite towns are accounted for by the metro plan.
  std::map<unsigned, Id> regionalPopulation{};
};
struct RegionalBlend {
  Architecture architecture;
  Preferences demand;
  Blend climate{}, geography{}, agroEcology{}, settlement{}, morphology{},
      culture{}, geological{}, industrial{}, ecological{};
};
struct GlobalPlan {
  GlobalConfig config;
  Id id{}, unallocated{};
  std::shared_ptr<const PlanningClimate> climate;
  std::vector<RegionProfile> regions;
  std::vector<Policy> policies;
  std::vector<Agronomy> agriculture;
  std::vector<Center> centers; // aggregate catchment totals
  std::vector<Place> places;   // non-overlapping local populations
  std::vector<LandSurvey> survey;
  std::vector<RegionProgress> progress;
  std::vector<std::string> reason; // per region, empty when inhabited
  PlanningTimes ms;
  unsigned peakActive{};
  Config landscape(unsigned region) const;
  Farming allocation(unsigned region, bool independent) const;
  TransportNetwork transport;
  std::vector<LandUse> land;
  RegionalBlend sample(glm::dvec3 up) const;
  Config local(Id center) const;
};
Id planId(const GlobalConfig &);
void populate(GlobalPlan &, GenerationQueue &);
GlobalPlan planSettlements(const GlobalConfig & = {}, const Scheduling & = {});
// The full transport graph is surveyed after population, including satellites.
void planHighways(GlobalPlan &, unsigned workers = 4);
} // namespace omg::city
