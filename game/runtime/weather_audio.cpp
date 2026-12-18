#include "game/runtime/weather_audio.hpp"
#include "game/runtime/door_audio.hpp"
#include "game/runtime/door_audio_mix.hpp"
#include <json-c/json.h>
#include <zlib.h>
#include <array>
#include <cassert>
#include <cstdint>
#include <fstream>
#include <numbers>
#include <stdexcept>

namespace omg::city::home {
namespace {
using audio::sampleRate;
using Path = std::filesystem::path;
using Stereo = std::array<float, 2>;
constexpr float pi = std::numbers::pi_v<float>;
constexpr unsigned stride = 4;
enum Stem { Asphalt, Drops, Glass, Roof, Air, Whistle, Grit, Hail, Crack, Rumble, Wiper, Count };
struct Spec {
  const char *file;
  unsigned seconds;
};
constexpr std::array<Spec, Count> specs{{
    {"rain_asphalt_bed.wav", 8}, {"rain_puddle_drops.wav", 8},
    {"rain_glass_pane.wav", 8}, {"rain_car_roof_metal.wav", 8},
    {"wind_air_rush.wav", 8}, {"wind_frame_whistle.wav", 8},
    {"grit_sand_glass.wav", 8}, {"hail_impacts_dry.wav", 6},
    {"thunder_crack_close.wav", 4}, {"thunder_rumble_far.wav", 8},
    {"wiper_rubber_glass.wav", 2}}};

std::array<unsigned char, 44> header(unsigned seconds) {
  std::array<unsigned char, 44> bytes{};
  auto p = bytes.begin();
  auto tag = [&](std::string_view s) { p = std::copy(s.begin(), s.end(), p); };
  auto le = [&](unsigned x, unsigned size = 4) {
    for (unsigned k = 0; k < size; ++k)
      *p++ = static_cast<unsigned char>(x >> (8 * k));
  };
  unsigned length = seconds * sampleRate * stride;
  tag("RIFF");
  le(36 + length);
  tag("WAVEfmt ");
  le(16);
  le(1, 2);
  le(2, 2);
  le(sampleRate);
  le(sampleRate * stride);
  le(stride, 2);
  le(16, 2);
  tag("data");
  le(length);
  return bytes;
}

struct Clip {
  std::vector<Stereo> samples;

  void load(const Path &path, unsigned seconds, std::int64_t crc, double rms, double peak) {
    auto expected = header(seconds);
    auto size = expected.size() + seconds * sampleRate * stride;
    std::ifstream file(path, std::ios::binary);
    std::vector<unsigned char> bytes(size);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), size) ||
        file.peek() != EOF || !std::equal(expected.begin(), expected.end(), bytes.begin()))
      throw std::runtime_error("Expected canonical stereo PCM16 48 kHz WAV: " + path.string());
    if (crc != std::int64_t(crc32(0, bytes.data(), unsigned(size))))
      throw std::runtime_error("Weather WAV CRC mismatch: " + path.string());
    samples.resize(seconds * sampleRate);
    auto p = bytes.begin() + expected.size();
    std::uint64_t power{};
    int maximum{};
    for (auto &frame : samples)
      for (float &sample : frame) {
        int x = std::int16_t(p[0] | (p[1] << 8));
        p += 2;
        if (x == -32768 || x == 32767)
          throw std::runtime_error("Clipped weather WAV: " + path.string());
        power += x * x;
        maximum = std::max(maximum, std::abs(x));
        sample = float(x) / 32768.f;
      }
    if (!power)
      throw std::runtime_error("Silent weather WAV: " + path.string());
    auto db = [](double x) { return 20. * std::log10(x / 32768.); };
    if (std::abs(db(maximum) - peak) > .01 ||
        std::abs(db(std::sqrt(double(power) / (2 * samples.size()))) - rms) > .01)
      throw std::runtime_error("Weather WAV levels differ from manifest: " + path.string());
  }

  Stereo read(double phase) const noexcept {
    auto i = std::size_t(phase);
    auto j = i + 1 == samples.size() ? 0 : i + 1;
    auto t = float(phase - double(i));
    return {std::lerp(samples[i][0], samples[j][0], t),
            std::lerp(samples[i][1], samples[j][1], t)};
  }
};

using Bank = std::array<Clip, Count>;

