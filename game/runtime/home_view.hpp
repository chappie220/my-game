#pragma once
#include "engine/core/frame_clock.hpp"
#include "engine/platform/window.hpp"
#include "engine/scene/scene.hpp"
#include "game/gameplay/home_tour.hpp"
#include "game/runtime/door_recording.hpp"
#include "game/runtime/home_hud.hpp"
#include "game/runtime/home_scene.hpp"
#include "game/runtime/runtime.hpp"

namespace omg::city::home {
class View {
  Neighborhood game_;
  std::unique_ptr<DoorAudio> audio_;
  std::optional<DoorRecording> track_;
  HomeScene renderer_;
  Hud hud_;
  std::optional<Tour> route_;
  unsigned frames_{}, floor_{};
  Id inspect_{};
  double angle_{-.24}, tilt_{1.17}, zoom_{1.}, notification_{}, elapsed_{};
  bool hidden_{}, help_{};
  Intent intent_;
  double wheel_{};
  HudInfo::Notice notice_{};
  void inspect(unsigned floor);
  void controls(const omg::Window &, const FrameTiming &);
  void overlay(Frame &, unsigned width, unsigned height);

public:
  View(const RuntimeConfig &, const Snapshot &, const Config &, const Mesh &,
       const std::string &);
  void camera(Frame &, Scene &, Entity, const omg::Window &, const FrameTiming &,
              float aspect, unsigned index);
  void draw(Frame &);
  bool cutaway() const { return inspect_ != 0; }
  void finish();
};
} // namespace omg::city::home
