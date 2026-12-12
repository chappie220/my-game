#pragma once
#include "game/gameplay/neighborhood.hpp"
#include <functional>

namespace omg::city::home {
// A replay drives exactly the same interaction and motion controls as a
// player. Render sampling never controls the number of simulation ticks.
class Tour {
  struct Trigger {
    Id id{};
    Target type{};
    int notches{};
    bool light{}, lookThrough{}, bolt{};
  };
  struct Leg {
    Point start, end;
    double yaw{}, pitch{}, turn{}, tilt{};
    unsigned first{}, ticks{};
    Trigger control;
    bool trackEntrance{};
  };
  std::vector<Leg> path_;
  unsigned last_{}, time_{}, leg_{};
  Id address_{};

public:
  using Observer = std::function<void(const Neighborhood &)>;
  static constexpr unsigned rate = 60;
  static bool supports(std::string_view);
  Tour(Neighborhood &, std::string_view destination);
  void advance(Neighborhood &, unsigned frame, unsigned frames,
               const Observer &afterTick = {});
  unsigned ticks() const { return last_; }
};
} // namespace omg::city::home