void loadBank(Bank &bank, const Path &directory) {
  auto path = directory / "manifest.json";
  auto size = std::filesystem::file_size(path);
  auto check = [&](bool valid) {
    if (!valid)
      throw std::runtime_error("Invalid weather manifest: " + path.string());
  };
  check(size > 0 && size <= 65536);
  std::string bytes(size, '\0');
  std::ifstream file(path, std::ios::binary);
  check(bool(file.read(bytes.data(), size)) && file.peek() == EOF);
  std::unique_ptr<json_tokener, decltype(&json_tokener_free)> parser(
      json_tokener_new(), json_tokener_free);
  json_tokener_set_flags(parser.get(), JSON_TOKENER_STRICT | JSON_TOKENER_VALIDATE_UTF8);
  std::unique_ptr<json_object, decltype(&json_object_put)> tree(
      json_tokener_parse_ex(parser.get(), bytes.data(), int(size)), json_object_put);
  check(json_tokener_get_error(parser.get()) == json_tokener_success &&
        json_tokener_get_parse_end(parser.get()) == size);
  auto field = [&](json_object *obj, const char *key, json_type type) {
    json_object *value;
    check(json_object_is_type(obj, json_type_object) &&
          json_object_object_get_ex(obj, key, &value) && json_object_is_type(value, type));
    return value;
  };
  auto string = [&](json_object *obj, const char *key) {
    auto *value = field(obj, key, json_type_string);
    std::string_view result(json_object_get_string(value));
    check(!result.empty() && result.size() == std::size_t(json_object_get_string_len(value)));
    return result;
  };
  auto number = [&](json_object *obj, const char *key) {
    json_object *value;
    check(json_object_object_get_ex(obj, key, &value) &&
          (json_object_is_type(value, json_type_int) || json_object_is_type(value, json_type_double)));
    return json_object_get_double(value);
  };
  auto *root = tree.get();
  for (auto key : {"model", "revision", "license"})
    string(root, key);
  check(json_object_get_int64(field(root, "sample_rate", json_type_int)) == sampleRate);
  auto *list = field(root, "stems", json_type_array);
  check(json_object_array_length(list) == Count);
  for (unsigned n = 0; n < Count; ++n) {
    auto *entry = json_object_array_get_idx(list, n);
    auto name = string(entry, "file");
    auto spec = std::ranges::find(specs, name, &Spec::file);
    check(spec != specs.end());
    auto index = std::size_t(spec - specs.begin());
    check(bank[index].samples.empty());
    check(bool(json_object_get_boolean(field(entry, "loop", json_type_boolean))) == (index < Hail));
    string(entry, "prompt");
    check(json_object_get_int64(field(entry, "seed", json_type_int)) >= 0);
    double rms = number(entry, "rms_dbfs"), peak = number(entry, "peak_dbfs");
    check(std::isfinite(rms) && rms <= peak && peak <= 0.);
    bank[index].load(directory / spec->file, spec->seconds,
                     json_object_get_int64(field(entry, "crc32", json_type_int)), rms, peak);
  }
}

// Two independent read heads drift by up to 0.8% over several seconds.
// Keep the control clock independent of the audio device's callback size.
struct Bed {
  double a{}, b{};
  float step{}, weight{};
  Stereo read(const Clip &clip, float gain) noexcept {
    auto x = clip.read(a), y = clip.read(b);
    a += step;
    b += 2. - step;
    if (a >= clip.samples.size()) a -= clip.samples.size();
    if (b >= clip.samples.size()) b -= clip.samples.size();
    return {gain * (weight * x[0] + (1.f - weight) * y[1]),
            gain * (weight * x[1] + (1.f - weight) * y[0])};
  }
};

struct Noise {
  std::uint32_t seed{0x93a1c105};
  float unit() noexcept {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return float(seed >> 8) / 16777216.f;
  }
  float bipolar() noexcept { return 2.f * unit() - 1.f; }
};

struct Filter {
  float shelf{}, low{}, band{}, pane{};
  // A high shelf feeding a topology-preserving two-pole low pass.
  float transmit(float x, float local, float closure, float g) noexcept {
    shelf += .23f * (x - shelf);
    float transmission = 1.f - .94f * closure;
    x += (1.f - transmission) * (shelf - x);
    float v = (band + g * (x - low)) / (1.f + g * (1.41421356f + g));
    float y = low + g * v;
    low = 2.f * y - low;
    band = 2.f * v - band;
    pane += .31f * (local - pane);
    // A closed envelope still conducts pressure through the structure.
    return y * (.4f + .6f * transmission) + pane;
  }
};

