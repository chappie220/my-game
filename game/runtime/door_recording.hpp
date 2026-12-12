#pragma once
#include "game/gameplay/home_tour.hpp"
#include "game/runtime/door_audio.hpp"

namespace omg::city::home {
// A sparse event track, sampled at simulation rate, independent of frame
// count and wall clock. No host audio device is needed for capture.
class DoorRecording {
  struct Entry {
    unsigned tick;
    DoorCue cue;
  };
  std::vector<Entry> events_;
  unsigned ticks_{};
  std::filesystem::path path_;

public:
  explicit DoorRecording(std::filesystem::path path) : path_(std::move(path)) {}
  void tick(const Neighborhood &);
  void write() const;
};
} // namespace omg::city::home
