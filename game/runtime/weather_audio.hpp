#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <span>

namespace omg::city::home {
struct Thunder {
  float distanceMeters, pan; // -1 left to +1 right
};

struct WeatherAcousticFrame {
  float rainRate{}, hailRate{}, windSpeed{}, dust{}, opening{}; // mm/h, mm/h, m/s, fractions
  bool inside{}, cabin{}, wiping{};
  float wiperPhase{}; // cycles, [0,1)
  std::optional<Thunder> lightning; // one event per flash
  float snowRate{}, windPan{}, wiperHz{};
};

enum class WeatherAudioMode { ProceduralOnly, HybridFoley };

// Single writer. The playback stream serializes updates with audio reads.
// All files, sample storage and DSP voices are prepared on the producer.
class WeatherAudio {
  struct Impl;
  std::unique_ptr<Impl> impl_;

public:
  explicit WeatherAudio(WeatherAudioMode, const std::filesystem::path &directory = {});
  ~WeatherAudio();
  void update(const WeatherAcousticFrame &);
  void add(std::span<float> stereo) noexcept;
};

enum class WeatherDemo { Scene, Cafe, Cockpit, Gale };
// The empty directory selects procedural synthesis explicitly.
void captureWeatherAudio(const std::filesystem::path &output,
                         const std::filesystem::path &directory,
                         const WeatherAcousticFrame &, WeatherDemo);
} // namespace omg::city::home
