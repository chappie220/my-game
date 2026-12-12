#include "game/runtime/home_view.hpp"
#include <cstdlib>
#include <gtest/gtest.h>

namespace omg::city::home {
namespace {
TEST(HomeControls, DummyEventsDriveTheRealCameraFocusAndLatchedInput) {
  auto tmp =
      (std::filesystem::temp_directory_path() / "omg-controls-XXXXXX").string();
  ASSERT_NE(mkdtemp(tmp.data()), nullptr);
  struct Cleanup {
    std::filesystem::path dir;
    ~Cleanup() {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  } cleanup{tmp};
  RuntimeConfig options;
  options.homeState = cleanup.dir / "slot";
  options.headless = true;
  Request request;
  request.config = scenario("plain");
  request.config.world.seed = 74821;
  auto s = generate(request);
  Neighborhood game(s, request.config, {}, request.key(),
                    16419026036488439445ULL, options.homeState);
  Tour(game, "peephole").advance(game, 0, 1);
  ASSERT_TRUE(game.viewer());
  auto lens = game.viewer()->lens;
  game.save();
  const auto address = game.start();
  const auto feet = game.session().feet;

  omg::Window window(640, 480, false, true);
  ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
  ASSERT_EQ(SDL_WasInit(SDL_INIT_AUDIO | SDL_INIT_GAMEPAD), 0u);
  window.poll();
  Scene scene;
  auto camera = scene.createCamera({0, 0, 1}, {0, 1, 1});
  Frame frame;
  View view(options, s, request.config, {}, request.key());
  auto update = [&](unsigned steps = 1) {
    window.poll();
    FrameTiming time{};
    time.fixedSteps = steps;
    time.fixedDelta = 1. / 60.;
    time.elapsed = time.variableDelta = steps * time.fixedDelta;
    view.camera(frame, scene, camera, window, time, 4.f / 3.f, 0);
  };
  auto push = [](Uint32 type, SDL_Scancode key = SDL_SCANCODE_UNKNOWN) {
    SDL_Event event{};
    event.type = type;
    if (type == SDL_EVENT_KEY_UP || type == SDL_EVENT_KEY_DOWN)
      event.key.scancode = key;
    else if (type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
             type == SDL_EVENT_MOUSE_BUTTON_UP)
      event.button.button = SDL_BUTTON_RIGHT;
    ASSERT_TRUE(SDL_PushEvent(&event));
  };
  push(SDL_EVENT_WINDOW_FOCUS_GAINED);
  update();
  auto original = frame.eyeWorld;
  EXPECT_EQ(frame.equidistantHalfAngle, 0.f);
  push(SDL_EVENT_MOUSE_BUTTON_DOWN);
  update(7);
  EXPECT_NE(frame.eyeWorld, original);
  EXPECT_EQ(frame.equidistantHalfAngle, 0.f);
  for (int i = 0; i < 5; ++i)
    update(6);
  EXPECT_NEAR(frame.equidistantHalfAngle, glm::radians(63.f), .0001);
  EXPECT_LT(glm::distance(frame.eyeWorld, glm::vec3(lens)), .0001f);
  EXPECT_FALSE(frame.overlay);
  push(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_E);
  update();
  push(SDL_EVENT_WINDOW_FOCUS_LOST);
  update();
  EXPECT_EQ(frame.eyeWorld, original);
  EXPECT_EQ(frame.equidistantHalfAngle, 0.f);
  push(SDL_EVENT_WINDOW_FOCUS_GAINED);
  update(2);
  EXPECT_EQ(frame.eyeWorld, original);
  auto turn = [&] {
    push(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F);
    push(SDL_EVENT_KEY_UP, SDL_SCANCODE_F);
    update(0);
    update(5);
  };
  turn();
  push(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F5);
  push(SDL_EVENT_KEY_UP, SDL_SCANCODE_F5);
  update();
  {
    Neighborhood saved(s, request.config, {}, request.key(), {},
                       options.homeState);
    auto &state = saved.session().homes.at(address);
    EXPECT_TRUE(state.boltTarget);
    EXPECT_GT(state.deadbolt, 0.);
    EXPECT_LT(state.deadbolt, 1.);
  }
  turn();
  update(3);
  // A high-refresh frame may not have a physics tick. Preserve the
  // fractional wheel travel and consume it only once on the next tick.
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.y = 1.5f;
  for (int i = 0; i < 2; ++i) {
    ASSERT_TRUE(SDL_PushEvent(&wheel));
    update(0);
  }
  update(2);
  for (int i = 0; i < 12; ++i)
    update(6);
  push(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F5);
  update();
  auto restoredAngle = [&] {
    Neighborhood saved(s, request.config, {}, request.key(), {},
                       options.homeState);
    EXPECT_EQ(saved.session().feet, feet);
    return saved.session().homes.at(address).targetDegrees[0];
  };
  EXPECT_EQ(restoredAngle(), 30u);
  push(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_E);
  push(SDL_EVENT_KEY_UP, SDL_SCANCODE_E);
  update(0);
  update(3);
  view.finish();
  EXPECT_EQ(restoredAngle(), 0u);
  EXPECT_EQ(SDL_WasInit(SDL_INIT_AUDIO | SDL_INIT_GAMEPAD), 0u);
}
} // namespace
} // namespace omg::city::home
