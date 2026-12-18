#pragma once
#include "game/runtime/weather_audio.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace omg::city::home::audio {
inline constexpr int sampleRate = 48000;

// Owned by a single playback stream. The producer holds the stream lock
// only while swapping a voice. Only the producer destroys sample storage.
class Mixer {
  struct Voice {
    std::vector<float> samples;
    std::size_t cursor{};
  };
  std::array<Voice, 8> voices_;

public:
  // A burst never delays subsequent events by building a playback queue.
  bool start(std::vector<float> &clip) noexcept {
    if (clip.empty() || clip.size() % 2)
      return false;
    for (auto &v : voices_)
      if (v.cursor == v.samples.size()) {
        v.samples.swap(clip);
        v.cursor = 0;
        return true;
      }
    return false;
  }

  // Interleaved stereo. Fill a short final read with silence without
  // releasing any storage on the device thread.
  void mix(std::span<float> output, WeatherAudio *weather = nullptr) noexcept {
    std::ranges::fill(output, 0.f);
    output = output.first(output.size() - output.size() % 2);
    for (auto &v : voices_) {
      auto count = std::min(output.size(), v.samples.size() - v.cursor);
      for (std::size_t i = 0; i < count; ++i)
        output[i] += v.samples[v.cursor + i];
      v.cursor += count;
    }
    if (weather)
      weather->add(output);
    // Leave normal levels untouched. Soften only coincident loud transients.
    for (auto &v : output)
      if (float excess = std::abs(v) - .68f; excess > 0.f)
        v = std::copysign(.68f + .25f * excess / (.25f + excess), v);
  }
};
} // namespace omg::city::home::audio
