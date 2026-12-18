#include "game/industrial/view.hpp"
#include "engine/architecture/power_site.hpp"
#include "game/industrial/civic_models.hpp"
#include "game/industrial/global_models.hpp"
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
  auto &campus = game.campus;
  auto ground = city::surveySurface(s);
  // Cut the two engineered pads into the visual survey. The original
  // elevation grid remains the datum for the through road and bus.
  for (auto &v : ground->vertices) {
    auto q = campus.source.local(Point(v.position));
    if (q.x < -168 && q.x > -264 && q.y > -43 && q.y <= 18)
      v.position.z = float(campus.source.frame.origin.z - .25);
    if (q.x < -44 && q.x > -283 && q.y > 18 && q.y < 82) {
      double cut = .17;
      if (auto i = game.field.branch(q);
          i && q.y >= 40 && q.y < 78 &&
          std::abs(q.x - game.field.routes[*i].portal.x) < 11)
        cut = 7.;
      v.position.z = float(campus.source.frame.origin.z - cut);
    }
    if (q.y >= -4.45 && q.y <= 56.75 &&
        ((q.x > -28.65 && q.x < 28.65) || (q.x > 37.35 && q.x < 112.65)))
      v.position.z = float(campus.source.frame.origin.z - .112);
  }
  ground->finalize();
  models.cityMeshes.push_back(ground);
  models.planting = city::plantStreets(s);
  std::erase_if(models.planting.trees, [&](auto &tree) {
    Point spot = campus.source.local(Point(tree.transform[3]));
    if (spot.x < -176 && spot.x > -256 && spot.y > -33 && spot.y <= 19)
      return true;
    if (spot.x < -27 && spot.x > -282 && spot.y > 19 && spot.y < 81)
      return true;
    if (campus.paved(campus.source.local(Point(tree.transform[3]))))
      return true;
    for (auto &room : game.site.rooms) {
      auto p = room.local(Point(tree.transform[3]));
      if (std::abs(p.x) < room.width * .5 + 1 && p.y >= -room.approach - 1 &&
          p.y < 0)
        return true;
    }
    return false;
  });
  for (auto q : campus.greenBuffer) {
    auto m =
        glm::translate(glm::mat4(1), glm::vec3(campus.world(q) - .114 * Z));
    models.planting.trees.push_back(
        {glm::scale(glm::rotate(m, 1.5707963f, glm::vec3(1, 0, 0)),
                    glm::vec3(.647)),
         false});
  }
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
               float aspect, bool overview) {
  using MaterialModel = Material::Model;
  frame.setDepthPost(true);
  frame.draws.clear();
  frame.lights.clear();
  frame.volumes.clear();
  auto &s = game.state();
  auto eye = game.eye();
  auto forward = game.facing();
  auto up = s.rider ? game.vehicle().axes[2] : V(0, 0, 1);
  auto &campus = game.campus;
  if (overview) {
    eye = campus.source.frame.world({68, -46, 68});
    forward = glm::normalize(campus.world({42, 19}) - eye);
    up = Z;
  }
  frame.eyeWorld = {};
  auto projection = glm::perspectiveRH_ZO(overview ? 1.036f : 1.06f, aspect,
                                          overview ? .87f : .049f, 1450.f);
  projection[1][1] *= -1;
  frame.viewProjection =
      projection *
      glm::lookAtRH(glm::vec3{}, glm::vec3(forward), glm::vec3(up));
  frame.sky = {0, 0, 1, -1};
  frame.fog = {.62, .72, .84, 0};
  frame.clear = {.36, .59, .82};
  frame.exposure = 1.16f;
  auto sun = glm::normalize(glm::vec3(-4, -3, 7));
  float radius = overview ? 117.f : 29.f;
  auto shadow = glm::orthoRH_ZO(-radius, radius, -radius, radius, .3f,
                                overview ? 391.f : 140.f);
  shadow[1][1] *= -1;
  frame.light = {sun,
                 shadow * glm::lookAtRH(sun * (overview ? 161.f : 75.f),
                                        glm::vec3{}, glm::vec3{0, 0, 1}),
                 {1, .93, .84},
                 3.9};
  frame.visible = frame.culled = 0;
  double daylight =
      game.inField() ? game.field.daylight(game.position(), s.lift) : 1.;
  frame.light.intensity *= float(daylight);
  if (daylight < 1.) {
    frame.fog =
        glm::mix(glm::vec4(.063, .064, .074, .007), frame.fog, float(daylight));
    frame.clear = glm::vec3(frame.fog) * .16f;
    if (daylight == 0)
      frame.sky = {0, 0, 0, -1};
  }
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
  auto emit = [&](V pos, double intensity, double range) {
    auto p = glm::vec3(pos - eye);
    frame.lights.push_back(
        {{p, float(range)},
         {1, .957, .87, float(intensity)},
         {1, 0, 0, -2},
         {float(range), float(range), p.z - float(range), p.z + .35f}});
    frame.volumes.emplace_back();
  };
  using enum industry::Machine;
  auto localYard = transform(campus.source.frame);
  if (models.transit && game.inField() && game.position().x < -110 &&
      daylight > 0) {
    auto &m = *models.transit;
    auto root = transform(game.cityFrame());
    draw(m.siding, root);
    if (game.position().x < -230)
      draw(m.land, root);
    auto &freight = s.chain.rail;
    auto &n = game.network;
    auto t =
        transport::service(n.line(transport::Service::Freight), freight.tick);
    double u =
        std::lerp(n.mineX, n.warehouseX, t.leg ? 1 - t.fraction : t.fraction);
    draw(m.locomotive, root * transform(transport::freightPose(u)));
    for (int k = 0; k < 4; k++) {
      auto car = root * transform(transport::freightPose(u - 16.5 - 13.65 * k));
      draw(k == 3 ? m.flat : m.hopper, car);
      if (k < 3 && freight.load)
        draw(m.ore, car);
    }
  }
  if (!models.road.empty()) {
    auto &field = game.field;
    auto pos = game.position();
    auto shine = [&](V p, double strength, double range, Color color) {
      emit(campus.source.frame.world(p), strength, range);
      frame.lights.back().colorIntensity = {color, float(strength)};
    };
    auto local = architecture::powerSite::local(pos);
    if (!models.stationShell.empty() && daylight > 0 &&
        std::abs(local.x) < 75 && local.y > -12) {
      auto station = localYard * move({architecture::powerSite::origin, 0}) *
                     glm::rotate(M(1), pi, Z);
      draw(models.stationShell, station);
      draw(models.switchyard, station);
      draw(models.freight, station);
      if (local.y > -4) {
        draw(models.turbine, station);
        draw(models.pump, station);
        draw(models.beacon[s.controls.pumpFault], station);
        draw(models.controlRoom, station);
        draw(models.scada[game.power().balance.state != energy::State::Normal],
             station);
      }
      if (game.atPower()) {
        auto lum = [&](V p, double intensity, double range, Color color) {
          shine(V(architecture::powerSite::origin - Point(p), p.z), intensity,
                range, color);
        };
        for (double y : {22., 28., 36., 43.})
          for (double x : {-18., -8.})
            lum({x, y, 8.64}, 90., 14., {1, .89, .716});
        for (double x : {-8., -3.})
          for (double y : {37., 42.})
            lum({x, y, 4.07}, 16., 7., {.796, .907, 1.});
        lum({-3.42, 26.8, 3.48}, 12., 5., {1, .737, .422});
        lum({-10.4, 24, 4.5}, 19., 7., {.51, .827, 1.});
        lum({-3.1, 18.33, 5.08}, 39., 9., {1., .808, .612});
        lum({18.66, 12.31, 7.68}, 141., 13., {1., .9, .77});
        draw(models.road, localYard);
        return;
      }
    }
    auto selected = field.branch(pos);
    if (daylight > 0)
      draw(models.road, localYard);
    for (unsigned i = 0; i < 4; i++) {
      auto &c = field.routes[i];
      bool here = selected == i;
      if (!here && (daylight == 0 || std::abs(pos.x - c.portal.x) > 95))
        continue;
      auto root = localYard * move(c.portal);
      draw(models.rock[i], root);
      double y = pos.y - c.portal.y;
      if (i == 3) {
        draw(models.head, root);
        draw(models.equipmentModels.at(industry::Machine::Transformer),
             root * move({-12.5, -6.62, 0.}));
        draw(models.equipmentModels.at(industry::Machine::Cabinet),
             root * move({-13.2, -4.24, 0.}));
        auto &task = s.line.jobs.task;
        bool miner = task.owner == employment::Occupation::Miner;
        bool hauling = miner && task.stage == employment::Stage::Running;
        double run =
            hauling ? y + 3.55
            : miner && (task.stage == employment::Stage::AwaitingInspection ||
                        task.stage == employment::Stage::Settled)
                ? -3.
                : 29.4;
        auto cart = root * move({0, run, c.floor({0, run})}) *
                    glm::rotate(M(1), run > 4 && run < 29 ? -.142 : 0., X);
        draw(models.cart, cart);
        if (hauling ||
            (miner && task.stage == employment::Stage::AwaitingInspection))
          draw(models.ore, cart);
      }
      if (here && y > 0) {
        shine(c.portal + V(0, y, c.floor({0, y}) + 1.96), 8., 10.,
              {1, .847, .637});
        if (i == 3) {
          for (double a = 3.6; a < 35; a += 2.56)
            shine(c.portal + V(.51, a, c.floor({0, a}) + 3.64), 16, 6.9,
                  {1, .789, .536});
        } else {
          for (int j = 0; j < 5; j++) {
            double a = 11.5 + j * 4.65;
            double x = (j % 2 ? -1. : 1.) * (i == 2 ? 1.23 : 2.54);
            shine(c.portal + V(x, a, c.floor({x, a}) + (j % 2 ? 2.9 : 1.367)),
                  i == 2   ? 57
                  : i == 0 ? 35
                           : 48,
                  11.,
                  i == 1  ? Color(.315, .819, .962)
                  : j % 2 ? Color(.59, .764, 1.)
                          : Color(1., .641, .328));
          }
        }
      }
    }
    auto &lab = field.lab;
    if (!selected || daylight > 0) {
      auto root = localYard * move(lab.lobby);
      if (daylight > 0)
        draw(models.institute, root);
      for (int level = -2; level <= 5; level++) {
        if (level <= 0 || std::abs(level - s.lift.level) <= 1 ||
            level == s.lift.target)
          draw(models.levels[level + 2], root * move(Z * lab.z(level)));
      }
      for (int i = -2; i <= 5; i++)
        if (i != s.lift.level || s.lift.moving())
          draw(models.liftDoor, root * move(Z * lab.z(i)));
      draw(models.liftCar, root * move(Z * s.lift.height));
      if (s.lift.level == 1) {
        for (double y : {6., 16.})
          draw(models.car, root * move({-7., y, lab.z(1)}));
      } else if (s.lift.level == 2) {
        auto arm = industry::forward({.1, .413, 1.04, .43, 1.21, 0.});
        for (unsigned j = 0; j < 6; j++)
          draw(models.link[j],
               root * move({-5., 16., lab.z(2)}) * arm.links[j]);
      } else if (s.lift.level == 4) {
        auto &task = s.line.jobs.task;
        int mode = task.owner != employment::Occupation::LabResearcher ? 0
                   : task.stage == employment::Stage::Settled          ? 2
                   : s.miscalibrated                                   ? 1
                                                                       : 0;
        draw(models.report[mode], root * move(Z * lab.z(4)));
        for (double x : {-8., 8.})
          draw(models.equipmentModels.at(industry::Machine::Refrigeration),
               root * move({x, 17., lab.z(4)}));
      } else if (s.lift.level == 5) {
        for (double x : {-2., 2.})
          draw(models.equipmentModels.at(industry::Machine::Cabinet),
               root * move({x, 22., lab.z(5)}));
      }
      if (!selected && game.inField()) {
        // The plaza sees the front bays on three floors. Inside, light the
        // occupied floor and lift instead (9 or 13 of 16 local lights).
        if (pos.y < lab.lobby.y && s.lift.level == 0) {
          for (int floor = -2; floor <= 0; floor++)
            for (double x : {-4.6, 5.1, 8.64})
              shine(lab.lobby + V(x, 2.29, lab.z(floor) + 3.15), 23., 5.2,
                    {1, .699, .411});
        } else {
          shine(lab.lobby + V(0, 9.4, s.lift.height + 2.32), 4., 3., {1, 1, 1});
          for (double x : {-3.32, 3.32})
            for (double y : {3., 7., 11., 15., 19., 21.56}) {
              bool high = s.lift.level == 3;
              shine(lab.lobby + V(x, y, s.lift.height + (high ? 7.16 : 3.735)),
                    high ? 58 : 15., high ? 13. : 7.3, {.859, .943, 1});
            }
        }
      }
    }
    if (daylight == 0)
      return;
  }
  auto light = [&](V p, double intensity, double range) {
    // Campus and survey use independent rooms. Submit only the occupied
    // district.
    if (!game.inField())
      emit(p, intensity, range);
  };
  draw(models.campusYard, localYard);
  for (auto &unit : campus.outdoor)
    draw(models.equipmentModels.at(unit.type), localYard * move({unit.at, 0}));
  for (double y : {7.814, 10.6, 13.396, 16.12})
    draw(models.car, localYard * move({21, y, 0}));
  auto q = campus.source.local(Point(eye));
  auto op = industry::operation(s.line);
  bool inside = false;
  for (auto &h : campus.halls) {
    auto location = h.local(q);
    auto root = localYard * move({h.entrance, 0}) *
                glm::rotate(M(1), h.direction < 0 ? pi : 0., Z);
    if (h.program != architecture::Program::Welding) {
      draw(models.halls[unsigned(h.program)], root);
      if (std::abs(location.x) < h.width / 2 + 1 && location.y >= -1.8 &&
          location.y <= h.depth) {
        inside = true;
        for (double side : {-.236, .236})
          for (double station : {.186, .473, .814}) {
            auto source = h.yard({h.width * side, h.depth * station});
            light(campus.world(source) + Z * (h.height - 1.61),
                  s.line.service.power &&
                          !(s.line.service.regional &
                            employment::bit(employment::PauseReason::Power))
                      ? 1.05 * h.height * h.height
                      : 2.,
                  h.height * 1.43);
          }
      }
    }
    if (overview || glm::distance(location, Point(0, h.depth * .5)) > 49.)
      continue;
    for (auto &unit : h.units) {
      auto t = root * move({unit.at, .017});
      if (unit.type == Station) {
        auto status =
            op == industry::Operation::Fault ||
                    s.line.jobs.task.stage == employment::Stage::Rework
                ? 2
            : op == industry::Operation::Running ? 1
                                                 : 0;
        if (h.program == architecture::Program::Assembly) {
          const auto &task = s.line.jobs.task;
          draw(models.assemblyHmi[status], t);
          if (task.owner == employment::Occupation::AutomotiveAssembler) {
            auto plane =
                t * move({0, .091, 1.405}) * glm::rotate(M(1), -.216, X);
            for (unsigned j = 0; j < task.fasteners; ++j) {
              V start{.836 * (340. / 1024 - .5), -.124,
                      .468 * (.5 - (158. + 84 * j) / 576)};
              draw(models.meter,
                   plane * move(start) *
                       glm::scale(M(1), V{.836 * 610 / 1024, 1, 1.55}));
            }
          }
        } else {
          draw(models.terminal[status],
               t * move(-V(game.site.rooms[1].furniture[5].center, 0)));
        }
        continue;
      }
      if (unit.type == Pallet || unit.type == Tote) {
        draw(models.load[unit.type == Pallet ? 0 : 2], t * move({0, 0, .307}));
        continue;
      }
      draw(models.equipmentModels.at(unit.type), t);
      if (unit.type == Welding) {
        for (double side : {-1., 1.})
          for (double x : {-1.73, 1.73}) {
            auto stand = t * move({x, side * 2.125, 0}) *
                         glm::rotate(M(1), side > 0 ? 0. : pi, Z);
            double turn = (x < 0 ? 1. : -1.) * side * .282;
            if (op == industry::Operation::Running)
              turn += .183 * std::sin(double(s.tick) * .043);
            auto robot =
                industry::forward({turn, .338, 1.28, .05, 1.014, turn});
            for (unsigned i = 0; i < 6; i++)
              draw(models.link[i], stand * robot.links[i]);
            for (double d : {-.15, .15})
              draw(models.finger, stand * robot.links[5] * move({d, 0, .28}));
          }
      }
      if (unit.type == Lift || unit.type == Carrier)
        draw(models.car, t * move({0, 0, .875}));
    }
  }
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
    if (inside)
      continue;
    if (k) {
      for (double x : {-2.7, 2.7})
        for (double y : {2., 6., 10.})
          light(r.frame.world({x, y, 4.692}),
                s.line.service.power &&
                        !(s.line.service.regional &
                          employment::bit(employment::PauseReason::Power))
                    ? 21
                    : 1.,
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
  if (s.line.jobs.task.owner ==
          employment::Occupation::IndustrialRobotOperator &&
      (s.line.stock.reserved || s.line.stock.inProgress ||
       s.line.stock.awaiting || s.line.stock.rework)) {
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
  game.headless = config.headless;
  game.fidelity.quality = world::Quality(config.cityQuality);
  if (!config.headless)
    game.fidelity.observe(time.variableDelta);
  if (config.civilizationReplay)
    game.civicLoop(index);
  else if (config.aviationReplay)
    game.voyageLoop(index);
  else if (config.railReplay)
    game.railLoop(index);
  else if (config.transitReplay)
    game.transitLoop(index);
  else if (config.energyReplay)
    game.energyLoop(index);
  else if (config.undergroundReplay)
    game.explore(index);
  else if (config.campusReplay)
    game.walkthrough(index);
  else if (config.industrialReplay)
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
  if ((game.inField() || (game.nearest() == 1 && !game.state().rider &&
                          game.position().x < -12.)) &&
      models.road.empty()) {
    models.tunnels(game.field);
    models.laboratory(game.field.lab);
  }
  if (game.inField() &&
      std::abs(game.position().x - architecture::powerSite::origin.x) < 65 &&
      game.position().y < 32 && models.stationShell.empty()) {
    models.powerStation();
    models.stockyard();
    auto count = [](const Model &m) {
      std::uint64_t n = 0;
      for (auto &p : m)
        n += p.mesh->indices.size() / 3;
      return n;
    };
    std::clog << "[Plant meshes] shell=" << count(models.stationShell)
              << " yard=" << count(models.switchyard)
              << " train=" << count(models.turbine)
              << " control=" << count(models.controlRoom)
              << " pump=" << count(models.pump)
              << " freight=" << count(models.freight) << '\n';
  }
  bool map =
      game.downtown() && (game.mapOpen || (config.transitReplay && index == 0));
  if (!models.transit &&
      (game.downtown() || (game.inField() && game.position().x < -110 &&
                           game.position().y >= 24 && game.position().y < 28)))
    models.transit = std::make_unique<TransitModels>(game.network);
  if (models.transit)
    models.transit->beginStream(game.fidelity.budget());
  if (game.downtown()) {
    auto rail = game.state().journey.aboard;
    auto q = game.terminalPoint();
    bool global = game.state().voyage.aboard() ||
                  (game.urban().x > game.network.span &&
                   rail == transport::Train::None && (q.x > 446 || q.y > 166));
    if (game.inWaterfront()) {
      if (!models.civic)
        models.civic = std::make_shared<CivicModels>();
      drawCivic(f, game, models, aspect);
    } else if (global) {
      if (!models.global)
        models.global = std::make_shared<GlobalModels>();
      if (!models.transit->rail)
        models.transit->rail = std::make_shared<RailModels>();
      drawGlobal(f, game, models, aspect);
    } else {
      if (rail != transport::Train::None ||
          (game.depth() > -.1 && std::abs(game.terminalPoint().x) < 375 &&
           game.urban().y < -35)) {
        if (!models.transit->rail)
          models.transit->rail = std::make_shared<RailModels>();
        game.railReady(rail, 32);
      }
      drawDistrict(f, game, models, aspect, map);
    }
    // A train or a bus may be submitted after the station it serves.
    // Complete opaque depth first, then composite glazing from back to front.
    auto glassBegin = std::stable_partition(
        f.draws.begin(), f.draws.end(),
        [](const Draw &d) { return !d.material.blended(); });
    std::ranges::stable_sort(
        glassBegin, f.draws.end(), std::greater{}, [](const Draw &d) {
          auto &b = d.mesh->bounds;
          auto v = d.model * glm::vec4(.5f * (b.minimum + b.maximum), 1.f);
          return glm::dot(v, v);
        });
  } else {
    f.shadows = true;
    drawScene(f, game, models, aspect, config.campusReplay && index == 0);
  }
  auto [width, height] = w.pixels();
  if (game.showReceipts &&
      employment::waterfront(game.state().line.jobs.task.owner) &&
      !config.hideHud)
    f.overlay = careers(game, width, height);
  else if (game.inWaterfront() && game.tradeMap && !config.hideHud)
    f.overlay = atlas(game, width, height);
  else if (map && !config.hideHud)
    f.overlay = transitMap(game.network, f.viewProjection, width, height);
  else if (!config.civilizationReplay &&
           (!config.aviationReplay || index == 7) &&
           (!config.railReplay || index == 7) &&
           (!config.transitReplay || index == 0 || index == 7) &&
           (!config.energyReplay || index >= 3) && !config.hideHud &&
           (!config.undergroundReplay || index == 7) &&
           (!config.campusReplay || index == 3 || index == 7))
    f.overlay = hud(game, width, height);
  else
    f.overlay.reset();
  if (config.headless) {
    std::uint64_t visible = 0, shadow = 0;
    for (auto &d : f.draws) {
      auto triangles = d.count / 3u * (d.instances ? d.instances->size() : 1u);
      if (d.visible)
        visible += triangles;
      if (d.castsShadow)
        shadow += triangles;
    }
    std::clog << "[Geometry] frame=" << index
              << " visible_triangles=" << visible
              << " shadow_triangles=" << shadow << '\n';
  }
  if (config.headless)
    std::clog << std::format("[Industrial] frame={} visible={} culled={}\n",
                             index, f.visible, f.culled);
}
} // namespace omg::industrial