struct Turbulence {
  float slow{}, fast{}, drop{}, pellet{};
  // Leaky integrators approximate pink turbulent flow. Excite droplets
  // and ice impacts with independent Poisson impulses.
  float render(Noise &rng, float rain, float hail, float wind, float grit,
               float sweep) noexcept {
    float x = rng.bipolar();
    slow += .006f * (x - slow);
    fast += .06f * (x - fast);
    drop = .975f * drop + (rng.unit() < .005f * rain ? rng.unit() : 0.f);
    pellet = .991f * pellet + (rng.unit() < .0006f * hail ? rng.unit() : 0.f);
    return wind * (1.32f * slow + .29f * fast) +
           (rain * .052f + drop * .27f + pellet * .47f + grit * .08f) * x +
           sweep * .34f * fast;
  }
};

struct Strike {
  std::int64_t frame{}; // negative while propagating
  float crack{}, rumble{}, pitch{}, pressure{};
  Stereo pan{};
};

struct Hit {
  double pos{}, end{};
  float step{}, gain{}, pan{};
};

struct Levels {
  float rain{}, wind{}, dust{}, hail{}, pan{}, room{}, cabin{};
  void approach(const Levels &goal) noexcept {
    // ~35 ms, continuous across control ticks.
    auto smooth = [](float &x, float target) { x += .0006f * (target - x); };
    smooth(rain, goal.rain);
    smooth(wind, goal.wind);
    smooth(dust, goal.dust);
    smooth(hail, goal.hail);
    smooth(pan, goal.pan);
    smooth(room, goal.room);
    smooth(cabin, goal.cabin);
  }
};
} // namespace

struct WeatherAudio::Impl {
  WeatherAudioMode mode;
  Bank bank;
  std::array<Bed, Hail> beds{};
  std::array<Filter, 2> filter{};
  std::array<Turbulence, 2> flow{};
  std::array<Strike, 12> strikes{};
  std::array<Hit, 8> impacts{};
  Noise rng;
  Levels goal{}, level{};
  std::uint64_t clock{};
  float cutoff{}, previousPhase{}, sweep{};
  bool wiping{}, active{};
  Hit wiper{}, tail{};

  Impl(WeatherAudioMode m, const Path &directory) : mode(m) {
    if (mode == WeatherAudioMode::HybridFoley) {
      loadBank(bank, directory);
      for (auto &bed : beds) {
        bed.a = rng.unit() * sampleRate * 8.;
        bed.b = rng.unit() * sampleRate * 8.;
      }
    }
  }

  void flash(Thunder event) {
    assert(event.distanceMeters >= 0.f && std::isfinite(event.distanceMeters) &&
           std::abs(event.pan) <= 1.f);
    auto it = std::ranges::find(strikes, 0.f, &Strike::pitch);
    if (it == strikes.end())
      throw std::overflow_error("Too many simultaneous lightning flashes");
    float reach = 1.f / (1.f + event.distanceMeters / 950.f);
    *it = {-std::llround(double(event.distanceMeters) / 343. * sampleRate),
           1.7f * reach * reach, 1.6f * reach, 1.f + rng.bipolar() * .028f, 0.f,
           {std::sqrt(.5f * (1.f - event.pan)), std::sqrt(.5f * (1.f + event.pan))}};
  }

  Stereo thunder() noexcept {
    Stereo sum{};
    for (auto &s : strikes) {
      if (!s.pitch || s.frame++ < 0) continue;
      double pos = double(s.frame - 1) * s.pitch;
      float mono{};
      if (mode == WeatherAudioMode::HybridFoley) {
        auto r = bank[Rumble].read(pos);
        mono = s.rumble * .5f * (r[0] + r[1]);
        if (pos < specs[Crack].seconds * sampleRate) {
          auto c = bank[Crack].read(pos);
          mono += s.crack * .5f * (c[0] + c[1]);
        }
      } else {
        float t = float(pos / sampleRate), x = rng.bipolar();
        s.pressure += .014f * (x - s.pressure);
        mono = s.crack * .65f * x * std::exp(-32.f * t) +
               s.rumble * (s.pressure * 2.f + .065f * std::sin(345.f * t)) * std::exp(-.87f * t);
      }
      sum[0] += mono * s.pan[0];
      sum[1] += mono * s.pan[1];
      if (double(s.frame) * s.pitch >= specs[Rumble].seconds * sampleRate)
        s.pitch = 0.f;
    }
    return sum;
  }

