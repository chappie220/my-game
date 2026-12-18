#pragma once
#include "engine/transport/intercity.hpp"
#include <map>
namespace omg::world {
enum class Travel { Foot, Bus, Conventional, Express };
struct RailPage {
  static constexpr int size = 128;
  std::array<transport::Section, 17> slices;
  // A swept railhead strip per running line and the return crossover.
  // Each consecutive pair of sections defines the wheel contact quad.
  struct Gauge {
    transport::V left, right;
  };
  std::array<std::array<Gauge, 17>, 5> rails;
  std::array<double, 17> terrain;
  bool terminal, bridge, bore;
};
struct RailStream {
  std::map<int, RailPage> pages;
  std::vector<int> order;
  static int horizon(Travel, double speed);
  static int page(double u) { return int(std::floor(u / RailPage::size)); }
  bool prepare(const transport::Corridor &, Travel, double u, double speed,
               int direction, unsigned budget);
  bool resident(double u) const;
  bool supported(const transport::Corridor &, transport::Train,
                 const transport::Movement &) const;
};
} // namespace omg::world
