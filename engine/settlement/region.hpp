#pragma once
#include "engine/environment/fields.hpp"
#include "engine/settlement/model.hpp"
#include <string_view>

namespace omg::env {
class World;
}
namespace omg::city {
inline constexpr unsigned regionalVersion = 3;
inline constexpr unsigned regionalAddressVersion = 1;
enum class Crop {
  Wheat,
  Rice,
  Maize,
  Barley,
  Sugarcane,
  Fruit,
  Vegetables,
  Tea,
  Forage,
  Timber,
  Count
};
using Scores = std::array<double, unsigned(Crop::Count)>;
enum class Practice {
  Paddy,
  Irrigated,
  Dryland,
  Orchard,
  Tea,
  Plantation,
  Greenhouse,
  Pasture,
  Ranch,
  Forestry,
  Fallow
};
using Blend = std::array<double, 4>;
enum class Geology { Bedrock, Sediment, Sand, Glacial };
enum class Cover { Ocean, Ice, Wetland, Forest, Grass, Bare };
struct Features {
  double latitude{}, longitude{}, elevation{}, slope{}, curvature{};
  Geology geology{};
  glm::dvec3 wind{};
  unsigned watershed{};
  double accessibility{}, geologicalRisk{}, summerRain{}, winterRain{},
      evaporation{}, depth{}, drainage{};
  double temperature{}, precipitation{}, humidity{}, seasonality{};
  int receiver{-1};
  double flow{}, river{}, water{}, moisture{};
  env::Soil soil{};
  double nutrients{}, vegetation{};
  Cover cover{};
  double resources{}, protection{}, flood{}, coast{}, area{}, macroSuitability{-1.}; // m²
};
struct Farming {
  double share{},
      water{}; // fraction of rural fringe, normalized available water
  Blend crops{};
  Scores suitability{};
  double supply{}; // L per day in the current survey
  bool independent{};
  double rain{};
};
struct RegionProfile {
  Id id{};
  Id worldKey{};
  unsigned version{regionalVersion};
  planet::Tile tile;
  glm::dvec3 up{};
  std::array<unsigned, 4> adjacent{};
  Features features;
  bool blended{};
  Blend climate{}, geography{}, agroEcology{}, settlement{}, morphology{},
      culture{}, geological{}, industrial{}, ecological{};
  // Additive contributions to suitability before clamping and exclusions.
  std::array<double, 6> terms{};
  std::string_view excluded{};
  double suitability{}, agriculture{}, density{}; // [0,1], [0,1], residents/ha
  Id capacity{};
  Blend roads{},
      crops{}; // trunk/arterial/collector/local, crop scores in Crop order
  Architecture architecture;
  double waterPerCapita{}, powerPerCapita{},
      drainage{}; // L/day, W, design mm/h
};
// Shared immutable 48-hour baseline. Streaming a district never advances it.
struct PlanningClimate {
  const planet::Definition definition;
  const unsigned level;
  const std::shared_ptr<const env::World> snapshot;
  PlanningClimate(const planet::Definition &, unsigned);
};
std::vector<RegionProfile> classifyRegions(const PlanningClimate &);
// Canonical (face,y,x) order. Receiver and adjacency refer to this order.
std::vector<RegionProfile> classifyRegions(const planet::Definition &,
                                           unsigned level);
} // namespace omg::city
