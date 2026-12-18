#pragma once
#include "engine/architecture/workshop.hpp"
#include "engine/industry/equipment.hpp"
#include "engine/settlement/interior.hpp"
#include <expected>
namespace omg::architecture {
enum class Program {
  Welding,
  Stamping,
  Assembly,
  Warehouse,
  Office,
  Maintenance,
  Machining,
  Food
};
enum class Prototype { AutomotivePlant, MachiningPlant, ColdChain };
enum class Profile { Parapet, Gable, NorthLight, Stepped };
enum class Region { Xiangzhou, Guangzhou, OldDistrict, TechPark };
enum class Condition {
  Modern,
  New,
  Standard,
  Aged,
  WellMaintained,
  Neglected,
  Renovating,
  Inactive
};
struct StylePack {
  glm::vec3 skin, band;
  double glazing, plantSpacing;
  Profile roof;
  Condition condition;
  bool operator==(const StylePack &) const = default;
};
struct Wear {
  double runoff, splash, oil;
  bool operator==(const Wear &) const = default;
};
StylePack style(Region);
Wear exposure(Condition);
using industry::Machine;
struct Unit {
  Machine type;
  Point at;
  bool operator==(const Unit &) const = default;
};
struct FramePlan {
  int spans;
  double section, plinth;
  bool core;
};
struct Services {
  double ductHeight;
  unsigned circuits;
  bool crane;
};
struct Hall {
  Program program;
  Prototype prototype;
  Profile profile;
  StylePack palette;
  Point entrance;
  double direction, width, depth, height;
  city::Building building;
  FramePlan frame;
  city::Envelope envelope;
  city::home::Plan plan;
  Services services;
  std::vector<Unit> units;
  Point local(Point p) const { return (p - entrance) * direction; }
  Point yard(Point p) const { return entrance + p * direction; }
  Point station() const;
};
struct Blocker {
  Point center, half;
};
struct Campus {
  Id plant;
  Room source;
  double crossing, elevation;
  std::vector<Hall> halls;
  std::vector<Blocker> fixed;
  std::vector<Unit> outdoor;
  std::vector<Point> greenBuffer;
  const Hall &hall(Program) const;
  bool paved(Point) const;
  bool contains(Point) const;
  bool clear(Point, bool workshopOpen = true) const;
  double height(Point) const;
  V world(Point q) const { return source.frame.world({q, height(q)}); }
  std::vector<Point> path(Program) const;
  std::vector<Point> truckRoute() const;
};
enum class Unbuilt {
  NotCommissioned,
  MissingFreight,
  Footprint,
  Street,
  Occupied,
  Slope,
  Clearance
};
using Proposal = std::expected<Campus, Unbuilt>;
Proposal generateCampus(const city::Snapshot &, const Site &, Id seed);
inline constexpr Point assemblyTerminal{1.5, 5};
} // namespace omg::architecture
