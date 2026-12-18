#include "game/runtime/door_audio.hpp"
#include "game/runtime/door_audio_mix.hpp"
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <gtest/gtest.h>
#include <limits>
#include <span>
#include <utility>

namespace omg::city::home {
namespace {
using Kind = DoorSound;
constexpr std::array kinds{Kind::Release, Kind::Swing,      Kind::Latch,
                           Kind::Stop,    Kind::Obstructed, Kind::Lock,
                           Kind::Unlock,  Kind::Rattle};

double energy(std::span<const float> samples, unsigned channel) {
  double sum{};
  for (auto i = channel; i < samples.size(); i += 2)
    sum += samples[i] * samples[i];
  return sum;
}

TEST(DoorSynthesis, DistinctBoundedVoicesKeepAStableIdentity) {
  std::vector<float> prior;
  for (auto kind : kinds) {
    auto clip = synthesize({kind, 781, true});
    ASSERT_GT(clip.size(), 9600u);
    ASSERT_LE(clip.size(), 48000u);
    ASSERT_EQ(clip.size() % 2, 0u);
    EXPECT_EQ(clip.front(), 0.f);
    EXPECT_EQ(clip.back(), 0.f);
    EXPECT_TRUE(
        std::ranges::all_of(clip, [](auto x) { return std::abs(x) < .68f; }));
    EXPECT_GT(energy(clip, 0), .01);
    EXPECT_EQ(clip, synthesize({kind, 781, true}));
    EXPECT_NE(clip, synthesize({kind, 782, true}));
    EXPECT_NE(clip, synthesize({kind, 781, false}));
    EXPECT_NE(clip, prior);
    prior = std::move(clip);
  }
  auto latch = synthesize({Kind::Latch, 80, true});
  EXPECT_GT(energy(latch, 0), energy(synthesize({Kind::Stop, 80, true}), 0));
  EXPECT_GT(energy(latch, 0),
            energy(synthesize({Kind::Obstructed, 80, true}), 0));
}

TEST(DoorSynthesis, PanPreservesPowerWhileDistanceAttenuates) {
  auto center = synthesize({Kind::Release, 71, false, .5f, 0.f});
  auto left = synthesize({Kind::Release, 71, false, .5f, -.8f});
  auto right = synthesize({Kind::Release, 71, false, .5f, .8f});
  auto far = synthesize({Kind::Release, 71, false, 7.f, 0.f});
  ASSERT_GT(energy(center, 0), 0);
  EXPECT_EQ(energy(center, 0), energy(center, 1));
  EXPECT_EQ(energy(left, 0), energy(right, 1));
  EXPECT_EQ(energy(right, 0), energy(left, 1));
  EXPECT_GT(energy(right, 1), energy(right, 0) * 8.9);
  EXPECT_NEAR(energy(left, 0) + energy(left, 1), 2 * energy(center, 1), 1.e-5);
  EXPECT_LT(energy(far, 1), energy(center, 1) * .05);
  EXPECT_EQ(energy(synthesize({Kind::Stop, 0, false, 0.f, 2.f}), 0), 0.);
  EXPECT_TRUE(synthesize({Kind::Stop, 0, false, -1.f}).empty());
  EXPECT_TRUE(synthesize({Kind::Stop, 0, false, 24.f}).empty());
  constexpr auto bad = std::numeric_limits<float>::quiet_NaN();
  EXPECT_TRUE(synthesize({Kind::Stop, 0, false, bad}).empty());
  EXPECT_TRUE(synthesize({Kind::Stop, 0, false, 2.f, bad}).empty());
}

TEST(DoorSynthesis, ListenerAndBellFollowTheSurveyFrame) {
  DoorEvent event{Kind::Bell, 4537, true, {718.75, 13., 240.}};
  glm::dvec3 ear{717.75, 13., 240.};
  auto right = localize(event, ear, 1.5707963267948966);
  EXPECT_EQ(right.pan, 1.f);
  EXPECT_EQ(right.distance, 1.f);
  auto front = localize(event, ear, 0.);
  EXPECT_EQ(front.pan, 0.f);
  auto clip = synthesize(front);
  ASSERT_EQ(clip.size(), size_t(48000 * 2 * 109 / 100));
  EXPECT_LT(std::abs(clip.back()), 1.e-5f);
  auto sound = std::span<const float>(clip);
  EXPECT_GT(energy(sound.first(12000), 0), 1.);
  EXPECT_GT(energy(sound.subspan(32000, 10000), 0), 1.);
  EXPECT_EQ(clip, synthesize(front));
  EXPECT_NE(clip, synthesize({Kind::Bell, 4538, true, 1.f, 0.f}));
}

TEST(DoorMixer, EventsOverlapWithoutQueueingAndAnUnderrunIsSilent) {
  audio::Mixer mixer;
  std::vector<float> a{.1f, -.1f, .25f, .25f};
  std::vector<float> b{.125f, .25f, -.125f, -.25f};
  std::array<float, 2> first{};
  std::array<float, 6> rest{};
  ASSERT_TRUE(mixer.start(a));
  mixer.mix(first);
  EXPECT_EQ(first, (std::array{.1f, -.1f}));
  ASSERT_TRUE(mixer.start(b));
  mixer.mix(rest);
  EXPECT_EQ(rest, (std::array{.375f, .50f, -.125f, -.25f, .0f, .0f}));
  mixer.mix(rest);
  EXPECT_EQ(rest, (std::array<float, 6>{}));
  std::vector<float> c{.1f, -.1f};
  ASSERT_TRUE(mixer.start(c));
  mixer.mix(first);
  EXPECT_EQ(first, (std::array{.1f, -.1f}));
}

TEST(DoorMixer, PartialFramesStaySilentAndRetiredStorageReturnsToProducer) {
  audio::Mixer mixer;
  std::vector<float> malformed{.5f};
  EXPECT_FALSE(mixer.start(malformed));
  std::vector<float> voice{.1f, -.2f, .3f, -.4f};
  const auto original = voice;
  ASSERT_TRUE(mixer.start(voice));
  std::array<float, 3> block{1.f, 1.f, 1.f};
  mixer.mix(block);
  EXPECT_EQ(block, (std::array{.1f, -.2f, 0.f}));
  mixer.mix(block);
  EXPECT_EQ(block, (std::array{.3f, -.4f, 0.f}));
  std::vector<float> replacement{.2f, .3f};
  ASSERT_TRUE(mixer.start(replacement));
  EXPECT_EQ(replacement, original);
}

TEST(DoorMixer, SimultaneousImpactsDoNotClipOrAccumulateALatencyTail) {
  audio::Mixer mixer;
  for (unsigned i = 0; i < 11; ++i) {
    std::vector<float> voice{.4f, -.4f};
    EXPECT_EQ(mixer.start(voice), i < 8);
  }
  std::array<float, 2> frame;
  mixer.mix(frame);
  EXPECT_GT(frame[0], .68f);
  EXPECT_LT(frame[0], .94f);
  EXPECT_FLOAT_EQ(frame[0], -frame[1]);
  mixer.mix(frame);
  EXPECT_EQ(frame, (std::array<float, 2>{}));
  std::vector<float> a{.02f, -.03f};
  ASSERT_TRUE(mixer.start(a));
  mixer.mix(frame);
  EXPECT_EQ(frame, (std::array{.02f, -.03f}));
}

class DoorPlayback : public testing::Test {
protected:
  void SetUp() override {
    ASSERT_EQ(SDL_WasInit(SDL_INIT_AUDIO), 0u);
    ASSERT_TRUE(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy",
                                        SDL_HINT_OVERRIDE));
  }
  void TearDown() override { SDL_ResetHint(SDL_HINT_AUDIO_DRIVER); }
};

TEST_F(DoorPlayback, OwnsItsStreamAndReleasesTheLastAudioReference) {
  {
    DoorAudio audio;
    ASSERT_TRUE(audio.available()) << SDL_GetError();
    ASSERT_STREQ(SDL_GetCurrentAudioDriver(), "dummy");
    audio.play({Kind::Swing, 702, false});
  }
  EXPECT_EQ(SDL_WasInit(SDL_INIT_AUDIO), 0u);
}

TEST_F(DoorPlayback, OnlyReleasesItsOwnAudioReference) {
  ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_AUDIO)) << SDL_GetError();
  ASSERT_STREQ(SDL_GetCurrentAudioDriver(), "dummy");
  {
    DoorAudio audio;
    ASSERT_TRUE(audio.available()) << SDL_GetError();
    for (int i = 0; i < 4; ++i)
      for (auto kind : kinds)
        audio.play({kind, 491, true, 1.f, -.3f});
    // Destroy while long voices are still active.
  }
  EXPECT_STREQ(SDL_GetCurrentAudioDriver(), "dummy");
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
  EXPECT_EQ(SDL_WasInit(SDL_INIT_AUDIO), 0u);
}

