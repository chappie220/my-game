#include "game/runtime/door_recording.hpp"
#include "game/runtime/door_audio_mix.hpp"
#include <fstream>

namespace omg::city::home {
void DoorRecording::tick(const Neighborhood &game) {
  for (auto &event : game.events())
    events_.push_back(
        {ticks_, localize(event, game.eye(), game.session().yaw)});
  ++ticks_;
}

void DoorRecording::write() const {
  constexpr unsigned rate = audio::sampleRate;
  static_assert(rate % Tour::rate == 0);
  constexpr unsigned frames = rate / Tour::rate;
  constexpr unsigned stride = 4;
  if (!ticks_ || ticks_ > (UINT32_MAX - 36) / (stride * frames))
    throw std::length_error("tour audio length out of range");
  std::ofstream out;
  out.exceptions(std::ios::failbit | std::ios::badbit);
  out.open(path_, std::ios::binary | std::ios::noreplace);
  auto little = [&](unsigned x, unsigned size = 4) {
    for (unsigned k = 0; k < size; ++k)
      out.put(char((x >> (8 * k)) & 255u));
  };
  unsigned length = ticks_ * frames * stride;
  out.write("RIFF", 4);
  little(length + 36);
  out.write("WAVEfmt ", 8);
  little(16);
  little(1, 2);
  little(2, 2);
  little(rate);
  little(rate * stride);
  little(stride, 2);
  little(16, 2);
  out.write("data", 4);
  little(length);
  audio::Mixer mix;
  std::array<float, frames * 2> samples;
  std::array<char, frames * stride> bytes;
  auto next = events_.begin();
  for (unsigned tick = 0; tick < ticks_; ++tick) {
    while (next != events_.end() && next->tick == tick) {
      auto voice = synthesize(next->cue);
      mix.start(voice);
      ++next;
    }
    mix.mix(samples);
    for (size_t i = 0; i < samples.size(); ++i) {
      auto v = std::uint16_t(
          std::lround(std::clamp(samples[i], -1.f, 1.f) * 32767.f));
      bytes[i * 2] = char(v & 255);
      bytes[i * 2 + 1] = char(v >> 8);
    }
    out.write(bytes.data(), bytes.size());
  }
  out.close();
}
} // namespace omg::city::home
