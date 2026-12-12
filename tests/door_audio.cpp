#include "game/runtime/door_audio.hpp"
#include "game/runtime/door_audio_mix.hpp"
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <array>
#include <cmath>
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
} // namespace
} // namespace omg::city::home