TEST_F(DoorPlayback, MissingBackendDoesNotPreventPlay) {
  ASSERT_TRUE(SDL_SetHintWithPriority(
      SDL_HINT_AUDIO_DRIVER, "omg-missing-audio-driver", SDL_HINT_OVERRIDE));
  DoorAudio audio;
  ASSERT_FALSE(audio.available());
  audio.play({Kind::Swing});
  EXPECT_EQ(SDL_WasInit(SDL_INIT_AUDIO), 0u);
}

TEST(WeatherAudio, ThunderPropagatesAt343MetresPerSecondAndArrivesInOrder) {
  WeatherAudio sound(WeatherAudioMode::ProceduralOnly);
  WeatherAcousticFrame f{};
  f.lightning = Thunder{686.f, -1.f};
  sound.update(f);
  f.lightning = Thunder{343.f, 1.f};
  sound.update(f);
  audio::Mixer mixer;
  std::vector<float> samples(2 * audio::sampleRate);
  mixer.mix(samples, &sound);
  EXPECT_EQ(energy(samples, 0) + energy(samples, 1), 0.);
  mixer.mix(samples, &sound);
  EXPECT_EQ(energy(samples, 0), 0.);
  EXPECT_NE(samples[1], 0.f);
  EXPECT_GT(energy(samples, 1), 1.);
  mixer.mix(samples, &sound);
  EXPECT_NE(samples[0], 0.f);
  EXPECT_GT(energy(samples, 0), 1.);
  EXPECT_TRUE(std::ranges::all_of(samples, [](float x) { return std::abs(x) < .94f; }));
}

