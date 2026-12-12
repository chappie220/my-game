#pragma once
#include "game/gameplay/neighborhood.hpp"

namespace omg::city::home {
// A replay drives exactly the same interaction and motion controls as a
// player. Render sampling never controls the number of simulation ticks.
class Tour {
  struct Leg {
    Point start, end;
    double yaw{}, pitch{}, turn{}, tilt{};
    unsigned first{}, ticks{};
    Id use{};
    bool light{};
  };
  std::vector<Leg> path_;
  unsigned last_{}, time_{}, leg_{};
  Id address_{};

public:
  Tour(Neighborhood &, std::string_view destination);
  void advance(Neighborhood &, unsigned frame, unsigned frames);
  unsigned ticks() const { return last_; }
};
} // namespace omg::city::home
