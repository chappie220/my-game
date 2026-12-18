#pragma once
#include "engine/employment/tasks.hpp"
#include <glm/vec2.hpp>
#include <optional>
namespace omg::employment {
using Stop = glm::dvec2;
struct Order {
  Occupation job;
  std::array<Stop, 4> stations;
  std::array<std::string_view, 4> operations;
};
const Order &order(Occupation job);
enum class CargoClass { Local, Industrial, Oversize };
economy::Cents freightQuote(CargoClass);
enum class WorkInput {
  Claim,
  Prepare,
  Measure,
  Execute,
  Check,
  Sign,
  Pause,
  Defect,
  Cancel
};
struct Waterfront {
  static constexpr Stop origin{300, 180};
  static constexpr Stop truckBay{211, -4}, forkBay{195.25, 24};
  CargoClass cargo{};
  bool mismatch{};
  double truck{}, fork{};
  bool operator==(const Waterfront &) const = default;
  static bool contains(Stop p);
  static bool passable(Stop p);
  static std::optional<Occupation> offer(Stop p);
  static unsigned station(Stage);
  static bool driving(const Task &);
  Stop vehicle(Occupation) const;
  void throttle(const Task &, double input);
  std::string_view act(Employment &, Stop, WorkInput);
};
} // namespace omg::employment