TEST(WeatherAudio, ClosingDoorSuppressesHighBandMoreThanLowBand) {
  auto bands = [](float opening) {
    WeatherAudio sound(WeatherAudioMode::ProceduralOnly);
    WeatherAcousticFrame f{};
    f.rainRate = 41.f;
    f.windSpeed = 17.f;
    f.inside = true;
    f.opening = opening;
    sound.update(f);
    std::vector<float> samples(2 * audio::sampleRate);
    audio::Mixer{}.mix(samples, &sound);
    double lp{}, prev{}, low{}, high{};
    for (std::size_t n = audio::sampleRate; n < samples.size(); n += 2) {
      lp += .027 * (samples[n] - lp);
      low += lp * lp;
      double diff = samples[n] - prev;
      high += diff * diff;
      prev = samples[n];
    }
    return std::pair{high, low};
  };
  auto [closedHigh, closedLow] = bands(0.f);
  auto [openHigh, openLow] = bands(1.f);
  EXPECT_GT(closedLow, .01);
  EXPECT_LT(closedHigh / openHigh, .1 * closedLow / openLow);
  EXPECT_GT(openLow, closedLow);
}

TEST(WeatherAudio, SharedMixerIsIndependentOfCallbackSize) {
  WeatherAudio a(WeatherAudioMode::ProceduralOnly), b(WeatherAudioMode::ProceduralOnly);
  WeatherAcousticFrame f{};
  f.rainRate = 45.f;
  f.windSpeed = 18.f;
  f.hailRate = 15.f;
  f.wiping = f.cabin = true;
  f.lightning = Thunder{22.f, -.44f};
  a.update(f);
  b.update(f);
  audio::Mixer ma, mb;
  auto clip = synthesize({Kind::Latch, 11, true});
  auto copy = clip;
  ASSERT_TRUE(ma.start(clip));
  ASSERT_TRUE(mb.start(copy));
  std::vector<float> x(48000), y(48000);
  ma.mix(x, &a);
  for (auto rest = std::span(y); !rest.empty();) {
    auto count = std::min<std::size_t>(rest.size(), 434);
    mb.mix(rest.first(count), &b);
    rest = rest.subspan(count);
  }
  EXPECT_EQ(x, y);
  EXPECT_GT(energy(x, 0), 1.);
  EXPECT_TRUE(std::ranges::all_of(x, [](float v) { return std::abs(v) < .94f; }));
}

