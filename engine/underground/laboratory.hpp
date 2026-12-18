#pragma once
#include "engine/underground/occupancy.hpp"
namespace omg::underground {
struct Spectrum {
  std::array<int, 6> channels;
  int peakError() const;
  bool passes() const { return peakError() <= 50; }
};
Spectrum scan(Id order, bool biased);
struct Lift {
  int level{}, target{};
  double height{};
  bool moving() const { return level != target; }
  void tick();
  bool operator==(const Lift &) const = default;
};
struct Laboratory {
  static constexpr V lobby{-79, 38, 0};
  static constexpr std::array labels{
      "L3 OFFICES",     "L2 MATERIALS", "L1 RECEPTION",   "B1 LOGISTICS",
      "B2 INSTRUMENTS", "B3 TEST HALL", "B4 DATA CENTER", "B5 PLANT"};
  std::array<double, 8> slabs;
  explicit Laboratory(double standard = 4.4);
  double z(int level) const { return slabs.at(level + 2); }
  bool cabin(Point) const;
  std::optional<double> ground(Point, const Lift &) const;
};
} // namespace omg::underground