  void control() noexcept {
    float hz = 18000.f - 17450.f * level.room - 17100.f * level.cabin;
    cutoff = std::tan(pi * hz / sampleRate);
    for (unsigned i = 0; i < Hail; ++i) {
      float t = float(double(clock % (sampleRate * 3600)) / sampleRate);
      float phase = 2.3f * i + (.54f + .103f * i) * t;
      beds[i].step = 1.f + .008f * std::sin(phase);
      beds[i].weight = .54f + .21f * std::cos(.6f * phase);
    }
  }

  void foley(Stereo &outside, Stereo &local) noexcept {
    float cabin = level.cabin, room = level.room;
    float gains[Hail]{level.rain * 1.05f, level.rain * .55f,
                      level.rain * (.24f * room + .34f * cabin),
                      level.rain * .54f * cabin, level.wind * 1.24f,
                      level.wind * (.16f + .36f * room), .85f * level.dust};
    for (unsigned i = 0; i < Hail; ++i) {
      auto signal = beds[i].read(bank[i], gains[i]);
      auto &dest = (i == Glass || i == Roof || i == Whistle) ? local : outside;
      for (unsigned ch = 0; ch < 2; ++ch) {
        float side = ch ? level.pan : -level.pan;
        dest[ch] += signal[ch] * (i >= Air ? 1.f + .36f * side : 1.f);
      }
    }
    if (rng.unit() < 9.f * level.hail / sampleRate) {
      auto it = std::ranges::find_if(impacts, [](auto &x) { return x.pos >= x.end; });
      if (it != impacts.end()) {
        double start = rng.unit() * 5.78 * sampleRate;
        *it = {start, start + .12 * sampleRate, 1.24f + .19f * rng.bipolar(), 0.f, .6f * rng.bipolar()};
      }
    }
    for (auto &hit : impacts) {
      if (hit.pos >= hit.end) continue;
      auto p = bank[Hail].read(hit.pos);
      hit.gain = std::min({1.f, hit.gain + .004f, float(hit.end - hit.pos) / 800.f});
      for (unsigned ch = 0; ch < 2; ++ch) {
        float v = p[ch] * hit.gain * (1.f + (ch ? hit.pan : -hit.pan));
        outside[ch] += v;
        local[ch] += v * .43f * (room + cabin);
      }
      hit.pos += hit.step;
    }
    for (Hit *hit : {&tail, &wiper}) {
      if (hit->pos >= hit->end) continue;
      auto p = bank[Wiper].read(hit->pos);
      hit->gain = std::min({1.f, hit->gain + .001f, float(hit->end - hit->pos) / 1400.f});
      for (unsigned ch = 0; ch < 2; ++ch)
        local[ch] += p[ch] * cabin * hit->gain * (1.f + (ch ? hit->pan : -hit->pan));
      hit->pos += hit->step;
    }
  }

  void render(std::span<float> output) noexcept {
    if (!active) return;
    for (std::size_t n = 0; n < output.size(); n += 2) {
      level.approach(goal);
      if (!(clock++ % 64)) control();
      auto outside = thunder();
      Stereo local{};
      float closure = level.room + level.cabin;
      if (mode == WeatherAudioMode::HybridFoley)
        foley(outside, local);
      else {
        sweep *= .99986f;
        for (unsigned ch = 0; ch < 2; ++ch) {
          float side = ch ? level.pan : -level.pan;
          outside[ch] += flow[ch].render(rng, level.rain, level.hail,
                                         level.wind * (1.f + .36f * side), level.dust, sweep);
          local[ch] = level.rain * (.08f * level.room + .38f * level.cabin) * flow[ch].fast;
        }
      }
      for (unsigned ch = 0; ch < 2; ++ch)
        output[n + ch] += filter[ch].transmit(outside[ch], local[ch], closure, cutoff);
    }
  }
};

WeatherAudio::WeatherAudio(WeatherAudioMode mode, const Path &directory)
    : impl_(std::make_unique<Impl>(mode, directory)) {}
WeatherAudio::~WeatherAudio() = default;

