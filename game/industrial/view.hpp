#pragma once
#include "engine/core/frame_clock.hpp"
#include "engine/platform/window.hpp"
#include "game/industrial/models.hpp"
#include "game/runtime/runtime.hpp"
namespace omg::industrial {
class View {
  const RuntimeConfig &config;
  Commute game;
  Models models;
  Input pending;

public:
  explicit View(const RuntimeConfig &);
  void update(Frame &, const Window &, const FrameTiming &, float, unsigned);
  void finish() {
    if (!config.worldSave.empty())
      game.save();
  }
};
std::shared_ptr<Overlay> hud(const Commute &, int width, int height);
} // namespace omg::industrial
