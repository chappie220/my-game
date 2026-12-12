#pragma once
#include "engine/core/frame_clock.hpp"
#include "engine/platform/window.hpp"
#include "engine/scene/scene.hpp"
#include "game/runtime/metro_display.hpp"
#include "game/runtime/runtime.hpp"

namespace omg::city::metro {
class View {
public:
  View(const RuntimeConfig &, ResourceManager &, Entity camera,
       std::shared_ptr<const GlobalPlan> = {}, Id place = 0);
  bool update(Frame &, Scene &, const Window &, const FrameTiming &,
              float aspect);

private:
  enum class Mode { Overview, Skyline, Junction, Street };
  std::optional<Display> display_;
  Entity camera_;
  Mode mode_{Mode::Overview};
  bool initialized_{}, ortho_{}, motion_{}, shadows_{};
  unsigned center_{};
  Point target_{};
  double range_{}, yaw_{}, pitch_{}, extent_{};
  void frameSite(const Plan &, float aspect);
};
} // namespace omg::city::metro
