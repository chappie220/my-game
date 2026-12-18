#pragma once
#include <array>
#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <span>
#include <string_view>
#include <vector>

namespace omg::architecture {
enum class Category {
  Residential,
  Commercial,
  Education,
  Healthcare,
  Civic,
  Research,
  Industrial,
  Energy,
  Logistics,
  Transit,
  Municipal,
  Underground
};
enum class Massing {
  Slab,
  Corner,
  Forecourt,
  Garden,
  Spine,
  Steps,
  Twin,
  Terrace,
  Cross,
  Gate,
  Cascade,
  Pavilions
};
enum class Structure {
  Stud,
  Bearing,
  TimberTruss,
  Concrete,
  ShearCore,
  Portal,
  SpaceFrame,
  Precast,
  LinedRock,
  CutCover
};
enum class RoofShape {
  Flat,
  Gable,
  Shed,
  Monitor,
  Sawtooth,
  Vault,
  Hip,
  Green
};
enum class FacadeBay {
  Punched,
  Balcony,
  Ribbon,
  Curtain,
  Screen,
  Loading,
  Louvre,
  Arcade
};
enum class Supply {
  Domestic,
  DistrictHeat,
  Exhaust,
  Refrigeration,
  MedicalGas,
  FilteredAir,
  Data,
  Steam,
  CompressedAir,
  ProcessWater,
  HighVoltage,
  Drainage,
  SmokeExtract
};
enum class Fixture {
  Bed,
  Bunk,
  Sofa,
  Range,
  Basin,
  Table,
  Desk,
  Locker,
  Shelf,
  Checkout,
  Display,
  Seat,
  Console,
  Cot,
  Chair,
  Bench,
  Hood,
  Cabinet,
  Rack,
  Cooler,
  Machine,
  Robot,
  Furnace,
  Tank,
  Turbine,
  Switchgear,
  Conveyor,
  Pallet,
  Hoist,
  Turnstile,
  Pump,
  Fan,
  Stage,
  Vehicle
};
struct SpaceUse {
  std::string_view purpose;
  Fixture fixture;
  bool operator==(const SpaceUse &) const = default;
};
struct Archetype {
  std::string_view name;
  Category category;
  Massing massing;
  Structure structure;
  RoofShape roof;
  FacadeBay facade;
  unsigned width, depth, floors;
  double storey;
  Supply supply;
  std::array<SpaceUse, 3> spaces; // principal, secondary, back of house
  bool operator==(const Archetype &) const = default;
};

// Local metres from the street-side left corner. +X along street, +Y in,
// +Z up. origin translates the plan into district coordinates.
struct Volume {
  glm::dvec3 lo, hi;
  unsigned floors;
  bool operator==(const Volume &) const = default;
};
struct Bay {
  glm::dvec3 lo, hi;
  bool entrance;
  bool operator==(const Bay &) const = default;
};
struct Member {
  glm::dvec3 from, to;
  double section;
  bool operator==(const Member &) const = default;
};
struct Suite {
  SpaceUse use;
  glm::dvec3 lo, hi, threshold;
  bool operator==(const Suite &) const = default;
};
struct Run {
  Supply supply;
  glm::dvec3 from, to;
  double diameter;
  bool operator==(const Run &) const = default;
};
struct Fitting {
  Fixture fixture;
  std::size_t room;
  glm::dvec3 lo, hi;
  bool operator==(const Fitting &) const = default;
};
struct ArchetypePlan {
  Archetype type;
  std::uint64_t id;
  glm::dvec2 origin;
  double width, depth;
  std::vector<Volume> masses;
  std::vector<Member> frame, roofMembers;
  std::vector<Bay> bays;
  std::vector<Suite> rooms;
  std::vector<Run> services;
  std::vector<Fitting> equipment;
  bool operator==(const ArchetypePlan &) const = default;
};
std::span<const Archetype> archetypes();
ArchetypePlan generateArchetype(const Archetype &, std::uint64_t seed);
std::vector<ArchetypePlan> generateDistrict(std::uint64_t seed);
} // namespace omg::architecture

namespace omg::architecture {
// Parcel selection preserves neighbourhood zoning while varying the public
// facilities serving a residential or commercial block.
enum class Parcel { Housing, Centre, Works, Utilities, Campus };
const Archetype &frontage(Parcel, std::uint64_t id);
} // namespace omg::architecture