#ifdef OMG_TEST_WEATHER_DIR
TEST(WeatherAudio, HybridFlashWaitsForTheWavefront) {
  WeatherAudio track(WeatherAudioMode::HybridFoley, OMG_TEST_WEATHER_DIR);
  WeatherAcousticFrame frame;
  frame.lightning = Thunder{1372.f, .68f};
  track.update(frame);
  std::vector<float> samples(2 * 5 * audio::sampleRate);
  audio::Mixer mix;
  mix.mix(samples, &track);
  auto first = std::ranges::find_if(samples, [](float x) { return std::abs(x) > 1.e-6f; });
  auto arrival = (first - samples.begin()) / 2;
  EXPECT_GE(arrival, 192000);
  EXPECT_LT(arrival, 192240);
  EXPECT_GT(energy(samples, 1), 4. * energy(samples, 0));
  EXPECT_TRUE(std::ranges::all_of(samples, [](float x) { return std::abs(x) < .94f; }));
}
#endif

class WeatherAudioFiles : public testing::Test {
protected:
  std::filesystem::path dir;
  void SetUp() override {
    dir = std::filesystem::temp_directory_path() /
          ("omg-weather-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(std::filesystem::create_directory(dir));
  }
  void TearDown() override { std::filesystem::remove_all(dir); }
};

TEST_F(WeatherAudioFiles, CorruptManifestOrWrongRateFailsBeforePlayback) {
  auto load = [&] { WeatherAudio track(WeatherAudioMode::HybridFoley, dir); };
  std::ofstream(dir / "manifest.json") << "{\"sample_rate\": 48000,";
  EXPECT_THROW(load(), std::runtime_error);
  std::ofstream manifest(dir / "manifest.json");
  manifest << R"({"model":"fixture","revision":"test","license":"test","sample_rate":48000,"stems":[)"
           << R"({"file":"rain_asphalt_bed.wav","loop":true,"prompt":"test","seed":12,"crc32":0,"rms_dbfs":-20,"peak_dbfs":-3})";
  for (int i = 1; i < 11; ++i) manifest << ",{}";
  manifest << "]}\n";
  manifest.close();
  std::string header("RIFF\x24\x70\x17\0WAVEfmt \x10\0\0\0\1\0\2\0\x44\xac\0\0"
                     "\x10\xb1\2\0\4\0\x10\0" "data\0\x70\x17\0", 44);
  std::ofstream(dir / "rain_asphalt_bed.wav", std::ios::binary)
      << header << std::string(8 * 48000 * 4, '\0');
  try {
    load();
    FAIL() << "Expected wrong rate failure";
  } catch (const std::runtime_error &error) {
    EXPECT_NE(std::string(error.what()).find("48 kHz"), std::string::npos);
  }
}

TEST_F(WeatherAudioFiles, OfflinePcmIsDeterministicAndPreservesFlashDelay) {
  WeatherAcousticFrame f{};
  f.lightning = Thunder{343.f, 0.f};
  auto capture = [&](const char *file) {
    captureWeatherAudio(dir / file, {}, f, WeatherDemo::Scene);
    std::ifstream in(dir / file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
  };
  auto pcm = capture("first.wav");
  ASSERT_EQ(pcm.size(), 12u * 48000u * 4u + 44u);
  EXPECT_EQ(pcm.substr(0, 4), "RIFF");
  EXPECT_EQ(pcm.substr(22, 6), std::string("\2\0\x80\xbb\0\0", 6));
  EXPECT_EQ(pcm.find_first_not_of('\0', 44), 44u + 48000u * 4u);
  EXPECT_TRUE(pcm == capture("second.wav"));
  EXPECT_THROW(capture("first.wav"), std::ios_base::failure);
}
} // namespace
} // namespace omg::city::home
