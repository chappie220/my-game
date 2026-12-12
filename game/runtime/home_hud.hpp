#pragma once
#include "engine/renderer/overlay.hpp"
#include "game/gameplay/neighborhood.hpp"

namespace omg::city::home {
struct HudInfo {
  unsigned width{}, height{};
  Id building{};
  Purpose purpose{};
  bool inside{}, cutaway{}, help{}, persistent{}, tour{};
  unsigned floor{}, floors{};                  // one-based, 0 outside
  double hour{}, celsius{}, humidity{}, co2{}; // RH fraction and ppm
  Target target{};
  bool open{}, powered{}, lit{}, viewer{}, canBolt{}, locked{};
  unsigned degrees{};
  enum class Notice {
    None,
    Saved,
    Recovered,
    NoSlot,
    Loaded,
    Blocked,
    SaveFailed
  };
  Notice notice{};
  bool operator==(const HudInfo &) const = default;
};
class Hud {
  struct Impl;
  std::unique_ptr<Impl> impl_;

public:
  Hud();
  ~Hud();
  std::shared_ptr<const Overlay> draw(const HudInfo &);
};
} // namespace omg::city::home
