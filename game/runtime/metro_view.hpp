#pragma once
#include "engine/core/frame_clock.hpp"
#include "engine/platform/window.hpp"
#include "engine/scene/scene.hpp"
#include "game/runtime/metro_camera.hpp"
#include "game/runtime/metro_display.hpp"
#include "game/runtime/runtime.hpp"

namespace omg::city::metro {
class View {
public:
  View(const RuntimeConfig &, ResourceManager &, Entity camera,
       std::shared_ptr<const GlobalPlan> = {}, Id place = 0);
  bool update(Frame &, Scene &, const Window &, const FrameTiming &,
              float aspect, unsigned frameIndex);

private:
  enum class Mode { Overview, Skyline, Junction, Street, Bridge };
  std::optional<Display> display_;
  Entity camera_;
  Mode mode_{Mode::Overview};
  bool initialized_{}, ortho_{}, motion_{}, shadows_{}, interactive_{};
  bool recording_{};
  unsigned center_{}, traverseFrames_{}, descentFrames_{}, fringeFrames_{};
  unsigned routeDistrict_{none}, routeCell_{none};
  std::optional<Id> district_;
  std::int64_t districtSteps_{};
  Point target_{};
  double range_{}, desiredRange_{}, yaw_{}, pitch_{};
  Shot current_{};
  std::optional<Flight> flight_;
  // Aliases into the immutable overview. Never pin detailed pages after
  // eviction, even while retaining the skyline of a destination.
  std::vector<std::shared_ptr<const Mesh>> destination_;
  std::optional<glm::mat4> arrival_;
  size_t prepared_{};
  bool redirect_{};
  void warmDestination(Frame &, float aspect);
  std::optional<Traverse> traverse_;
  std::optional<Fringe> fringe_;
  void frameSite(const CityModel &, float aspect);
  Shot pose(const CityModel &) const;
  Shot travel(const CityModel &, unsigned index);
  Shot approach(const CityModel &, unsigned index);
};
} // namespace omg::city::metro
