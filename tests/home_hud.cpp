#include "game/runtime/home_hud.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <limits>

namespace omg::city::home {
namespace {
HudInfo example() {
  return {.width = 960,
          .height = 640,
          .building = 123456789,
          .purpose = Purpose::Living,
          .inside = true,
          .persistent = true,
          .floor = 1,
          .floors = 3,
          .hour = 15.751,
          .celsius = 22.52,
          .humidity = .423,
          .co2 = 455.23,
          .target = Target::Door,
          .powered = true,
          .lit = true};
}
size_t validate(const HudInfo &info, const Overlay &frame) {
  size_t pixels{};
  for (auto &p : frame.patches) {
    EXPECT_GT(p.width, 0u);
    EXPECT_GT(p.height, 0u);
    EXPECT_LE(size_t(p.x) + p.width, info.width);
    EXPECT_LE(size_t(p.y) + p.height, info.height);
    EXPECT_EQ(p.pixels.size(), size_t(p.width) * p.height);
    EXPECT_TRUE(
        std::ranges::any_of(p.pixels, [](auto c) { return (c >> 24) > 128; }));
    pixels += p.pixels.size();
  }
  EXPECT_LE(pixels, Overlay::maxPixels);
  return pixels;
}
TEST(HomeHud, SparseReadOnlyPatchesAndRoundedCache) {
  auto state = example();
  Hud hud;
  auto frame = hud.draw(state);
  ASSERT_NE(frame, nullptr);
  EXPECT_LT(validate(state, *frame), size_t(state.width) * state.height / 10);
  ASSERT_EQ(frame->patches.size(), 5u);
  auto &mark = frame->patches[3];
  EXPECT_EQ(mark.x + mark.width / 2, state.width / 2);
  EXPECT_EQ(mark.y + mark.height / 2, state.height / 2);
  auto rgba = mark.pixels.at((mark.height / 2) * mark.width + mark.width / 2);
  // Jade reticle, straight alpha and R in the low byte.
  EXPECT_EQ(rgba, 0xffc8ed8cU);
  state.hour += .001;
  state.celsius += .01;
  state.humidity += .001;
  state.co2 += .1;
  EXPECT_EQ(frame, hud.draw(state));
  auto old = frame->patches.back().pixels;
  state.open = true;
  auto opened = hud.draw(state);
  ASSERT_NE(frame, opened);
  EXPECT_NE(old, opened->patches.back().pixels);
  EXPECT_EQ(frame->patches.back().pixels, old);
  auto weather = opened->patches.at(1).pixels;
  state.co2 += 2.;
  EXPECT_NE(weather, hud.draw(state)->patches.at(1).pixels);
}
TEST(HomeHud, NarrowViewKeepsThePrimaryDoorActionWhenHintsCompete) {
  auto state = example();
  Hud hud;
  state.height = 302;
  state.canBolt = true;
  for (auto width : {320u, 401u, 432u, 501u, 640u}) {
    state.width = width;
    for (bool viewer : {false, true})
      for (bool locked : {false, true}) {
        state.viewer = viewer;
        state.locked = locked;
        auto frame = hud.draw(state);
        validate(state, *frame);
        ASSERT_FALSE(frame->patches.empty());
        auto &action = frame->patches.back();
        EXPECT_LE(action.width, width);
        EXPECT_EQ(action.x, (width - action.width) / 2);
        EXPECT_GT(action.y, state.height / 2);
        EXPECT_GT(action.width, 70u);
      }
  }
}

TEST(HomeHud, ViewerHintRequiresAClosedDoorOnTheInside) {
  auto state = example();
  Hud hud;
  auto plain = hud.draw(state);
  state.viewer = true;
  auto active = hud.draw(state);
  ASSERT_NE(active, plain);
  EXPECT_NE(active->patches.back().pixels, plain->patches.back().pixels);
  state.inside = false;
  auto outside = hud.draw(state);
  state.viewer = false;
  EXPECT_EQ(hud.draw(state), outside);
  state.inside = state.open = true;
  auto opened = hud.draw(state);
  state.viewer = true;
  EXPECT_EQ(hud.draw(state), opened);
}
TEST(HomeHud, TourNeverAdvertisesInteractiveControls) {
  auto state = example();
  state.tour = true;
  Hud hud;
  auto tour = hud.draw(state);
  ASSERT_EQ(tour->patches.size(), 2u);
  state.target = Target::Window;
  state.open = true;
  state.help = true;
  state.lit = false;
  EXPECT_EQ(tour, hud.draw(state));
  state.tour = false;
  auto help = hud.draw(state);
  ASSERT_EQ(help->patches.size(), 3u);
  EXPECT_GT(help->patches.back().height, help->patches.front().height * 4);
  state.help = false;
  state.cutaway = true;
  auto section = hud.draw(state);
  ASSERT_EQ(section->patches.size(), 3u);
  state.floor = 2;
  EXPECT_NE(section->patches.front().pixels,
            hud.draw(state)->patches.front().pixels);
}
TEST(HomeHud, ResizesNoticesAndDegenerateFramesRespectUploadBudget) {
  auto state = example();
  Hud hud;
  for (auto [width, height] : {std::pair{0u, 0u},
                               {1u, 200u},
                               {16u, 16u},
                               {97u, 168u},
                               {320u, 240u},
                               {640u, 360u},
                               {960u, 640u},
                               {1280u, 720u},
                               {1920u, 1080u},
                               {3840u, 2160u},
                               {7680u, 4320u}}) {
    state.width = width;
    state.height = height;
    state.help = false;
    auto normal = hud.draw(state);
    auto count = validate(state, *normal);
    if (width < 12) {
      EXPECT_EQ(count, 0u);
    }
    if (width >= 640) {
      EXPECT_EQ(normal->patches.size(), 5u);
      EXPECT_LT(count, size_t(width) * height / 8);
    }
    state.help = true;
    validate(state, *hud.draw(state));
  }
  state = example();
  state.hour = std::numeric_limits<double>::quiet_NaN();
  state.celsius = std::numeric_limits<double>::infinity();
  state.co2 = std::numeric_limits<double>::max();
  for (auto notice : {HudInfo::Notice::Saved, HudInfo::Notice::Recovered,
                      HudInfo::Notice::NoSlot, HudInfo::Notice::Loaded,
                      HudInfo::Notice::Blocked, HudInfo::Notice::SaveFailed}) {
    state.notice = notice;
    validate(state, *hud.draw(state));
  }
}
} // namespace
} // namespace omg::city::home
