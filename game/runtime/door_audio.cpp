#include "game/runtime/door_audio.hpp"
#include "game/runtime/door_audio_mix.hpp"
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>
#include <span>
#include <stdexcept>

namespace omg::city::home {
namespace {
using audio::sampleRate;
using Kind = DoorSound;
constexpr double radiansPerHz = 2. * std::numbers::pi / sampleRate;
constexpr std::size_t ms(std::size_t value) {
  return value * (sampleRate / 1000);
}

// A door keeps its own resonance and hinge grain across repeated actions.
// Distinct excitations feed the same panel, spindle and striker.
struct Resonator {
  std::vector<float> signal;
  std::uint32_t state;
  float panelHz;
  float steelHz;

  float noise() {
    state ^= state << 13u;
    state ^= state >> 17u;
    state ^= state << 5u;
    return float(state >> 8u) / 8388608.f - 1.f;
  }

  // A damped impulse response. Compute the poles once per mode, and
  // use double state to keep the low-frequency panel modes in tune.
  void mode(unsigned onset, float hz, float tauMs, float amplitude) {
    double omega = radiansPerHz * hz;
    double r = std::exp(-1000. / (sampleRate * tauMs));
    double a = 2. * r * std::cos(omega), b = r * r;
    double previous = 0., current = amplitude * r * std::sin(omega);
    auto end = std::min(signal.size(), ms(onset + unsigned(8 * tauMs)));
    for (auto i = ms(onset) + 1; i < end; ++i) {
      signal[i] += float(current);
      auto next = a * current - b * previous;
      previous = current;
      current = next;
    }
  }

  // Band-limited contact noise. The release and stop have very short
  // attacks. The bearing friction grows and falls with angular speed.
  void rub(unsigned onset, unsigned duration, unsigned attack, float lowHz,
           float highHz, float level) {
    auto coefficient = [](float hz) {
      return 1.f - float(std::exp(-hz * radiansPerHz));
    };
    float lo = coefficient(lowHz), hi = coefficient(highHz);
    float slow{}, fast{};
    auto length = ms(duration);
    for (std::size_t i = 0; i < length && ms(onset) + i < signal.size(); ++i) {
      auto x = noise();
      slow += lo * (x - slow);
      fast += hi * (x - fast);
      auto t = float(i) / float(length);
      float gain = std::min(1.f, float(i) / float(ms(attack)));
      signal[ms(onset) + i] += (fast - slow) * level * gain * (1 - t) * (1 - t);
    }
  }

  void wood(unsigned time, float level) {
    mode(time, panelHz, 49, .23f * level);
    mode(time, 1.68f * panelHz, 34, .14f * level);
    mode(time, 2.91f * panelHz, 23, -.10f * level);
    mode(time, 5.32f * panelHz, 13, .059f * level);
    rub(time, 24, 1, 120, 2400, .21f * level);
  }

  void metal(unsigned time, float level) {
    rub(time, 8, 1, 540, 9800, .24f * level);
    mode(time, .53f * steelHz, 12, .090f * level);
    mode(time, steelHz, 18, .072f * level);
    mode(time, 2.13f * steelHz, 7, -.065f * level);
    mode(time, 3.78f * steelHz, 3, .041f * level);
  }

