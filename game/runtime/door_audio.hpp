#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace omg::city::home {
enum class DoorSound { Release, Swing, Latch, Stop, Obstructed };
struct DoorCue {
  DoorSound kind{};
  std::uint64_t id{};
  bool entrance{};
  float distance{}; // metres from listener
  float pan{};      // -1 left, +1 right
};
// Original mechanical sounds, 48 kHz floating point, interleaved stereo.
std::vector<float> synthesize(const DoorCue &);

// Runtime thread only. An unavailable device leaves playback disabled.
class DoorAudio {
  struct Impl;
  std::unique_ptr<Impl> impl_;

public:
  DoorAudio();
  ~DoorAudio();
  bool available() const;
  void play(const DoorCue &);
};
} // namespace omg::city::home
