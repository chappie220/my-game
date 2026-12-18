#pragma once
#include "engine/geology/geology.hpp"
#include <expected>
#include <optional>
#include <span>
namespace omg::underground {
using geology::Id;
using geology::V;
using Point = glm::dvec2;
enum class Purpose {
  Foundation,
  Basement,
  Parking,
  Retail,
  Station,
  Metro,
  Rail,
  Road,
  Mine,
  Cave,
  Laboratory,
  River,
  Utility
};
struct Box {
  V lo, hi;
};
struct Port {
  V point;
  Purpose permits;
};
struct Reservation {
  Id id, owner;
  Purpose purpose;
  Box bounds;
  double clearance;
  int priority;
  std::vector<Port> ports;
  // A swept sphere segment for tunnels, otherwise the entire box.
  struct Tube {
    V a, b;
    double radius;
  };
  std::optional<Tube> tube;
  Point depths(double datum) const {
    return {datum - bounds.hi.z, datum - bounds.lo.z};
  }
};
enum class Unbuilt { Occupied, Outside, NoOre, NoRoad };
bool conflict(const Reservation &, const Reservation &);
struct Index {
  std::vector<Reservation> entries;
  std::expected<Reservation, Unbuilt>
  reserve(Reservation, std::span<const V> alternatives = {});
};
} // namespace omg::underground