void WeatherAudio::update(const WeatherAcousticFrame &f) {
  auto &m = *impl_;
  assert(f.rainRate >= 0.f && f.hailRate >= 0.f && f.snowRate >= 0.f && f.windSpeed >= 0.f);
  assert(f.dust >= 0.f && f.dust <= 1.f);
  assert(f.opening >= 0.f && f.opening <= 1.f && std::abs(f.windPan) <= 1.f);
  auto strength = [](float rate, float full) { return std::sqrt(std::min(rate / full, 1.f)); };
  m.goal = {strength(f.rainRate, 45.f), std::min(f.windSpeed / 23.f, 1.f),
            std::min(1.f, f.dust + .12f * strength(f.snowRate, 5.f)), strength(f.hailRate, 12.f),
            f.windPan, f.inside && !f.cabin ? 1.f - f.opening : 0.f, f.cabin ? 1.f : 0.f};
  if (f.lightning) m.flash(*f.lightning);
  const bool retrigger = f.wiping && (!m.wiping || f.wiperPhase < m.previousPhase);
  if (m.wiping && (retrigger || !f.wiping)) {
    // FAST can begin a new cycle before the previous rubber sweep has decayed.
    m.tail = m.wiper;
    m.tail.end = std::min(m.tail.end, m.tail.pos + 1400.);
    m.wiper = {};
  }
  if (retrigger) {
    m.wiper = {0., 2. * sampleRate, 1.f + m.rng.bipolar() * .035f, 0.f, .2f * m.rng.bipolar()};
    m.sweep = 1.f;
  }
  m.previousPhase = f.wiperPhase;
  m.wiping = f.wiping;
  m.active = true;
}

void WeatherAudio::add(std::span<float> output) noexcept {
  assert(output.size() % 2 == 0);
  impl_->render(output);
}

void captureWeatherAudio(const Path &output, const Path &directory,
                         const WeatherAcousticFrame &scene, WeatherDemo demo) {
  WeatherAudio track(directory.empty() ? WeatherAudioMode::ProceduralOnly
                                       : WeatherAudioMode::HybridFoley, directory);
  audio::Mixer mix;
  unsigned seconds = demo == WeatherDemo::Cafe ? 22 : demo == WeatherDemo::Cockpit ? 14 : 12;
  std::ofstream stream;
  stream.exceptions(std::ios::badbit | std::ios::failbit);
  stream.open(output, std::ios::binary | std::ios::noreplace);
  auto h = header(seconds);
  stream.write(reinterpret_cast<const char *>(h.data()), h.size());
  auto door = [&](DoorSound kind) {
    auto clip = synthesize({kind, 3107, true, 1.1f, -.4f});
    if (!mix.start(clip)) throw std::logic_error("Weather demo voice budget exceeded");
  };
  constexpr unsigned hz = 100, frames = sampleRate / hz;
  for (unsigned tick = 0; tick < seconds * hz; ++tick) {
    WeatherAcousticFrame f{};
    float t = float(tick) / hz;
    switch (demo) {
    case WeatherDemo::Scene:
      f = scene;
      if (tick) f.lightning.reset();
      if (f.wiping) f.wiperPhase = std::fmod(scene.wiperPhase + t * scene.wiperHz, 1.f);
      break;
    case WeatherDemo::Cafe:
      f.rainRate = 52.f;
      f.windSpeed = 11.f;
      f.inside = tick >= 400;
      f.opening = std::clamp(2.f * (4.5f - t), 0.f, 1.f) +
                  std::clamp(2.f * std::min(t - 8.f, 12.f - t), 0.f, 1.f);
      if (tick == 800) door(DoorSound::Release);
      if (tick == 400 || tick == 800 || tick == 1150) door(DoorSound::Swing);
      if (tick == 450 || tick == 1200) door(DoorSound::Latch);
      if (tick == 1250) f.lightning = Thunder{686.f, .68f};
      break;
    case WeatherDemo::Cockpit:
      f.cabin = f.wiping = true;
      f.rainRate = tick < 700 ? 47.f : 18.f;
      f.hailRate = tick < 700 ? 0.f : 14.f;
      f.windSpeed = 17.f;
      f.wiperPhase = std::fmod(t * .65f, 1.f);
      break;
    case WeatherDemo::Gale:
      f.windSpeed = 19.f + 4.f * std::sin(t * 1.6f);
      f.windPan = .78f * std::sin(t * .75f);
      f.dust = std::clamp(t - 5.f, 0.f, 1.f);
      break;
    }
    track.update(f);
    std::array<float, frames * 2> block;
    mix.mix(block, &track);
    std::array<char, frames * stride> pcm;
    for (unsigned i = 0; i < block.size(); ++i) {
      unsigned n = tick * frames + i / 2;
      float fade = float(std::min(2400u, seconds * sampleRate - n - 1)) / 2400.f;
      auto v = std::uint16_t(std::lround(block[i] * fade * 32767.f));
      pcm[i * 2] = char(v & 255);
      pcm[i * 2 + 1] = char(v >> 8);
    }
    stream.write(pcm.data(), pcm.size());
  }
  stream.close();
}
} // namespace omg::city::home
