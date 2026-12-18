#pragma once
#include "engine/geology/strata.hpp"
#include <map>
namespace omg::geology {
enum class Resource {
  Iron,
  Copper,
  Bauxite,
  Coal,
  Oil,
  Gas,
  Gold,
  Silver,
  Lithium,
  Nickel,
  RareEarth,
  Limestone,
  Quartz,
  Clay,
  Salt,
  Phosphate,
  Uranium
};
inline constexpr std::array names{
    "Iron ore",    "Copper ore", "Bauxite", "Coal",    "Crude oil",
    "Natural gas", "Gold",       "Silver",  "Lithium", "Nickel",
    "Rare earth",  "Limestone",  "Quartz",  "Clay",    "Salt",
    "Phosphate",   "Uranium"};
enum class Status { Virgin, Working, Exhausted };
using Depletion = std::map<Id, Id>;
struct Deposit {
  Id id, region;
  Resource type;
  V center, axis, half;
  Id tonnes;
  double grade;
  double richness(V) const;
  V extent() const;
  Id remaining(const Depletion &) const;
  Status status(const Depletion &) const;
  bool extract(Depletion &, Id amount) const;
  bool operator==(const Deposit &) const = default;
};
Deposit vein(const Survey &, Resource, V center, Id feature);
std::vector<Deposit> explore(const Survey &, V center);
} // namespace omg::geology
