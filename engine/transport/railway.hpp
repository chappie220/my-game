#pragma once
#include "engine/transport/timetable.hpp"
namespace omg::industry {
struct SupplyChain;
}
namespace omg::transport {
struct Railway {
  Id tick{}, manifest{}, received{}, delivered{};
  unsigned load{};
  bool unload(industry::SupplyChain &, Id);
  void advance(industry::SupplyChain &, const Line &, bool blocked);
  bool operator==(const Railway &) const = default;
};
Frame freightPose(double x);
} // namespace omg::transport
