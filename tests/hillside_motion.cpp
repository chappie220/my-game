#include "game/hillside/motion.hpp"
#include "game/hillside/style.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
using namespace omg::hillside;
using Intent = omg::city::home::Intent;
void check(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void tick(Motion &m, Intent in = {}, int count = 1) {
  while (count-- > 0) {
    m.step(in, 1. / 60);
    check(m.standing(), "invalid player support or penetration");
  }
}
void forward(Motion &m, int count) {
  Intent in;
  in.move.y = 1.;
  tick(m, in, count);
}
void use(Motion &m) {
  Intent in;
  in.use = true;
  tick(m, in);
  tick(m, {}, 60);
}
void bolt(Motion &m) {
  Intent in;
  in.bolt = true;
  tick(m, in);
}
SceneData emptySite() {
  SceneData s;
  s.entryDirection = {0, 1, 0};
  s.portals.push_back({{}, s.entryDirection, 1.13, 2.175, DoorKind::Entry, 0});
  s.terrainHeight = [](double, double) { return 0.; };
  return s;
}
void hinged() {
  auto site = emptySite();
  Motion m(site);
  forward(m, 110);
  check(m.target() == 0 && m.feet().y < -.25, "closed entry is not solid");
  bolt(m);
  check(!m.locked(), "bolt exposed outside");
  use(m);
  auto leaf = m.leaf(0);
  check(m.open(0) == 1. && std::abs(std::cos(leaf.yaw)) < 1e-6,
        "entry failed to rotate");
  forward(m, 6);
  check(std::abs(m.feet().y) < .15, "expected player on threshold");
  use(m);
  tick(m, {}, 60);
  check(m.stats().blockedClosures == 1 && m.open(0) == 1.,
        "swing crushed player instead of backing off");
  forward(m, 48);
  m.lookAt({0, 0, 1.55});
  use(m);
  check(m.open(0) == 0., "entry never latched");
  bolt(m);
  use(m);
  check(m.locked() && m.open(0) == 0., "E bypassed the bolt");
  forward(m, 24);
  auto before = m.feet();
  Intent peek;
  peek.lookThrough = true;
  peek.move.y = 1.;
  peek.use = true;
  tick(m, peek, 10);
  check(m.peeking() && m.eye().y < 0 && m.facing().y < -.99 && m.feet().y == before.y,
        "peephole moved physical player");
  tick(m);
  check(!m.peeking() && m.eye().y > 0 && m.locked(), "peephole release lost state");
  bolt(m);
  check(!m.locked(), "bolt did not release");
}
void sideSlider() {
  auto site = emptySite();
  site.terrace = {-2., -2., 0};
  // A wide lateral slider, with its rail on Y and outward along -X.
  site.portals.push_back({{1.6, -3.25, 0}, {1, 0, 0}, 1.67, 2.18, DoorKind::Terrace, 0});
  Motion m(site);
  m.lookAt({1.6, -3.25, 1.2});
  auto b = m.leaf(1);
  check(m.target() == 1 && b.half.x > .82 && std::abs(std::cos(b.yaw)) < 1e-6,
        "side door inherited front-door constraints");
  Intent wheel;
  wheel.doorNotches = 4;
  tick(m, wheel);
  tick(m, {}, 60);
  auto partial = m.leaf(1);
  check(partial.center.x == b.center.x &&
            std::abs(partial.center.y - b.center.y) > .45 && partial.yaw == b.yaw,
        "slider rotated or lost travel");
  use(m);
  forward(m, 55);
  check(m.feet().x < 1.25, "closed slider wasn't solid");
  use(m);
  forward(m, 6);
  use(m);
  tick(m, {}, 60);
  check(m.stats().blockedClosures == 1 && m.open(1) == 1., "slider crushed player");
  forward(m, 32);
  check(m.feet().x > 2., "open slider acts like a closed wall");
}
void bodies() {
  auto site = emptySite();
  site.props.push_back(
      {{{0, -2.85, .01}, {1., .4, .01}, 0., "yoga_mat", false}, "yoga_mat", 0, 0});
  site.props.push_back(
      {{{0, -1.65, .51}, {1., .20, .51}, std::numbers::pi * .25, "desk", true},
       "desk",
       0,
       0});
  Motion m(site);
  forward(m, 32);
  check(m.feet().y > -2.56 && m.feet().y < -2.25,
        "rotated desk radius or nonblocking mat");
  auto before = m.feet();
  forward(m, 9);
  check(std::abs(m.feet().x - before.x) > .06, "no tangential OBB slide");
  auto wall = emptySite();
  wall.shell.push_back({{0, -1.5, 1.425}, {2., .075, 1.425}, 0., "innerwall", true});
  Motion w(wall);
  Intent sprint;
  sprint.move.y = 1.;
  sprint.run = true;
  for (int i = 0; i < 10; ++i)
    w.step(sprint, .1);
  check(std::abs(w.feet().y + 1.835) < 1e-6 && w.target() == -1,
        "wall tunnelling or operating through a wall");
}
void tours(const std::filesystem::path &weights) {
  auto site = generate(4, weights);
  check(!site.terrain.empty(), "R2 missing");
  for (auto style :
       {StylePack::UrbanModern, StylePack::RuralCabin, StylePack::CoastalVilla}) {
    auto s = site;
    dress(s, style);
    Motion m(s);
    auto last = m.feet();
    bool mid = false, deck = false;
    const auto result = m.travel("return", [&](const Motion &player) {
      auto p = player.feet();
      check(player.standing(), "tick lost support");
      check(std::hypot(p.x - last.x, p.y - last.y) <= 1.82 / 60 + 1e-6 &&
                std::abs(p.z - last.z) < .216,
            "teleport or invalid rise");
      last = p;
      mid |= std::abs(p.z - 1.525) < 1e-7;
      deck |= std::abs(p.z - s.terrace.z) < 1e-7 && std::abs(p.y - s.terrace.y) < .35;
    });
    auto a = m.stats();
    std::cout << "seed=4 style=" << int(style) << " ticks=" << a.ticks
              << " ascended=" << a.climbed << " descended=" << a.descended
              << " doors=" << a.opened << " maxRise=" << a.maxRise
              << " path_m=" << a.pathLength << " terrace=" << deck << '\n';
    check(result && mid && deck && a.opened == 3 && a.climbed == 18 &&
              a.descended == 18 && std::abs(m.feet().z) < 1e-7,
          "failed two-way walk to terrace");
    if (style == StylePack::UrbanModern) {
      Motion view(s);
      check(view.travel("living") && std::abs(view.eye().z - 1.60) < 1e-5,
            "LDK view not at eye level");
      Motion flex(s);
      check(flex.travel("flex") && flex.stats().opened == 2, "flex room inaccessible");
      s.shell.push_back(
          {{s.stair.x, s.stair.y, 2.95}, {1.20, 1.60, .10}, 0., "floor", true, true});
      Motion blocked(s);
      check(!blocked.travel("upstairs") && blocked.stats().climbed < 9,
            "blocked slab opening should fail on real geometry");
    }
  }
}
} // namespace
int main(int argc, char **argv) try {
  if (argc != 2)
    throw std::invalid_argument("expected model directory");
  hinged();
  sideSlider();
  bodies();
  tours(argv[1]);
  std::cout << "PASS hinge, bolt, peephole, slider, blocked closing, OBB, 3 routes and "
               "sealed stair opening\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
