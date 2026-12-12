#include "game/runtime/home_view.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <iostream>

namespace omg::city::home {
namespace {
using V = glm::vec3;
constexpr V up{0, 0, 1};
using Notice = HudInfo::Notice;
} // namespace
View::View(const RuntimeConfig &cfg, const Snapshot &s, const Config &config,
           const Mesh &paths, const std::string &key)
    : game_(s, config, paths, key, cfg.building, cfg.homeState, cfg.hour),
      frames_(cfg.frames), hidden_(cfg.hideHud) {
  auto &session = game_.session();
  if (cfg.route != "fixed") {
    if (session.revision)
      throw std::invalid_argument("a walking itinerary requires a fresh slot");
    route_.emplace(game_, cfg.route);
    if (!cfg.captureAudio.empty())
      track_.emplace(cfg.captureAudio);
  }
  if (!cfg.headless && !route_)
    audio_ = std::make_unique<DoorAudio>();
  if (cfg.cutaway)
    inspect(cfg.cutaway);
  if (session.revision) {
    notice_ = session.recovered ? Notice::Recovered : Notice::Loaded;
    notification_ = 3.;
  }
  auto &p = game_.residence(game_.start()).plan;
  std::cout << std::format(
      "Walk building={} levels={} rooms={} openings={} stairs={} "
      "sequence_ticks={} loaded={} recovered={}\n",
      p.building, p.levels.size(), p.rooms.size(), p.windows.size(),
      p.stairs.size(), route_ ? route_->ticks() : 0, session.revision,
      session.recovered);
}

void View::inspect(unsigned floor) {
  // A positive floor comes from --cutaway and names the selected house.
  // Tab passes zero and inspects the building closest to the player.
  auto id = floor ? game_.start() : game_.nearby();
  if (!id || game_.residence(id).plan.levels.empty()) {
    double best = std::numeric_limits<double>::infinity();
    for (auto &[key, lot] : game_.lots()) {
      auto distance = lot.distance(Point(game_.session().feet));
      if (distance < best && !game_.residence(key).plan.levels.empty()) {
        best = distance;
        id = key;
      }
    }
  }
  auto &p = game_.residence(id).plan;
  auto here = std::ranges::find(p.rooms, game_.room(), &Room::id);
  if (floor > p.levels.size())
    throw std::invalid_argument("cutaway floor above this building");
  floor_ = floor ? floor - 1 : here != p.rooms.end() ? here->floor : 0u;
  inspect_ = id;
  game_.stopPeering();
  intent_ = {};
  wheel_ = 0.;
}
void View::controls(const omg::Window &window, const FrameTiming &time) {
  auto &keys = window.input();
  auto controls = window.controls();
  auto pressed = [&](Key k) { return keys.button(k).pressed; };
  auto down = [&](Key k) { return int(keys.button(k).down); };
  if (pressed(Key::f2))
    hidden_ = !hidden_;
  if (pressed(Key::h)) {
    help_ = !help_;
    hidden_ = false;
  }
  if (pressed(Key::tab)) {
    if (inspect_)
      inspect_ = 0;
    else
      inspect(0);
  }
  if (pressed(Key::f5)) {
    try {
      game_.save();
      notice_ = game_.persistent() ? Notice::Saved : Notice::NoSlot;
    } catch (const std::exception &error) {
      std::cerr << "Home save failed: " << error.what() << '\n';
      notice_ = Notice::SaveFailed;
    }
    notification_ = 2.4;
  }
  auto drag =
      keys.button(MouseButton::left).down ? keys.mouseMotion() : Point2{};
  auto dt = time.variableDelta;
  double yaw =
      (down(Key::left) - down(Key::right)) * dt * 1.93 - drag.x * .0031;
  double pitch = (down(Key::up) - down(Key::down)) * dt * 1.6 - drag.y * .0031;
  if (inspect_) {
    angle_ += yaw;
    tilt_ = std::clamp(tilt_ + pitch, .37, 1.569);
    zoom_ = std::clamp(zoom_ * std::exp(-.097 * keys.mouseWheel().y), .58, 2.1);
    if (pressed(Key::leftBracket) && floor_)
      --floor_;
    if (pressed(Key::rightBracket) &&
        floor_ + 1 < game_.residence(inspect_).plan.levels.size())
      ++floor_;
    return;
  }
  if (!keys.focused()) {
    game_.stopPeering();
    intent_ = {};
    wheel_ = 0.;
    return;
  }
  intent_.turn += yaw;
  intent_.tilt += pitch;
  intent_.move = {controls.sideways, controls.forward};
  intent_.run = down(Key::leftShift) || down(Key::rightShift);
  intent_.use |= pressed(Key::e);
  intent_.bolt |= pressed(Key::f);
  intent_.light |= pressed(Key::l);
  intent_.lookThrough = keys.button(MouseButton::right).down;
  wheel_ = std::clamp(wheel_ + keys.mouseWheel().y, -9., 9.);
  for (unsigned i = 0; i < time.fixedSteps; ++i) {
    auto step = intent_;
    step.doorNotches = int(wheel_);
    wheel_ -= step.doorNotches;
    step.turn /= time.fixedSteps - i;
    step.tilt /= time.fixedSteps - i;
    game_.step(step, time.fixedDelta);
    for (auto &event : game_.events()) {
      if (event.kind == DoorEvent::Kind::Obstructed) {
        notice_ = Notice::Blocked;
        notification_ = 1.15;
      }
      if (audio_)
        audio_->play(localize(event, game_.eye(), game_.session().yaw));
    }
    intent_.turn -= step.turn;
    intent_.tilt -= step.tilt;
    intent_.use = intent_.light = intent_.bolt = false;
  }
}
void View::overlay(Frame &frame, unsigned width, unsigned height) {
  if (hidden_ || game_.peering() > 0.) {
    frame.overlay.reset();
    return;
  }
  auto &weather = game_.weather();
  auto &session = game_.session();
  auto id = inspect_ ? inspect_ : game_.nearby();
  auto &p = game_.residence(id).plan;
  auto a = game_.action();
  HudInfo info;
  info.width = width;
  info.height = height;
  info.building = id ? id : game_.start();
  info.inside = game_.room() != 0;
  info.floors = unsigned(p.levels.size());
  info.floor = inspect_ ? floor_ + 1 : 0;
  info.cutaway = inspect_ != 0;
  info.help = help_;
  info.persistent = game_.persistent();
  info.tour = bool(route_);
  info.hour = weather.hour;
  info.celsius = weather.outside.kelvin - 273.15;
  info.humidity = weather.outside.humidity;
  info.powered = p.powered;
  if (notification_ > 0)
    info.notice = notice_;
  if (!inspect_ && session.homes.contains(id)) {
    auto &state = session.homes.at(id);
    info.target = a.target;
    if (a.target == Target::Door) {
      info.open = state.targetDegrees[a.index] != 0;
      info.degrees = state.targetDegrees[a.index];
      info.viewer = a.index == 0 && game_.viewer().has_value();
      info.canBolt = game_.canTurnBolt(a);
      info.locked = !a.index && state.locked();
    }
    if (a.target == Target::Window)
      info.open = state.windows[a.index];
    for (size_t i = 0; i < p.rooms.size(); ++i) {
      auto &r = p.rooms[i];
      if (r.id != game_.room())
        continue;
      info.floor = r.floor + 1;
      info.purpose = r.purpose;
      info.lit = state.lights[i];
      info.celsius = state.air[i].kelvin - 273.15;
      info.humidity = state.air[i].humidity();
      info.co2 = state.air[i].co2Ppm();
    }
  }
  frame.overlay = hud_.draw(info);
}
void View::camera(Frame &frame, Scene &scene, Entity camera,
                  const omg::Window &window, const FrameTiming &time,
                  float aspect, unsigned index) {
  double before = game_.session().seconds;
  notification_ -= time.elapsed;
  if (route_) {
    Tour::Observer capture;
    if (track_)
      capture = [this](const Neighborhood &g) { track_->tick(g); };
    route_->advance(game_, index, frames_, capture);
  } else
    controls(window, time);
  elapsed_ = game_.session().seconds - before;
  auto &pose = scene.transform(camera);
  auto &lens = *scene.entities().get<Camera>(camera);
  auto eye = game_.eye(), look = game_.facing();
  auto focus = eye;
  frame.equidistantHalfAngle = 0.f;
  float transmission = 1.f;
  lens.nearPlane = .052f;
  lens.verticalFov = glm::radians(67.f);
  lens.mode = Projection::Perspective;
  if (auto q = game_.peering(); q > 0.) {
    auto viewer = game_.viewer().value();
    // Approach the eyepiece from the inside. A brief optical blackout
    // spans the change of entrance pupil. Never fly through the slab.
    lens.nearPlane = .016f;
    if (q < .5) {
      double blend = Door::ease(q * 2.);
      eye = glm::mix(eye, viewer.eyepiece - viewer.direction * .057, blend);
      look = glm::normalize(glm::mix(look, viewer.direction, blend));
      transmission = float(1. - glm::smoothstep(.27, .48, q));
    } else {
      eye = viewer.lens;
      look = viewer.direction;
      float angle = glm::radians(63.f);
      frame.equidistantHalfAngle = angle;
      lens.verticalFov =
          2.f * std::atan(std::tan(angle) / std::min(aspect, 1.f));
      transmission = float(glm::smoothstep(.52, .90, q));
    }
    focus = eye;
  } else if (inspect_) {
    auto &p = game_.residence(inspect_).plan;
    auto &box = p.levels.at(floor_).inside;
    auto dir = p.x * std::sin(angle_) + p.y * std::cos(angle_);
    look = Vec(dir * std::cos(tilt_), -std::sin(tilt_));
    focus = p.world(box.center());
    eye = focus - look * 32.;
    lens.mode = Projection::Orthographic;
    auto dim = box.size() + .95;
    double wide =
        std::abs(std::cos(angle_)) * dim.x + std::abs(std::sin(angle_)) * dim.y;
    double deep = (std::abs(std::sin(angle_)) * dim.x +
                   std::abs(std::cos(angle_)) * dim.y) *
                      std::sin(tilt_) +
                  dim.z * std::cos(tilt_);
    lens.orthographicHeight =
        float(1.14 * zoom_ * std::max(wide / aspect, deep));
  }
  pose.position = eye;
  pose.rotation = glm::quatLookAtRH(V(glm::normalize(look)), up);
  frame.orthographic = inspect_ != 0;
  frame.viewProjection = scene.cameraViewProjection(camera, aspect);
  frame.eyeWorld = V(eye);
  auto &weather = game_.weather();
  auto sun = V(weather.sun);
  auto day = glm::smoothstep(-.13f, .34f, sun.z);
  auto warmth = 1.f - glm::smoothstep(.02f, .65f, sun.z);
  V sky = glm::mix(V{.012, .018, .041}, V{.635, .802, 1.0}, day);
  frame.fog = {sky, 0.f};
  frame.sky = {up, -1};
  frame.clear = inspect_ ? V{.03, .047, .053} : sky * 1.72f;
  frame.exposure = (inspect_ ? 1.22f : 1.17f) * transmission;
  auto direction = inspect_ ? glm::normalize(V{-.55, -.49, .85}) : sun;
  V right = glm::normalize(
      glm::cross(direction, std::abs(direction.z) > .95f ? V{0, 1, 0} : up));
  V vertical = glm::cross(right, direction);
  float radius = inspect_ ? 22 : 14;
  // Translate the orthographic projection in whole shadow texels. The
  // canopy should not shimmer when the player walks past the entrance.
  float pitch = 2.f * radius / float(OMG_SHADOW_SIZE);
  auto quantize = [pitch](float f) { return std::round(f / pitch) * pitch; };
  V origin = right * quantize(glm::dot(right, V(focus))) +
             vertical * quantize(glm::dot(vertical, V(focus))) +
             direction * quantize(glm::dot(direction, V(focus)));
  auto projection =
      glm::orthoRH_ZO(-radius, radius, -radius, radius, .1f, 92.f);
  projection[1][1] *= -1;
  frame.light = {
      direction,
      projection * glm::lookAtRH(origin + direction * 56.f, origin, vertical)};
  frame.light.color = glm::mix(V{1., .946, .876}, V{1., .603, .335}, warmth);
  frame.light.intensity =
      inspect_ ? 3.3f
               : float(weather.outside.solar / 180.) / std::max(.2f, sun.z);
  auto [w, h] = window.pixels();
  overlay(frame, unsigned(w), unsigned(h));
}
void View::draw(Frame &frame) {
  renderer_.draw(frame, game_, elapsed_, inspect_, floor_);
}
void View::finish() {
  if (track_)
    track_->write();
  game_.save();
  auto &s = game_.session();
  std::cout << std::format("Walk finish x={:.6f} y={:.6f} z={:.6f} room={} "
                           "visited={} simulated={:.6f} revision={}\n",
                           s.feet.x, s.feet.y, s.feet.z, game_.room(),
                           s.homes.size(), s.seconds, s.revision);
}
} // namespace omg::city::home
