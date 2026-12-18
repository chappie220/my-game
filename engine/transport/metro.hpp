#pragma once
#include "engine/transport/timetable.hpp"
#include "engine/underground/occupancy.hpp"
namespace omg::transport {
inline constexpr double railY = 68, platformZ = -12, coach = 8.4,
                        metroDoor = 4.4;
inline constexpr std::array<double, 4> doorways{-12.4, -4.4, 4.4, 12.4};
struct Metro {
  std::array<double, 3> x;
  Frame pose(double chainage) const;
  void reserve(underground::Index &, Id, V gateway) const;
  unsigned nearest(double u) const;
  std::optional<double> ground(Point, bool paid, double current) const;
};
} // namespace omg::transport
