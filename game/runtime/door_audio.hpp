#pragma once
#include "game/gameplay/door_event.hpp"
#include "game/runtime/weather_audio.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace omg::city::home {
using DoorSound = DoorEvent::Kind;
struct DoorCue {
  DoorSound kind{};
  std::uint64_t id{};
  bool entrance{};
  float distance{}; // metres from listener
  float pan{};      // -1 left, +1 right
};
DoorCue localize(const DoorEvent &, glm::dvec3 ear, double yaw);
// Original mechanical sounds, 48 kHz floating point, interleaved stereo.
std::vector<float> synthesize(const DoorCue &);

// Runtime thread only. An unavailable device leaves playback disabled.
class DoorAudio {
  struct Impl;
  std::unique_ptr<Impl> impl_;

public:
  explicit DoorAudio(const std::filesystem::path &weatherDirectory = {});
  void update(const WeatherAcousticFrame &);
  ~DoorAudio();
  bool available() const;
  void play(const DoorCue &);
};
} // namespace omg::city::home