  void strike(Kind kind) {
    switch (kind) {
    case Kind::Release:
      metal(0, .57f);
      rub(3, 52, 11, 530, 4600, .117f);
      metal(36, 1.f);
      wood(38, .19f);
      metal(45, .31f);
      break;
    case Kind::Swing:
      rub(0, 410, 106, 94, 630, .23f);
      rub(65, 165, 45, 840, 2700, .039f);
      rub(135, 284, 72, 123, 470, .14f);
      mode(91, panelHz * 3.73f, 36, .008f);
      mode(187, panelHz * 3.39f, 43, .005f);
      break;
    case Kind::Latch:
      metal(0, .48f);
      wood(5, 1.f);
      wood(19, -.19f);
      metal(25, 1.04f);
      metal(34, .33f);
      break;
    case Kind::Stop:
      wood(0, .51f);
      wood(18, -.12f);
      metal(22, .23f);
      break;
    case Kind::Obstructed:
      mode(0, panelHz, 24, .067f);
      rub(0, 97, 7, 90, 700, .08f);
      break;
    case Kind::Lock:
      metal(0, .69f);
      wood(4, .36f);
      metal(11, 1.17f);
      metal(24, .32f);
      break;
    case Kind::Unlock:
      metal(0, .88f);
      rub(6, 28, 3, 620, 4900, .145f);
      metal(31, .43f);
      break;
    case Kind::Rattle:
      for (unsigned t : {19u, 164u}) {
        float gain = t < 100 ? 1.f : .64f;
        metal(t, .57f * gain);
        wood(t + 3, .28f * gain);
        metal(t + 45, .71f * gain);
      }
      break;
    case Kind::Bell:
      // The striker excites two tuned bars on opposite strokes.
      for (unsigned onset : {0u, 289u}) {
        float pitch = (onset ? 493.88f : 622.25f) + .012f * (steelHz - 1440.f);
        metal(onset, .16f);
        mode(onset + 7, pitch, 146, .205f);
        mode(onset + 7, pitch * 2.738f, 59, .058f);
        mode(onset + 7, pitch * 5.25f, 21, .039f);
      }
      break;
    }
  }
};
} // namespace

DoorCue localize(const DoorEvent &event, glm::dvec3 ear, double yaw) {
  auto d = event.location - ear;
  auto range = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
  double side = std::sin(yaw) * d.x - std::cos(yaw) * d.y;
  return {event.kind, event.id, event.entrance, float(range),
          float(side / std::max(.2, range))};
}

std::vector<float> synthesize(const DoorCue &cue) {
  if (!(cue.distance >= 0.f && cue.distance < 24.f) || !std::isfinite(cue.pan))
    return {};
  unsigned duration{};
  switch (cue.kind) {
  case Kind::Release:
    duration = 244;
    break;
  case Kind::Swing:
    duration = 446;
    break;
  case Kind::Latch:
    duration = 370;
    break;
  case Kind::Stop:
    duration = 306;
    break;
  case Kind::Obstructed:
    duration = 162;
    break;
  case Kind::Lock:
  case Kind::Unlock:
    duration = 202;
    break;
  case Kind::Rattle:
    duration = 364;
    break;
  case Kind::Bell:
    duration = 1090;
    break;
  default:
    return {};
  }
  auto key = (cue.id ^ (cue.id >> 29u)) * 0x9e3779b97f4a7c15ULL;
  auto seed = std::uint32_t(key ^ (key >> 32u));
  auto body = cue.entrance ? 78.f : 119.f;
  Resonator door{std::vector<float>(ms(duration)), seed | 1u,
                 body * (.95f + float(seed & 255u) * .0004f),
                 1320.f + float((seed >> 8u) & 255u)};
  door.strike(cue.kind);

  // Equal-power stereo. A distant latch loses upper harmonics first.
  float d = cue.distance;
  auto gain = (cue.entrance ? .95f : .82f) * std::min(1.f, (24.f - d) * .25f) /
              std::sqrt(1.f + .47f * d * d);
  auto pan = std::clamp(cue.pan, -1.f, 1.f);
  auto left = gain * std::sqrt(.5f * (1.f - pan));
  auto right = gain * std::sqrt(.5f * (1.f + pan));
  float smoothed{}, cutoff = 1.f / (1.f + .18f * d);
  std::vector<float> stereo(2 * door.signal.size());
  for (std::size_t i = 0; i < door.signal.size(); ++i) {
    smoothed += cutoff * (door.signal[i] - smoothed);
    auto remaining = door.signal.size() - 1 - i;
    auto value = smoothed * std::min(1.f, float(remaining) / float(ms(12)));
    stereo[2 * i] = value * left;
    stereo[2 * i + 1] = value * right;
  }
  return stereo;
}

struct DoorAudio::Impl {
  audio::Mixer mixer;
  WeatherAudio weather;
  std::atomic_bool failed{};
  bool initialized{SDL_InitSubSystem(SDL_INIT_AUDIO)};
  SDL_AudioStream *stream{};

  static void SDLCALL supply(void *data, SDL_AudioStream *output, int bytes,
                             int) noexcept {
    auto &self = *static_cast<Impl *>(data);
    if (bytes <= 0 || self.failed)
      return;
    constexpr std::size_t stride = 2 * sizeof(float);
    auto frames = (std::size_t(bytes) + stride - 1) / stride;
    std::array<float, 1024> scratch;
    while (frames > 0) {
      auto count = std::min(frames, scratch.size() / 2);
      self.mixer.mix(std::span(scratch).first(2 * count), &self.weather);
      if (!SDL_PutAudioStreamData(output, scratch.data(),
                                  int(count * stride))) {
        self.failed = true;
        return;
      }
      frames -= count;
    }
  }

  explicit Impl(const std::filesystem::path &directory)
      : weather(directory.empty() ? WeatherAudioMode::ProceduralOnly
                                  : WeatherAudioMode::HybridFoley, directory) {
    if (!initialized)
      return;
    constexpr SDL_AudioSpec format{SDL_AUDIO_F32, 2, sampleRate};
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                       &format, supply, this);
    if (stream && !SDL_ResumeAudioStreamDevice(stream)) {
      SDL_DestroyAudioStream(stream);
      stream = nullptr;
    }
  }

  ~Impl() {
    // The stream owns its device. Retire its callback before freeing voices.
    if (stream)
      SDL_DestroyAudioStream(stream);
    if (initialized)
      SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
};

DoorAudio::DoorAudio(const std::filesystem::path &directory)
    : impl_(std::make_unique<Impl>(directory)) {}
DoorAudio::~DoorAudio() = default;
bool DoorAudio::available() const { return impl_->stream && !impl_->failed; }

void DoorAudio::update(const WeatherAcousticFrame &frame) {
  if (!available())
    return;
  if (!SDL_LockAudioStream(impl_->stream))
    throw std::runtime_error(SDL_GetError());
  try {
    impl_->weather.update(frame);
  } catch (...) {
    SDL_UnlockAudioStream(impl_->stream);
    throw;
  }
  if (!SDL_UnlockAudioStream(impl_->stream))
    throw std::runtime_error(SDL_GetError());
}

void DoorAudio::play(const DoorCue &cue) {
  if (!available())
    return;
  auto clip = synthesize(cue);
  // SDL holds this lock while executing supply(). No allocation, destruction
  // or device calls inside the critical section.
  if (!clip.empty() && SDL_LockAudioStream(impl_->stream)) {
    impl_->mixer.start(clip);
    SDL_UnlockAudioStream(impl_->stream);
  }
}
} // namespace omg::city::home
