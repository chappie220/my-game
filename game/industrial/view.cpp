#include "game/industrial/view.hpp"
#include "game/runtime/settlement_landscape.hpp"
#include <format>
#include <iostream>
#include <numbers>
namespace omg::industrial {
namespace {
using M = glm::dmat4;
M move(V p) { return glm::translate(M(1), p); }
M transform(transport::Frame f) { return move(f.origin) * M(f.axes); }
} // namespace
View::View(const RuntimeConfig &c)
    : config(c), game(c.worldSave), models(game) {
  auto &s = game.survey;
  models.cityMeshes.push_back(city::surveySurface(s));
  models.planting = city::plantStreets(s);
  std::erase_if(models.planting.trees, [&](auto &tree) {
    for (auto &room : game.site.rooms) {
      auto p = room.local(Point(tree.transform[3]));
      if (std::abs(p.x) < room.width * .5 + 1 && p.y >= -room.approach - 1 &&
          p.y < 0)
        return true;
    }
    return false;
  });
  auto add = [&](Mesh &mesh) {
    if (!mesh.indices.empty())
      models.cityMeshes.push_back(std::make_shared<Mesh>(std::move(mesh)));
  };
  add(s.pavement.streets);
  add(s.pavement.junctions);
  add(s.pavement.sidewalks);
  for (auto &b : s.buildings)
    if (b.id != game.site.rooms[0].building &&
        b.id != game.site.rooms[1].building)
      models.cityMeshes.push_back(
          std::make_shared<Mesh>(city::buildingMesh(b, true)));
}
void drawScene(Frame &frame, const Commute &game, const Models &models,
               float aspect) {
  using MaterialModel = Material::Model;
  frame.setDepthPost(true);
  frame.draws.clear();
  frame.lights.clear();
  frame.volumes.clear();
  auto &s = game.state();
  auto eye = game.eye();
  auto forward = game.facing();
  auto up = s.rider ? game.vehicle().axes[2] : V(0, 0, 1);
  frame.eyeWorld = {};
  auto projection = glm::perspectiveRH_ZO(1.06f, aspect, .037f, 1450.f);
  projection[1][1] *= -1;
  frame.viewProjection =
      projection *
      glm::lookAtRH(glm::vec3{}, glm::vec3(forward), glm::vec3(up));
  frame.sky = {0, 0, 1, -1};
  frame.fog = {.62, .72, .84, 0};
  frame.clear = {.36, .59, .82};
  frame.exposure = 1.16f;
  auto sun = glm::normalize(glm::vec3(-4, -3, 7));
  auto shadow = glm::orthoRH_ZO(-29.f, 29.f, -29.f, 29.f, .3f, 140.f);
  shadow[1][1] *= -1;
  frame.light = {sun,
                 shadow *
                     glm::lookAtRH(sun * 75.f, glm::vec3{}, glm::vec3{0, 0, 1}),
                 {1, .93, .84},
                 3.9};
  frame.visible = frame.culled = 0;
  auto submit = [&](const Part &mesh, M world, Material material) {
    auto mat = glm::mat4(move(-eye) * world);
    bool show = intersectsFrustum(mesh->bounds, frame.viewProjection * mat);
    bool cast =
        material.model != MaterialModel::Glass &&
        intersectsFrustum(mesh->bounds, frame.light.shadowViewProjection * mat);
    if (show)
      ++frame.visible;
    else
      ++frame.culled;
    if (show || cast)
      frame.draws.push_back(
          {mesh, 0, unsigned(mesh->indices.size()), show, cast, mat, material});
  };
  auto draw = [&](const Model &model, M world) {
    for (auto &piece : model)
      submit(piece.mesh, world, piece.material);
  };
  for (auto &m : models.cityMeshes)
    submit(m, M(1), {});
  city::Planting trees;
  for (auto tree : models.planting.trees) {
    tree.transform[3] = glm::vec4(V(tree.transform[3]) - eye, 1.);
    trees.trees.push_back(tree);
  }
  trees.draw(frame);
  auto light = [&](V pos, double intensity, double range) {
    auto p = glm::vec3(pos - eye);
    frame.lights.push_back(
        {{p, float(range)},
         {1, .957, .87, float(intensity)},
         {1, 0, 0, -2},
         {float(range), float(range), p.z - float(range), p.z + .35f}});
    frame.volumes.emplace_back();
  };
  for (int k = 0; k < 2; k++) {
    auto &r = game.site.rooms[k];
    auto local = transform(r.frame);
    draw(models.shell[k], local);
    if (!k)
      submit(models.furniture, local,
             Material{.model = MaterialModel::Interior});
    else {
      // The approach sensor retracts the panel before the player
      // crosses the safety perimeter. The intrusion interlock owns motion.
      double distance = glm::distance(r.local(Point(s.feet)), Point(-.4, 5));
      draw(models.gate,
           local *
               move(-.87 * X * (1. - glm::smoothstep(1.44, 2.02, distance))));
      auto &t = s.line.jobs.task;
      bool alarm = s.line.service.fault || t.stage == employment::Stage::Rework;
      draw(models.terminal[alarm ? 2
                           : t.stage == employment::Stage::Running && !t.pauses
                               ? 1
                               : 0],
           local);
      auto plane = local *
                   move(V(r.furniture[5].center, 0) + V{0, .091, 1.405}) *
                   glm::rotate(M(1), -.216, X);
      for (unsigned j = 0; j < 6; j++) {
        double fraction =
            .5 + .5 * s.line.robot.angles[j] / industry::arm[j].limit;
        auto start = V{.836 * (110. / 1024 - .5), -.124,
                       .468 * (.5 - (136. + 58 * j) / 576)};
        draw(models.meter,
             plane * move(start) *
                 glm::scale(M(1), V{.836 * 361 / 1024 * fraction, 1, 1}));
      }
    }
    draw(models.doors[k], local * move({s.open[k] ? -1.75 : 0, .0, 0}));
    draw(models.stops[k], local * move({0, -r.approach, r.rise + .025}));
    if (k) {
      for (double x : {-2.7, 2.7})
        for (double y : {2., 6., 10.})
          light(r.frame.world({x, y, 4.692}), s.line.service.power ? 21 : 1.,
                7.65);
    } else
      for (double y : {1.6, 4.3})
        light(r.frame.world({0, y, 2.77}), 7.5, 4.9);
  }
  auto robotFrame =
      transform(game.site.rooms[1].frame) * move(architecture::base);
  auto pose = industry::forward(s.line.robot.angles);
  for (unsigned i = 0; i < 6; ++i)
    draw(models.link[i], robotFrame * pose.links[i]);
  auto &robot = s.line.robot;
  M wrist = robotFrame * pose.links[5] * move(industry::arm[5].link);
  double jaw = .137 + .035 * (1. - robot.grip());
  for (double side : {-1., 1.})
    draw(models.finger, wrist * move({jaw * side, 0, 0}));
  if (s.line.stock.reserved || s.line.stock.inProgress ||
      s.line.stock.awaiting || s.line.stock.rework) {
    if (robot.holding())
      draw(models.part,
           wrist * glm::rotate(M(1), std::numbers::pi, V(1, 0, 0)));
    else
      draw(models.part,
           robotFrame * move(industry::nest(
                            robot.tick < industry::Robot::pickup ? 0 : 2)));
  }
  for (int side : {-1, 1}) {
    auto batches = side < 0 ? s.line.stock.available : s.line.stock.finished;
    for (unsigned i = 0; i < std::min<std::uint64_t>(18, batches); ++i) {
      auto p = V(side * 4.8, 5.82 + (i / 9) * 2.29 + .71 * (i % 3),
                 .55 + .94 * ((i / 3) % 3));
      draw(models.load[side > 0 ? 2 : i % 3],
           transform(game.site.rooms[1].frame) * move(p));
    }
  }
  auto bus = transform(game.vehicle());
  draw(models.bus, bus);
  draw(models.frontSign[s.bus.leg], bus);
  for (double side : {-1., 1.}) {
    // Two hinged leaves per jamb. The free edge stays in the guide,
    // leaving the wheel arch clear at every point in the opening stroke.
    double fold = transport::foldAngle * s.bus.door();
    double span = transport::halfDoor * .5;
    for (int leaf = 0; leaf < 2; ++leaf) {
      double offset = transport::halfDoor - (leaf + .5) * span * std::cos(fold);
      V center{transport::doorX + side * offset,
               -1.176 + .5 * span * std::sin(fold), 0};
      draw(models.busDoor,
           bus * move(center) *
               glm::rotate(M(1), (leaf ? side : -side) * fold, Z));
    }
    for (double x : transport::axles)
      draw(models.wheel,
           bus * move({x, 1.035 * side, transport::tyreRadius}) *
               glm::rotate(M(1), s.bus.distance / transport::tyreRadius,
                           V(0, 1, 0)));
  }
  for (double x : {-2.64, -.563, 1.531, 3.17})
    light(game.vehicle().world({x, 0, 2.33}), 2.8, 2.34);
}
void View::update(Frame &f, const Window &w, const FrameTiming &time,
                  float aspect, unsigned index) {
  if (config.industrialReplay)
    game.replay(index);
  else {
    const auto &keys = w.input();
    auto down = [&](Key k) { return int(keys.button(k).down); };
    auto input = w.controls();
    pending.forward = input.forward;
    pending.side = input.sideways;
    pending.turn +=
        (down(Key::left) - down(Key::right)) * time.variableDelta * 2.;
    pending.tilt +=
        (down(Key::up) - down(Key::down)) * time.variableDelta * 1.6;
    if (keys.button(MouseButton::left).down) {
      pending.turn -= keys.mouseMotion().x * .003;
      pending.tilt -= keys.mouseMotion().y * .003;
    }
    using enum Command;
    constexpr std::pair<Key, Command> map[] = {{Key::e, Use},
                                               {Key::tab, Career},
                                               {Key::enter, Receipts},
                                               {Key::space, Seat},
                                               {Key::r, Part},
                                               {Key::f, Fixture},
                                               {Key::o, Offset},
                                               {Key::j, Pause},
                                               {Key::x, Abandon},
                                               {Key::g, Power},
                                               {Key::h, Water},
                                               {Key::l, Sewer},
                                               {Key::c, Freight},
                                               {Key::v, Fault},
                                               {Key::leftBracket, Deliver},
                                               {Key::rightBracket, Ship},
                                               {Key::f5, Save},
                                               {Key::f2, Load}};
    for (auto [key, cmd] : map)
      if (keys.button(key).pressed)
        pending.action = cmd;
    for (unsigned i = 0; i < time.fixedSteps; i++) {
      game.step(pending);
      pending.turn = pending.tilt = 0.;
      pending.action = None;
    }
  }
  drawScene(f, game, models, aspect);
  auto [width, height] = w.pixels();
  if (!config.hideHud)
    f.overlay = hud(game, width, height);
  if (config.headless)
    std::clog << std::format("[Industrial] frame={} visible={} culled={}\n",
                             index, f.visible, f.culled);
}
} // namespace omg::industrial
