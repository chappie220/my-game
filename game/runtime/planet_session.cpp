#include "game/runtime/planet_session.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/renderer/render_world.hpp"
#include "engine/terrain/collision.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

namespace omg::planet {
namespace {
using D = glm::dvec3;
constexpr D plain{-.2035210376, .3498218489, .9144418305};
constexpr D mountain{-.6923189076, .5633605848, .450909505};
struct Site {
  D axis;
  double height;
};
const std::map<std::string, Site> sites{
    {"globe", {{.48, .32, 1}, 10000000}},
    {"north", {{0, 1, 0}, 2200000}},
    {"south", {{0, -1, 0}, 2200000}},
    {"equator", {{1, 0, 0}, 2600000}},
    {"high", {{-.32, .92, .12}, 550000}},
    {"mountain", {mountain, 1300}},
    {"canyon", {{-.720278722, -.4211338377, .5512212382}, 900}},
    {"coast", {{-.05016925973, -.7744228209, .6306760974}, 30000}},
    {"plateau", {{0, 0, 1}, 4200}},
    {"plain", {plain, 350}},
    {"walk", {plain, 1.75}},
    {"edge", {{1, 0, 1}, 2300}},
    {"corner", {{1, 1, 1}, 120000}}};
Site startingSite(const RuntimeConfig &c) {
  if (c.route == "settlements" || c.route == "land-coast")
    return sites.at("globe");
  if (c.route == "walk")
    return sites.at("walk");
  if (c.route == "cross")
    return {{.989, 0, 1}, 12000};
  if (c.route == "fast")
    return {mountain, 85000};
  if (c.route == "churn")
    return {plain, 9000};
  if (c.route == "turn")
    return sites.at("canyon");
  if (c.route == "down")
    return {mountain, 2500000};
  if (c.route == "up")
    return {mountain, 1.75};
  if (c.route != "fixed")
    throw std::invalid_argument("unknown planetary route");
  if (!sites.contains(c.site))
    throw std::invalid_argument("unknown planet site");
  return sites.at(c.site);
}
Definition standaloneWorld(const RuntimeConfig &c) {
  Definition definition;
  definition.seed=c.seed;
  definition.macro=c.planetMacro.options();
  prepareMacro(definition);
  return definition;
}
Lease support(const std::vector<Lease> &cover, D up) {
  auto p = locate(up, 24);
  for (const auto &lease : cover) {
    const auto t = lease->patch.tile;
    if (t.face == p.face && t.x == (p.x >> (24 - t.level)) &&
        t.y == (p.y >> (24 - t.level)))
      return lease;
  }
  return {};
}
void logFile(std::ofstream &out, const std::filesystem::path &path,
             const char *header) {
  if (path.empty())
    return;
  out.exceptions(std::ios::failbit | std::ios::badbit);
  out.open(path);
  out << header << '\n';
}
} // namespace
Session::Session(const RuntimeConfig &c, ResourceManager &catalog, Scene &scene, TaskSystem &workers)
     : config_(c),
      civilization_(c.terrainOnly ? std::nullopt :
        std::optional<city::CivilizationSession>(std::in_place,c,catalog)),
      def_(civilization_ ? civilization_->world() : standaloneWorld(c)),
      stream_(catalog, def_, 16, 48, 960),
      debug_(c.tileDebug) {
  const auto site = startingSite(c);
  if (def_.macro.tier || c.planetMacro)
    reportMacro(std::cout,def_);
  if(c.environment) environment_.emplace(workers,def_,c);
  state_.up = unitDirection(site.axis);
  state_.altitude = site.height;
  if (!c.worldState.empty()) {
    if (c.route != "fixed")
      throw std::invalid_argument(
          "benchmark routes cannot overwrite checkpoints");
    if (auto restored = restore(c.worldState, def_))
      state_ = *restored;
  }
  east_ = Tangent::at(state_.up).axes[0];
  camera_ = scene.createCamera({0, 0, 1}, {});
  player_ = scene.create();
  logFile(stats_, c.planetStats,
          "phase,frame,epoch,frame_ms,gpu_ms,upload_cpu_ms,transfer_gpu_ms,"
          "uploads,mesh_bytes,cache_"
          "bytes,visible,resident,generated,generation_ms,mesh_ms,collision_ms,"
          "latency_ms,cancelled,"
          "evicted,hits,face,altitude,walk_m,lod");
  if (!c.tileLog.empty())
    logFile(events_, c.tileLog.string() + ".events.csv",
            "frame,epoch,tile,stitch,state,priority,error");
  logFile(
      tiles_, c.tileLog,
      "epoch,definition,face,level,x,y,stitch,state,priority,error,checksum");
}
void Session::navigate(const Window &window, const FrameTiming &time,
                       unsigned frame) {
  auto &u = state_.up;
  auto &altitude = state_.altitude;
  const auto old = u;
  const auto &route = config_.route;
  const double t = std::min(1., frame / 100.);
  const auto input = window.controls();
  double step = time.fixedSteps * time.fixedDelta;
  double forward = input.forward, side = input.sideways;
  if (route == "fixed") {
    const auto wheel = window.input().mouseWheel().y;
    if (civilization_ && civilization_->travelling()) {
      desiredHeight_.reset();
      if (!input.drag && !wheel && !forward && !side &&
          !window.input().button(Key::down).down &&
          !window.input().button(Key::up).down) {
        speed_ = 0.;
        return;
      }
      civilization_->cancelTravel();
    }
    state_.heading -= input.drag * .004;
    if (wheel)
      desiredHeight_ =
          std::clamp(desiredHeight_.value_or(altitude) * std::exp(-.25 * wheel),
                     1.75, 3.e7);
    if (desiredHeight_) {
      double remaining = std::log(*desiredHeight_ / altitude);
      double amount = 1. - std::exp(-12. * std::min(.05, time.elapsed));
      altitude *= std::exp(std::clamp(remaining * amount, -.16, .16));
      if (std::abs(remaining) < .0001) {
        altitude = *desiredHeight_;
        desiredHeight_.reset();
      }
    }
    pitch_ =
        glm::clamp(pitch_ + step * (int(window.input().button(Key::down).down) -
                                    int(window.input().button(Key::up).down)),
                   -1.2, 1.2);
  } else {
    forward = side = 0;
    step = 1. / 60;
    if (route == "walk") {
      forward = 1;
      step = .1;
    }
    if (route == "turn")
      state_.heading = frame * .13;
    if (route == "down" || route == "up")
      altitude = 1.75 * std::pow(2500000. / 1.75, route == "up" ? t : 1. - t);
    if (route == "cross")
      u = unitDirection({.989 + .022 * t, 0, 1});
    if (route == "fast")
      u = unitDirection(mountain + east_ * t * .32);
    if (route == "churn") {
      const auto i = (frame / 30) % 4;
      u = unitDirection(
          std::array<D, 4>{plain, mountain, {1, 0, 1}, {0, 0, 1}}[i]);
    }
  }
  auto east = unitDirection(east_ - glm::dot(u, east_) * u);
  auto north = glm::cross(u, east);
  const D facing =
      north * std::cos(state_.heading) + east * std::sin(state_.heading);
  const D move = facing * forward + glm::cross(facing, u) * side;
  const double stride = step * std::max(2., altitude * .55);
  if (glm::length(move) > 0) {
    auto to = unitDirection(u + move * (stride / def_.radius));
    if (altitude > 2.)
      u = to;
    else if (auto tile = support(stream_.active(), to);
             tile && tile->patch.tile.level >= 18) {
      auto hit = ground(def_, *tile, to);
      if (hit && glm::dot(hit->normal, to) > .60 &&
          sample(def_, to).water < .5f)
        u = to;
    }
  }
  const auto metres = arcDistance(old, u, def_.radius);
  speed_ = step > 0 ? metres / step : 0.;
  if (altitude <= 2.)
    walked_ += metres;
  east_ = unitDirection(east_ - glm::dot(u, east_) * u);
}
void Session::update(Frame &frame, Scene &scene, const Window &window,
                     const FrameTiming &time, unsigned index) {
  if(ready_&&environment_)environment_->tick(time.fixedDelta*time.fixedSteps*config_.weatherSpeed);
  const bool wasGrounded = state_.altitude <= 2.;
  if (ready_)
    navigate(window, time, index);
  FlightPose camera{state_.up, east_, state_.altitude, state_.heading, pitch_};
  const bool coastalReplay=config_.route=="land-coast";
  bool published = !civilization_ ||
                   civilization_->update(camera, window, index, time.elapsed, globePresented_);
  state_.up = camera.up;
  state_.altitude = camera.altitude;
  state_.heading = camera.heading;
  east_ = camera.east;
  pitch_ = camera.pitch;
  bool jump = civilization_ && civilization_->jumped();
  if (jump) {
    east_ = Tangent::at(state_.up).axes[0];
    pitch_ = state_.altitude < 5000 ? 1.04 : 0.;
    ready_ = false;
  }
  if (window.input().button(Key::tab).pressed)
    debug_ = !debug_;
  const auto [w, h] = window.pixels();
  const D up = state_.up;
  auto &lens = *scene.entities().get<Camera>(camera_);
  const auto surface = sample(def_, up);
  const double altitude = state_.altitude;
  const D facing = glm::cross(up, east_) * std::cos(state_.heading) +
                   east_ * std::sin(state_.heading);
  const double basePitch = .13 +
                           .24 * glm::smoothstep(0., 6., std::log(altitude)) +
                           1.2 * glm::smoothstep(8., 14.3, std::log(altitude));
  const double dip = std::clamp(basePitch + pitch_, -1.45, 1.5707);
  const auto forward = facing * std::cos(dip) - up * std::sin(dip);
  D eye = up * (def_.radius + surface.height + altitude);
  View view{eye, forward, lens.verticalFov, double(h), speed_, surface.height};
  view.leadSeconds = std::clamp(stream_.stats().latencyMs * .001, .04, .5);
  if (altitude < 100000)
    view.tolerance = 1.5;
  if (stream_.active().empty()) {
    view.budget = 6;
  }
  target_ = select(def_, view);
  stream_.update(target_,
                 jump || (!wasGrounded && altitude <= 2.) ||
                     (config_.route == "churn" && index && index % 30 == 0));
  const bool settled=published && stream_.settled() && !stream_.active().empty() && view.budget > 6;
  if (!coastalReplay && settled) ready_=true;
  footing_ = support(stream_.active(), up);
  if (footing_) {
    auto hit = ground(def_, *footing_, up);
    if (!hit)
      throw std::runtime_error("hole in active collision cover");
    scene.transform(player_).position = hit->position;
    if (coastalReplay && !ready_ && settled && civilization_->coastalArrived() &&
        altitude<=2. && footing_->patch.tile.level>=18) {
      if (surface.water>=.5f || glm::dot(hit->normal,up)<=.60)
        throw std::runtime_error("coastal replay reached unsafe physical footing");
      std::cout << "Coastal touchdown altitude=" << altitude
                << " terrain_tile=" << footing_->patch.tile.key()
                << " collision_support=1 water=" << surface.water << '\n';
      ready_=true;
    }
    if (altitude <= 2.)
      eye = hit->position + up * altitude;
    else if (glm::length(eye) < glm::length(hit->position) + 1.75)
      eye = hit->position + up * 1.75;
    if (ready_ && altitude <= 2.) {
      const auto cell = locate(up, 19);
      if (previous_ != cell) {
        ++state_.visits[cell];
        previous_ = cell;
      }
    }
  }
  if (civilization_ && !debug_) {
    double original = glm::length(eye) - def_.radius - altitude;
    auto survey = civilization_->elevation(up, original);
    if (survey != original) {
      eye = up * (def_.radius + survey + altitude);
      scene.transform(player_).position = eye - up * altitude;
    }
  }
  auto &pose = scene.transform(camera_);
  const PlanetFrame system{config_.farOrigin ? D{1.e9, -2.e9, 3.e9} : D{}};
  pose.position = system.global(eye);
  pose.rotation = glm::quat(glm::quatLookAtRH(
      forward, glm::normalize(up * std::cos(dip) + facing * std::sin(dip))));
  lens.nearPlane = static_cast<float>(std::clamp(altitude * .001, .08, 1000.));
  lens.farPlane = 6.e7f;
  frame.viewProjection =
      scene.cameraViewProjection(camera_, float(w) / h, pose.position);
  frame.reverseNear = lens.nearPlane;
  draw(frame, system.planet(pose.position), forward);
}
void Session::draw(Frame &frame, D eye, D forward) {
  frame.draws.clear();
  frame.residentMeshes.clear();
  frame.visible = frame.culled = 0;
  frame.eyeWorld = {};
  frame.materialOrigin = glm::vec3(glm::mod(eye, D{65536.}));
  frame.altitude = float(state_.altitude);
  frame.clear =
      glm::mix(glm::vec3(.4f, .7f, 1.2f), glm::vec3(.002f, .004f, .009f),
               float(glm::smoothstep(1.e5, 3.e5, state_.altitude)));
  const D up = state_.up;
  auto north = glm::cross(up, east_);
  frame.light.intensity=5.2f;
  const auto sun = environment_?environment_->light(frame,up):glm::normalize(up * .47 + north * .28 - east_ * .92);
  const float width = float(std::clamp(state_.altitude * 3., 70., 50000.));
  frame.shadows = config_.shadows && state_.altitude < 20000;
  frame.shadowStrength = 1.f - glm::smoothstep(13000.f,20000.f,float(state_.altitude));
  auto center =
      glm::vec3(forward * std::min<double>(width * .45, state_.altitude * 1.5));
  auto projection =
      glm::orthoRH_ZO(-width, width, -width, width, .1f, 6 * width);
  projection[1][1] *= -1;
  auto view = glm::lookAtRH(center + glm::vec3(sun) * 3.f * width, center,
                            glm::vec3(std::abs(glm::dot(sun,north))>.98?east_:north));
  frame.light = {glm::vec3(sun), projection * view, {1.f, .945f, .86f}, frame.light.intensity};
  Material m;
  m.roughness = .81f;
  for (const auto &tile : stream_.uploads())
    frame.residentMeshes.emplace_back(tile, &tile->mesh);
  for (const auto &tile : stream_.active()) {
    auto mesh = std::shared_ptr<const Mesh>(tile, &tile->mesh);
    frame.residentMeshes.push_back(mesh);
    const auto model =
        glm::translate(glm::mat4(1), relativeFloat(tile->origin, eye));
    const auto first = frame.draws.size();
    submitInstance(frame, {mesh, {}}, model, {&m, 1});
    if(environment_) environment_->terrain(frame,first,*tile);
    if (debug_)
      for (auto i = first; i < frame.draws.size(); ++i)
        frame.draws[i].debugLevel = 1 + tile->patch.tile.level;
  }
  terrainVisible_ = frame.visible;
  if(environment_&&!debug_)environment_->plants(frame,def_,stream_.active(),eye);
  if (civilization_ && !civilization_->draw(frame,eye,state_.altitude,debug_)
      && (config_.route=="settlements" || !presented_))
    ready_=false;
}
void Session::submitted(const RenderStats &gpu, const Frame &,
                        unsigned index, double ms) {
  const auto &s = stream_.stats();
  if (config_.route=="land-coast" && !globePresented_ && !stream_.active().empty()
      && state_.altitude>=1.e6)
    globePresented_=true;
  if (ready_) presented_=true;
  if (stats_.is_open()) {
    stats_ << (ready_ ? "run" : "loading") << ',' << index << ',' << s.epoch
           << ',' << ms << ',' << gpu.gpuMs << ',' << gpu.uploadMs << ','
           << gpu.transferMs << ',' << gpu.uploads << ',' << gpu.meshBytes
           << ',' << s.cacheBytes << ',' << terrainVisible_ << ','
           << stream_.active().size() << ',' << s.generated << ','
           << s.generationMs << ',' << s.meshMs << ',' << s.collisionMs << ','
           << s.latencyMs << ',' << s.cancelled << ',' << s.evicted << ','
           << s.hits << ',' << locate(state_.up, 0).face << ','
           << state_.altitude << ',' << walked_ << ',';
    std::array<unsigned, 25> levels{};
    for (auto &t : stream_.active())
      ++levels[t->patch.tile.level];
    for (unsigned i = 0; i < levels.size(); ++i)
      if (levels[i])
        stats_ << i << ':' << levels[i] << '|';
    stats_ << '\n';
  }
  if (tiles_.is_open() && loggedEpoch_ != s.epoch) {
    loggedEpoch_ = s.epoch;

    for (auto &t : stream_.active()) {
      auto p = t->patch;
      auto a = p.tile;
      tiles_ << s.epoch << ',' << def_.key() << ',' << a.face << ',' << a.level
             << ',' << a.x << ',' << a.y << ',' << p.stitch << ','
             << stream_.state(p) << ',' << stream_.priority(p) << ','
             << stream_.error(p) << ',' << t->checksum << '\n';
    }
  }
  if (tiles_.is_open() && !stream_.settled()) {
    // Trace candidate transitions separately from the complete cover snapshots.
    for (auto r : target_) {
      auto p = r.patch;
      std::string_view state = stream_.state(p);
      if (state == "Resident" || state == "Evicting")
        continue;
      if (lastState_[p] == state)
        continue;
      lastState_[p] = state;
      auto a = p.tile;
      events_ << index << ',' << s.epoch << ',' << a.key() << ',' << p.stitch
              << ',' << state << ',' << r.priority << ',' << r.error << '\n';
    }
  }
  if (stream_.submitted())
    lastState_.clear();
}
void Session::finish() {
  if(environment_&&ready_)environment_->finish(config_);
  if (stats_.is_open())
    stats_.close();
  if (tiles_.is_open())
    tiles_.close();
  if (events_.is_open())
    events_.close();
  if (ready_ && !config_.worldState.empty()) {
    const auto axes = Tangent::at(state_.up).axes;
    const D facing = glm::cross(state_.up, east_) * std::cos(state_.heading) +
                     east_ * std::sin(state_.heading);
    state_.heading =
        std::atan2(glm::dot(facing, axes[0]), glm::dot(facing, axes[1]));
    checkpoint(config_.worldState, def_, state_);
  }
  const auto &s = stream_.stats();
  std::clog << "[Planet] epoch=" << s.epoch
            << " active=" << stream_.active().size()
            << " generated=" << s.generated << " evicted=" << s.evicted
            << " cancelled=" << s.cancelled << " walked_m=" << walked_
            << " revision=" << state_.revision << '\n';
}
} // namespace omg::planet
