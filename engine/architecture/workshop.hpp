#pragma once
#include "engine/transport/bus.hpp"
namespace omg::architecture {
using city::Id;
using transport::Point;
using transport::V;
struct Block {
  Point center, half;
  double height;
};
struct Room {
  Id building;
  transport::Frame frame;
  double width, depth, height, approach, rise;
  std::vector<Block> furniture;
  bool workshop;
  double bayX{};
  bool clear(Point q, bool doorOpen) const;
  double floor(Point q) const;
  V world(Point p) const { return frame.world({p, floor(p)}); }
  Point local(Point p) const { return Point(frame.local({p, frame.origin.z})); }
};
inline constexpr Point operatorPoint{0, 3.85}, homePoint{0, 3.4};
inline constexpr V base{0, 7.7, 0};
struct Site {
  city::Plant plant;
  std::array<Room, 2> rooms;
  transport::Route bus;
};
city::Snapshot manufacturing(unsigned workers = 2);
Site select(const city::Snapshot &);
} // namespace omg::architecture
