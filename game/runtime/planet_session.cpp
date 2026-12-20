#include "game/runtime/planet_session.hpp"
#include "game/runtime/planet_water.hpp"
#include "game/runtime/highway_preview.hpp"
#include "game/runtime/planet_street_sites.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/renderer/render_world.hpp"
#include "engine/terrain/collision.hpp"
#include "engine/terrain/hydrograph.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <format>
#include <numbers>

namespace omg::planet {
namespace {
using D = glm::dvec3;
constexpr D plain{-.2035210376, .3498218489, .9144418305};
constexpr D mountain{-.6923189076, .5633605848, .450909505};
struct Site {
  D axis;
  double height;
  double heading{}, pitch{};
};
const std::map<std::string, Site> sites{
    {"globe", {{.48, .32, 1}, 10000000}},
    {"north", {{0, 1, 0}, 2200000}},
    {"south", {{0, -1, 0}, 2200000}},
    {"equator", {{1, 0, 0}, 2600000}},
    // At 550 km the limb is about 23 degrees below the local horizon.
    {"high", {{-.32, .92, .12}, 550000, 1.15, -1.0}},
    // 66 degrees north, 60 degrees west gives ~22:00 at default world hour 30.
    {"aurora", {{.2034, .9135455, -.3522}, 128, 0., -.675}},
    {"mountain", {mountain, 1300}},
    {"ridge", {mountain, 450, .53}},
    {"gorge", {{-.499384930245, .658427673755, .563105398552}, 580, .095}},
    {"canyon_cliff", {{-.232343134709533,-.084065219742291,.968994172625939}, 5., .635323263962}},
    {"canyon", {{-.720278722, -.4211338377, .5512212382}, 900}},
    {"coast", {{-.05016925973, -.7744228209, .6306760974}, 30000}},
    {"plateau", {{0, 0, 1}, 4200}},
    {"plain", {plain, 350}},
    {"walk", {plain, 1.75}},
    {"forest", {{-.0984172890131, -.0895741945090, .9911056961300}, 1.75}},
    {"woodland", {{-0.09840230498857, -0.08958030606329, 0.99110663170077}, 1.75, 0.66, -0.017}},
    {"canopy", {{-0.09841744456273, -0.08957320978286, 0.99110576968147}, 1.75, -0.18, -0.187}},
    {"deadwood", {{-0.09840119536269, -0.08957969647092, 0.99110679698094}, 1.75, -1.34, 0.385}},
    {"ridge_overview", {{-.0984172890131, -.0895741945090, .9911056961300}, 118., .52, .035}},
    {"hill", {{-.782288991768762, -.163092245193329, .601186204861034}, 4.5, 3.05246, .03}},
    {"shoreline", {{.781598263005491, -.083908587027065, -.618112857243660}, 3.8, 1.72, .16}},
    {"closeup_bark_rock", {{-.09839066469260371, -.08957493639401291, .9911082725269549}, 2.04, 2.8466370579709253, .29}},
    {"edge", {{1, 0, 1}, 2300}},
    {"corner", {{1, 1, 1}, 120000}}};
double urbanSkyglow(const city::Snapshot &survey) {
  // Saturating proxy for the aggregate upward flux of the surveyed town.
  const double buildings = double(survey.buildings.size());
  return buildings / (buildings + 125.);
}
bool playable(const RuntimeConfig &c) {
  return c.route == "fixed" && (c.surfacePlay || !c.frames);
}
Site startingSite(const RuntimeConfig &c) {
  if (settlement::walkable::portalSite(c.site) || settlement::walkable::planetStreetSite(c.site) || omg::settlement::walkable::planetHomeSite(c.site))
    return sites.at("globe");
  if (c.surfacePlay && c.site == "globe") {
    const auto site = replaySite(c.surfaceReplay);
    return {site.up, 1.75, site.heading, .06};
  }
  if (c.route == "settlements" || c.route == "unified-handoff" || c.route == "land-coast")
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
void Session::surveyRoads(std::span<const Portal> links, std::string variant) {
  atlas_=district_ ? std::make_shared<HighwayAtlas>(civilization_->roadLease(),links,district_->pavementSurvey())
                   : std::make_shared<HighwayAtlas>(civilization_->roadLease());
  roads_.emplace(jobs_,def_,atlas_);
  roadEpoch_=stream_.stats().epoch+1;
  auto generator=playable(config_) ? playableTerrain : generateFlight;
  stream_.replaceGenerator([atlas=atlas_,generator](const Definition &def, Patch patch){
      auto tile=generator(def,patch);
      atlas->grade(tile);
      return tile;
  }, std::string(playable(config_) ? "paved/" : "survey/")+variant+"/");
}

Session::Session(const RuntimeConfig &c, ResourceManager &catalog, Scene &scene, TaskSystem &workers)
     : config_(c),
      def_([&] {
        if (!c.terrainOnly) civilization_.emplace(c, catalog);
        auto def = civilization_ ? civilization_->world() : standaloneWorld(c);
        def.effort = c.aiEffort;
        return def;
      }()),
      jobs_(workers),
      stream_(catalog, def_, 16, 48, 960, playable(c) ? playableTerrain : generateFlight,
              playable(c) ? "hydraulic/" : "flight/"),
      debug_(c.tileDebug) {
  if(civilization_) {
    surveyRoads({}, "global");
    highwayCamera_=highwayView(def_,civilization_->highways(),c.site);
  }
  const auto site = [&]() -> Site {
    if(highwayCamera_) {
      if(!c.surfacePlay || !c.headless || !c.frames || !c.worldSave.empty() || !c.worldState.empty())
          throw std::invalid_argument("highway capture requires headless --planet-play without a save");
      auto &shot=*highwayCamera_;
      auto axis=glm::normalize(shot.position);
      const auto basis=Tangent::at(axis).axes;
      return {axis,shot.walking ? 1.75 : 55.,
              std::atan2(glm::dot(shot.forward,basis[0]),glm::dot(shot.forward,basis[1])),.035};
    }
    if (c.site=="continent_network_orbit" || c.site=="corridor_bridge_tunnel") {
      if (!civilization_ || c.route!="fixed" || c.surfacePlay || c.planetPlay)
        throw std::invalid_argument("highway surveys require fixed planet flight with settlements");
      if (c.site=="continent_network_orbit")
        return {civilization_->primaryPlace().up, 2450000.};
      return {city::structureFocus(civilization_->highways()), 4100., .2, 1.18};
    }
    return startingSite(c);
  }();
  if (def_.macro.tier || c.planetMacro)
    reportMacro(std::cout, def_);
  state_.up = unitDirection(site.axis);
  state_.altitude = site.height;
  state_.heading = site.heading;
  pitch_ = site.pitch;
  if (!c.worldSave.empty()) {
    slot_=loadWorld(c.worldSave,def_);
    if (slot_) {
      if (slot_->industrial) throw std::invalid_argument("industrial world requires --study industrial-city");
      if (c.route!="fixed" || !c.xiangzhouView.empty())
        throw std::invalid_argument("planet replay requires a fresh world slot");
      if (!c.captureAudio.empty() && !slot_->grounded)
        throw std::invalid_argument("weather capture requires a grounded listener");
      state_=slot_->expedition;
      pitch_=slot_->pitch;
      resuming_=slot_->grounded;
      if (slot_->district)
        civilization_->resumeDistrict(slot_->district->place,resuming_);
      if (resuming_) {
        previous_=locate(state_.up,19);
        landing_.emplace(false,std::nullopt);
      }
      std::clog << std::format("[WorldSave] restored revision={} grounded={} hour={} recovered={}\n",
        state_.revision,resuming_,slot_->hour,slot_->recovered);
    } else {
      slot_.emplace();
      slot_->profile=character::randomize(def_.seed);
    }
  }
  surfaceThird_ = slot_ && state_.revision ? slot_->thirdPerson : c.surfacePlay;
  environment_.emplace(workers,def_,c,
      slot_ && state_.revision ? std::optional{slot_->hour} : std::nullopt,
      slot_ ? slot_->weather : std::nullopt);
  if(civilization_) environment_->roadReserve([this](D p,double radius){return roads_->reserved(p,radius);});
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
          "evicted,hits,face,altitude,walk_m,lod,canopy,secondary,shrub,fern,boulder,log,rock,"
          "joint_us,skin_mesh_builds,skin_upload_bytes,palette_bytes,hud_builds,bed_builds,animation_ik_fk_us");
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
             !playable(config_) && tile && tile->patch.tile.level >= 18) {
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
void Session::syncPlayer(double altitude) {
  state_.up = unitDirection(district_->playerPlanetPosition());
  state_.heading = district_->playerPlanetHeading();
  state_.altitude = altitude;
  east_ = Tangent::at(state_.up).axes[0];
}

bool Session::prepareDistrict(const city::Lease& lease) {
  const auto& survey=*lease;
  namespace walk = settlement::walkable;
  const auto layout = survey.site.layout.id;
  if (districtLayout_ != layout) {
    auto site = walk::trySelectPlayableSite(survey, def_.seed);
    if (!site) {
      unsuitable_ = layout;
      return false;
    }
    if (district_) {
      if (slot_ && mode_ == Mode::GroundedDistrict) district_->capture(*slot_);
      district_->finish();
    }
    anchor_ = walk::makeAnchor(def_, survey, *site);
    districtGlow_ = urbanSkyglow(survey);
    auto config = config_;
    config.seed = def_.seed;
    const auto place=civilization_->districtPlace();
    district_.emplace(config, std::move(*site), *anchor_,lease,place,def_,civilization_->highways());
    surveyRoads(district_->portals(), std::to_string(layout));
    districtLayout_ = layout;
    if (slot_) {
      if (resuming_ && slot_->district->place!=place) throw std::invalid_argument("saved settlement mismatch");
      if (slot_->district && slot_->district->place!=place) slot_->district.reset();
      const auto pos=slot_->district ? anchor_->toPlanet({slot_->district->feet.x,
        slot_->district->feet.y,slot_->district->feet.z}) : anchor_->originPlanet();
      district_->restore(*slot_,environment_->outdoorAt(unitDirection(pos),glm::length(pos)-def_.radius));
    }
  }
  return true;
}

bool Session::land(Frame &frame, const city::Lease &lease, unsigned index) {
  if(!prepareDistrict(lease)) return false;
  const auto layout=lease->site.layout.id;
  if (resuming_) {
    if (glm::distance(unitDirection(district_->playerPlanetPosition()),slot_->expedition.up)>1.e-9 ||
        std::abs(std::remainder(district_->playerPlanetHeading()-slot_->expedition.heading,2.*std::numbers::pi))>1.e-6)
      throw std::invalid_argument("saved planet and street poses disagree");
    pitch_=slot_->pitch;
    resuming_=false;
  } else if (landing_->arrival && glm::dot(landing_->arrival->up, anchor_->localToPlanetBasis()[2]) > 0.) {
    const auto &arrival = *landing_->arrival;
    // Intersect the radial flight ray with the district datum in double
    // precision. In particular a 65 m ascent must not move the return point.
    const auto normal = anchor_->localToPlanetBasis()[2];
    const auto scale = glm::dot(normal, anchor_->originPlanet()) / glm::dot(normal, arrival.up);
    const auto facing = glm::cross(arrival.up,arrival.east)*std::cos(arrival.heading) +
                        arrival.east*std::sin(arrival.heading);
    const auto axes = Tangent::at(arrival.up).axes;
    district_->landFromPlanet(arrival.up * scale,
                              std::atan2(glm::dot(facing,axes[0]),glm::dot(facing,axes[1])));
  } else {
    district_->landFromPlanet(district_->playerPlanetPosition(), district_->playerPlanetHeading());
  }
  if (landing_->creator)
    district_->setCreator(true);
  landing_.reset();
  desiredHeight_.reset();
  syncPlayer(1.75);
  environment_->initializeSite(state_.up);
  speed_ = 0.;
  surface_.reset();
  frame.overlay.reset();
  mode_ = Mode::GroundedDistrict;
  departing_ = false;
  lift_ = !config_.headless && presented_ && !district_->inCreator() ? 1. : 0.;
  frame.setDepthPost(true);
  frame.reverseNear = 0.f;
  frame.shadows = config_.shadows;
  frame.shadowStrength = 1.f;
  frame.materialOrigin = {};
  ready_ = false;
  const auto height = glm::length(district_->playerPlanetPosition()) - def_.radius;
  View view{state_.up * (def_.radius + height + state_.altitude),
            -state_.up, 1.14, double(config_.height), 0., height};
  view.tolerance = 1.5;
  target_ = select(def_, view);
  stream_.update(target_, true);
  std::clog << std::format("[PlanetUnified] mode=district frame={} layout={} up={:.12f},{:.12f},{:.12f} heading={:.9f} creator={}\n",
                           index, layout, state_.up.x, state_.up.y, state_.up.z, state_.heading, district_->inCreator());
  return true;
}

void Session::takeoff(Frame &frame, unsigned index) {
  if (slot_) {
    district_->capture(*slot_);
    surfaceThird_ = slot_->thirdPerson;
  }
  district_->leaveDistrict();
  syncPlayer(65.);
  pitch_ = .22;
  mode_ = Mode::OrbitFlight;
  frame.setDepthPost(false);
  frame.overlay.reset();
  frame.lights.clear();
  frame.volumes.clear();
  frame.blendSphere = {};
  frame.equidistantHalfAngle = 0.f;
  frame.exposure = 1.f;
  ready_ = false;
  std::clog << std::format("[PlanetUnified] mode=orbit frame={} altitude=65 up={:.12f},{:.12f},{:.12f} heading={:.9f}\n",
                           index, state_.up.x, state_.up.y, state_.up.z, state_.heading);
}

void Session::updateDistrict(Frame &frame, Scene &scene, const Window &window,
                             const FrameTiming &time, unsigned index) {
  frame.residentMeshes.clear();
  for (const auto &tile : stream_.uploads())
    frame.residentMeshes.emplace_back(tile, &tile->mesh);
  for (const auto &tile : stream_.active())
    frame.residentMeshes.emplace_back(tile, &tile->mesh);
  roads_->update(district_->playerPlanetPosition(),2200.);
  if ((!stream_.settled() || !roads_->settled()) && config_.headless) {
    frame.draws.clear();
    return;
  }
  ready_ = stream_.settled();
  const auto [w, h] = window.pixels();
  const double height = glm::length(district_->playerPlanetPosition()) - def_.radius;
  frame.altitude = float(height + state_.altitude);
  auto [sun,weather,trend,transport] = environment_->light(frame, state_.up, state_.altitude, districtGlow_, ready_);
  const auto local = glm::transpose(anchor_->localToPlanetBasis());
  // Rotate only directions into the rigid street chart. Keep the phase,
  // radius and simulation time shared with the reverse-Z flight pass.
  transport.windTravel = local * (transport.windTravel - state_.up * glm::dot(transport.windTravel,state_.up));
  auto atmosphere = frame.atmosphere;
  for (auto *v : {&atmosphere.moonDirection, &atmosphere.windPlanet, &atmosphere.starBasis})
    *v = glm::vec4(glm::vec3(local * D(*v)), v->w);
  climate_.clear();
  for (const auto &tile : stream_.active())
    climate_.push_back(environment_->climate(*tile));
  const settlement::walkable::PlanetLight light{
      glm::vec3(local * sun), frame.light.color, frame.light.intensity,
      {glm::vec3(local * state_.up), frame.sky.w}, frame.fog, frame.clear,
      atmosphere, weather, environment_->outdoorAt(state_.up,height), climate_, trend, transport};
  district_->setFlightBlend(float(glm::smoothstep(0., 1., lift_)));
  const auto priorFeet=district_->playerPlanetPosition();
  district_->updateInPlanet(frame, window, time, float(w)/h, index, light, stream_.active(), def_);
  if (!district_->inCreator()) {
    const D eye = anchor_->toPlanet({frame.eyeWorld.x, frame.eyeWorld.y, frame.eyeWorld.z});
    frame.altitude = float(glm::length(eye) - def_.radius);
    frame.sky = {glm::vec3(local * unitDirection(eye)), frame.sky.w};
    frame.atmosphere.weatherSurface.w = float(glm::length(eye) - def_.radius - height);
    const auto firstPlant = frame.draws.size();
    roads_->draw(frame,anchor_->originPlanet(),local);
    natureVisible_ = environment_->plants(frame, def_, stream_.active(), eye, anchor_->planetTileModel(eye),
                         civilization_->surveyReserves());
    // Alpha-tested foliage must contribute depth before the blended tail.
    auto plants = frame.draws.begin() + firstPlant;
    auto blended = std::partition_point(frame.draws.begin(), plants,
        [](const Draw &draw) { return !draw.strandFringe && !draw.material.blended(); });
    std::rotate(blended, plants, frame.draws.end());
  }
  scene.transform(player_).position = district_->playerPlanetPosition();
  syncPlayer(1.75);
  // Hand over inside the shared, surveyed intersection. The old walker has
  // already consumed this frame. Only the next frame runs the surface motor.
  if(ready_ && lift_==0. && !departing_ && district_->canExitOnFoot() && (!config_.frames || config_.site=="city_portal_walk")) {
    const auto p=district_->playerPlanetPosition();
    for(auto &link:district_->portals()) {
      const auto &mouth=link.ramp.front();
      const auto dir=mouth.tangent;
      auto delta=p-mouth.position;
      double along=glm::dot(delta,dir);
      auto travel=p-priorFeet;
      if(glm::dot(travel,dir)<=.55*glm::length(travel)) continue;
      if(along<-.55 || along>2. || glm::length(delta-along*dir)>mouth.halfWidth-.6) continue;
      if(roads_->cover().pending || !roads_->deck(p,.45)) continue;
      if(slot_) district_->capture(*slot_);
      district_->leaveDistrict();
      departure_=p;
      std::clog<<"[Pavement] street exit corridor="<<link.corridor<<std::endl;
      mode_=Mode::OrbitFlight;
      ready_=false;
      pitch_=.05;
      break;
    }
  }
  if (ready_) {
    const auto cell=locate(state_.up,19);
    if (previous_!=cell) {
      ++state_.visits[cell];
      previous_=cell;
    }
  }
  terrainVisible_ = unsigned(std::ranges::count_if(frame.draws, [](const Draw &d) {
    return d.visible && d.coverage.region == Coverage::Region::Exterior;
  }));
}

void Session::update(Frame &frame, Scene &scene, const Window &window,
                     const FrameTiming &time, unsigned index) {
  frame.joints.clear();
  natureVisible_ = {};
  const bool replay = config_.route == "unified-handoff";
  if (ready_) {
    const double dt = time.fixedDelta * (replay ? 1 : time.fixedSteps);
    environment_->tick(dt * config_.weatherSpeed, dt);
  }
  if (mode_ == Mode::GroundedDistrict) {
    if (district_->wantsTakeoff())
      departing_ = true;
    const auto step = std::min(time.elapsed, .05) / .85;
    lift_ = std::clamp(lift_ + (departing_ ? step : -step), 0., 1.);
    if ((departing_ && lift_ == 1.) || (replay && index == config_.frames - 1))
      takeoff(frame, index);
    else {
      if (!ready_) stream_.update(target_);
      updateDistrict(frame, scene, window, time, index);
      return;
    }
  }
  if(departure_) {
    frame.setDepthPost(false);
    frame.overlay.reset();
    frame.lights.clear();
    frame.volumes.clear();
    frame.equidistantHalfAngle=0.f;
    frame.exposure=1.f;
  }
  const bool wasGrounded = state_.altitude <= 2.;
  const auto &input = window.input();
  if (surface_ && surface_->takeoff()) {
    desiredHeight_ = surface_->takeoff();
    const D look = surface_->camera().forward;
    state_.heading = std::atan2(glm::dot(look, east_), glm::dot(look, glm::cross(state_.up, east_)));
    surface_.reset();
    frame.overlay.reset();
  }
  if (ready_ && !landing_ && !surface_ && !departure_)
    navigate(window, time, index);
  FlightPose camera{state_.up, east_, state_.altitude, state_.heading, pitch_};
  const auto key = [&](Key k) {
    return !config_.frames && window.input().focused() && window.input().button(k).pressed;
  };
  const bool startup = config_.planetPlay && !district_ && !replay && !(slot_ && state_.revision);
  if (civilization_ && !landing_ && (startup || (replay && index == 1) || key(Key::g) || key(Key::c))) {
    const bool resume = startup && state_.revision;
    landing_.emplace(key(Key::c), std::nullopt);
    if (resume || civilization_->activeSurvey())
      landing_->arrival = camera;
    civilization_->requestDistrict(resume ? std::optional{state_.up} : std::nullopt, !startup && !replay);
    ready_ = false;
  }
  const bool coastalReplay=config_.route=="land-coast";
  bool published = !civilization_ ||
                   civilization_->update(camera, window, index, time.elapsed, globePresented_, bool(surface_));
  if (surface_ && civilization_ && (civilization_->travelling() || civilization_->jumped())) {
    frame.overlay.reset();
    surface_.reset();
  }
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
  const bool restoreFlight = slot_ && slot_->district && !district_ && !landing_;
  if (civilization_ && (restoreFlight || (!config_.frames && state_.altitude<350.))) {
    auto survey=civilization_->activeSurvey();
    if (survey && unsuitable_!=survey->site.layout.id && districtLayout_!=survey->site.layout.id &&
        (!restoreFlight || civilization_->districtPlace()==slot_->district->place)) {
      if(!prepareDistrict(survey) && restoreFlight) throw std::runtime_error("saved district unavailable");
    }
  }
  bool exitLane=departure_.has_value();
  if(surface_ && district_) {
    const auto p=surface_->pose().foot;
    // Resolve the corridor from the new immutable alignment even before the
    // first mesh is cooked. Never infer ownership from the vegetation cache.
    for(auto &portal:district_->portals()) {
      auto &a=portal.ramp.front();
      auto dx=p-a.position;
      if(glm::dot(dx,a.tangent)<-2. && glm::length(dx)<16.) continue;
      for(unsigned i=1;i<portal.ramp.size();++i) {
        auto &b=portal.ramp[i],&c=portal.ramp[i-1];
        D v=b.position-c.position;
        double t=std::clamp(glm::dot(p-c.position,v)/glm::dot(v,v),0.,1.);
        if(glm::distance(p,c.position+t*v)<std::max(c.halfWidth,b.halfWidth)+2.) {
          exitLane=true;
          break;
        }
      }
    }
  }
  if (civilization_ && (landing_ || (!exitLane && !config_.frames && state_.altitude < 45. && !civilization_->travelling()))) {
    auto survey = civilization_->activeSurvey();
    if (!landing_ && survey && unsuitable_ != survey->site.layout.id) {
      const auto axis = survey->site.candidates.at(survey->site.chosen.value()).up;
      if (glm::distance(axis, state_.up)*def_.radius <= survey->grid->extent())
        landing_.emplace(false, camera);
    }
    if (landing_ && !civilization_->travelling() && (survey || published)) {
      if (survey && land(frame, survey, index)) {
        updateDistrict(frame, scene, window, time, index);
        return;
      }
      landing_.reset();
      if (startup || replay || resuming_)
        throw std::runtime_error("no playable street at the selected planetary settlement");
      std::clog << "[PlanetUnified] landing unavailable at this settlement\n";
    }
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
  D forward = facing * std::cos(dip) - up * std::sin(dip);
  D cameraUp = glm::normalize(up * std::cos(dip) + facing * std::sin(dip));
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
  if(roads_) {
    auto focus = surface_ ? surface_->pose().foot : up*(def_.radius+surface.height);
    if(highwayCamera_ && !surface_) focus=highwayCamera_->position;
    if(departure_) focus=*departure_;
    roads_->update(focus, altitude<18000. && (surface_ || departure_ || !civilization_->engineering(altitude) || district_)
                         ? std::clamp(altitude*2.+1800.,1800.,8000.) : 0.);
  }
  auto cover=roads_ ? roads_->cover() : RoadCover{};
  cover.pending |= stream_.stats().epoch<roadEpoch_;
  const bool roadsReady=!cover.pending && (!roads_ || !config_.headless || roads_->settled());
  const bool settled = published && roadsReady && stream_.settled() && !stream_.active().empty() && view.budget > 6;
  if (!landing_ && !coastalReplay && settled)
    ready_ = true;
  footing_ = support(stream_.active(), up);
  if (footing_) {
    auto hit = ground(def_, *footing_, up);
    std::optional<Hit> pavement;
    if(roads_ && roadsReady && !surface_ && altitude<=2.) {
        if(departure_ || (highwayCamera_ && highwayCamera_->walking)) {
            pavement=roads_->deck(departure_ ? *departure_ : highwayCamera_->position,1.);
            if(!pavement && settled) throw std::runtime_error("missing surveyed highway touchdown");
        } else {
            pavement=roads_->deck(up*(def_.radius+surface.height),100.);
        }
        if(pavement && (!hit || departure_ || highwayCamera_ ||
            glm::length(pavement->position)>glm::length(hit->position)))
            hit=pavement;
    }
    if (!hit)
      throw std::runtime_error("hole in active collision cover");
    if (!surface_ && playable(config_) && ready_ && roadsReady && !landing_ && altitude <= 2. &&
        (!desiredHeight_ || *desiredHeight_ <= 2.) && footing_->patch.tile.level >= 18 &&
        !(civilization_ && civilization_->travelling())) {
      desiredHeight_.reset();
      const auto profile = slot_ ? slot_->profile : character::randomize(def_.seed);
      surface_ = std::make_unique<PlanetSurface>(def_, stream_, *hit, facing, config_, profile, surfaceThird_, -dip, presented_ && !departure_,cover,
          pavement ? LandingCargo::none : LandingCargo::supplies);
      departure_.reset();
    }
    if (!surface_) {
      // Hydraulic collision follows the bed, including deep water. Ease
      // from the local launch datum to the orbital sampler as we climb.
      const bool local = playable(config_) && ready_ && altitude < 64. && footing_->patch.tile.level >= 17;
      const D datum = local ? flightDatum(def_, hit->position) : hit->position;
      scene.transform(player_).position = datum;
      if (local)
        eye = glm::mix(datum + up * altitude, eye, glm::smoothstep(2., 64., altitude));
      else if (!playable(config_) && altitude <= 2. && ready_)
        eye = datum + up * altitude;
      // Bootstrap tiles can be chords kilometres below sea level.
      if (glm::length(eye) < glm::length(datum) + 1.75)
        eye = datum + up * 1.75;
    }
    if (coastalReplay && !ready_ && settled && civilization_->coastalArrived() &&
        altitude<=2. && footing_->patch.tile.level>=18) {
      if (surface.water>=.5f || glm::dot(hit->normal,up)<=.60)
        throw std::runtime_error("coastal replay reached unsafe physical footing");
      std::cout << "Coastal touchdown altitude=" << altitude
                << " terrain_tile=" << footing_->patch.tile.key()
                << " collision_support=1 water=" << surface.water << '\n';
      ready_=true;
    }
    if (ready_ && altitude <= 2.) {
      const auto cell = locate(up, 19);
      if (previous_ != cell) {
        ++state_.visits[cell];
        previous_ = cell;
      }
    }
  }
  if (surface_) {
    const auto before = surface_->walked();
    surface_->update(stream_, input, time, cover);
    const auto &actor = surface_->pose();
    scene.transform(player_).position = actor.foot;
    // Flight and save data mirror the committed foot. Never feed the
    // interpolated camera position back to the simulation.
    state_.up = unitDirection(actor.foot);
    east_ = Tangent::at(state_.up).axes[0];
    state_.heading = std::atan2(glm::dot(D(actor.forward), east_),
                               glm::dot(D(actor.forward), glm::cross(state_.up, east_)));
    pitch_ = std::clamp(-surface_->pitch() - basePitch, -1.2, 1.2);
    surfaceThird_ = surface_->thirdPerson();
    if (slot_) slot_->thirdPerson = surfaceThird_;
    walked_ += surface_->walked() - before;
    speed_ = surface_->speed();
    eye = surface_->camera().eye;
    forward = surface_->camera().forward;
    cameraUp = surface_->camera().up;
  } else if (civilization_ && !debug_) {
    double original = glm::length(eye) - def_.radius - altitude;
    auto survey = civilization_->elevation(up, original);
    if (survey != original) {
      eye = up * (def_.radius + survey + altitude);
      scene.transform(player_).position = eye - up * altitude;
    }
  }
  if(highwayCamera_ && !highwayCamera_->walking) {
    eye=highwayCamera_->position;
    forward=highwayCamera_->forward;
    cameraUp=unitDirection(eye);
  }
  auto &pose = scene.transform(camera_);
  const PlanetFrame system{config_.farOrigin ? D{1.e9, -2.e9, 3.e9} : D{}};
  pose.position = system.global(eye);
  pose.rotation = glm::quat(glm::quatLookAtRH(forward, cameraUp));
  // The entire near rectangle must fit inside the swept 90 mm eye sphere.
  const float corner = std::tan(.5f * lens.verticalFov) * std::hypot(1.f, float(w) / h);
  lens.nearPlane = surface_ ? .085f / std::hypot(1.f, corner)
                            : static_cast<float>(std::clamp(altitude * .001, .08, 1000.));
  lens.farPlane = 6.e7f;
  frame.viewProjection =
      scene.cameraViewProjection(camera_, float(w) / h, pose.position);
  frame.reverseNear = lens.nearPlane;
  draw(frame, system.planet(pose.position), forward);
  if (surface_ && ready_)
    surface_->draw(frame, w, h);
}
void Session::draw(Frame &frame, D eye, D forward) {
  frame.draws.clear();
  frame.residentMeshes.clear();
  frame.visible = frame.culled = 0;
  frame.eyeWorld = {};
  frame.materialOrigin = glm::vec3(glm::mod(eye, D{65536.}));
  // The atmospheric column ends at the free surface. The tone pass
  // integrates the remaining submerged segment separately.
  const double wetPath = surface_ ? surface_->eyeDepth() : 0.;
  frame.altitude = float(std::max(0., glm::length(eye) - def_.radius + wetPath));
  const D up = state_.up;
  const auto north = glm::cross(up, east_);
  if (!landing_)
    environment_->initializeSite(up);
  double urbanDensity = 0.;
  if (civilization_ && state_.altitude < 10000.) {
    if (const auto survey = civilization_->activeSurvey()) {
      const auto center = survey->site.candidates.at(survey->site.chosen.value()).up;
      const double distance = glm::distance(up, center) * def_.radius;
      urbanDensity = urbanSkyglow(*survey)
                   * (1. - glm::smoothstep(survey->grid->extent(), 9000., distance))
                   * (1. - glm::smoothstep(100., 10000., state_.altitude));
    }
  }
  const auto sun = environment_->light(frame, up, state_.altitude, urbanDensity, ready_).sun;
  if (surface_ && surface_->eyeDepth() > 0)
    frame.atmosphere.weatherSurface.w = -surface_->eyeDepth();
  const float width = float(std::clamp(state_.altitude * 3., 16., 50000.));
  frame.shadows = config_.shadows && state_.altitude < 20000;
  frame.shadowStrength = 1.f - glm::smoothstep(13000.f,20000.f,float(state_.altitude));
  auto center =
      glm::vec3(forward * std::min<double>(width * .45, state_.altitude * 1.5));
  auto projection =
      glm::orthoRH_ZO(-width, width, -width, width, .1f, 6 * width);
  projection[1][1] *= -1;
  auto view = glm::lookAtRH(center + glm::vec3(sun) * 3.f * width, center,
                            glm::vec3(std::abs(glm::dot(sun,north))>.98?east_:north));
  frame.light.direction = glm::vec3(sun);
  frame.light.shadowViewProjection = projection * view;
  Material m;
  m.roughness = .81f;
  for (const auto &tile : stream_.uploads())
    frame.residentMeshes.emplace_back(tile, &tile->mesh);
  for (const auto &tile : stream_.active()) {
    auto mesh = surface_ ? surface_->terrainMesh(tile) : std::shared_ptr<const Mesh>(tile, &tile->mesh);
    frame.residentMeshes.push_back(mesh);
    const auto model =
        glm::translate(glm::mat4(1), relativeFloat(tile->origin, eye));
    const auto first = frame.draws.size();
    submitInstance(frame, {mesh, {}}, model, {&m, 1});
    environment_->terrain(frame,first,*tile);
    if (debug_)
      for (auto i = first; i < frame.draws.size(); ++i)
        frame.draws[i].debugLevel = 1 + tile->patch.tile.level;
  }
  terrainVisible_ = frame.visible;
  frame.blendSphere={};
  const bool localCity=district_ && !debug_ && state_.altitude<10000. &&
      glm::distance(state_.up,unitDirection(anchor_->originPlanet()))*def_.radius<8900.;
  if(localCity) district_->drawFlight(frame,eye);
  if (civilization_ && !civilization_->draw(frame,eye,state_.altitude,debug_,localCity?districtLayout_:std::nullopt)
      && (config_.route=="settlements" || config_.route=="unified-handoff" || !presented_))
    ready_=false;
  if (roads_ && !debug_ && stream_.stats().epoch>=roadEpoch_ &&
      (!civilization_->engineering(state_.altitude) || localCity)) {
    const float alpha=civilization_->pavementCoverage(state_.altitude);
    if(alpha>0.f) {
      auto first=frame.draws.size();
      roads_->draw(frame,eye);
      for(auto i=first;i<frame.draws.size();++i) frame.draws[i].coverage.upper=alpha;
    }
  }
  if (!debug_ && state_.altitude < 200.) {
    std::vector<glm::dvec4> reserves;
    if (civilization_)
      reserves = civilization_->surveyReserves();
    if (frame.blendSphere.w > 0.f)
      reserves.emplace_back(glm::normalize(eye + D(frame.blendSphere)), frame.blendSphere.w);
    if (surface_)
      surface_->reserveCargo(reserves);
    natureVisible_ = environment_->plants(frame, def_, stream_.active(), eye, glm::mat4(1.f), reserves);
  }
  // Loading submissions advance the upload fence, but offscreen itineraries
  // never present or capture their partial city pages.
  if (config_.headless && !ready_) {
    frame.atmosphere = {};
    if (config_.planetPlay || config_.route=="settlements")
      frame.draws.clear();
  }
}
void Session::submitted(const RenderStats &gpu, const Frame &,
                        unsigned index, double ms) {
  const auto &s = stream_.stats();
  if (ready_ && !presented_ && mode_ == Mode::OrbitFlight && config_.planetPlay)
    std::clog << "[PlanetUnified] mode=orbit frame=" << index << " altitude=" << state_.altitude << '\n';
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
    for (auto count : natureVisible_)
      stats_ << ',' << count;
    const auto work = surface_ ? surface_->takeWork() : PlanetSurface::Work{};
    stats_ << ',' << work.jointMicros << ',' << work.meshBuilds
           << ',' << gpu.skinUploadBytes << ',' << gpu.paletteBytes
           << ',' << work.hudBuilds << ',' << work.bedBuilds << ',' << work.animationMicros + work.jointMicros;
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
  if(roads_) {
    auto w=roads_->work();
    std::clog << std::format("[Pavement] built={} retired={} active={} bytes={} mesh_ms={} cook_ms={}\n",
        w.built,w.retired,w.active,w.bytes,w.meshMs,w.cookMs);
  }
  if (config_.site=="city_portal_walk" && config_.frames>=240 && (!surface_ || surface_->walked()<3.))
      throw std::runtime_error("street walker did not transfer to the highway motor");
  if (mode_ == Mode::GroundedDistrict)
    syncPlayer(1.75);
  if (district_)
    district_->finish();
  const bool committed = ready_ || (district_ && !landing_);
  if (committed) environment_->finish(config_);
  if (stats_.is_open())
    stats_.close();
  if (tiles_.is_open())
    tiles_.close();
  if (events_.is_open())
    events_.close();
  if (committed && (slot_ || !config_.worldState.empty())) {
    const auto axes = Tangent::at(state_.up).axes;
    const D facing = glm::cross(state_.up, east_) * std::cos(state_.heading) +
                     east_ * std::sin(state_.heading);
    state_.heading =
        std::atan2(glm::dot(facing, axes[0]), glm::dot(facing, axes[1]));
    if (slot_) {
      slot_->expedition=state_;
      slot_->pitch=pitch_;
      slot_->hour=environment_->hour();
      slot_->weather=environment_->weatherState();
      slot_->grounded=mode_==Mode::GroundedDistrict;
      if (district_ && mode_ == Mode::GroundedDistrict) district_->capture(*slot_);
      saveWorld(config_.worldSave,def_,*slot_);
      state_.revision=slot_->expedition.revision;
      std::clog << std::format("[WorldSave] saved revision={} grounded={} hour={}\n",
          state_.revision,slot_->grounded,slot_->hour);
    } else checkpoint(config_.worldState, def_, state_);
  }
  const auto &s = stream_.stats();
  std::clog << "[Planet] epoch=" << s.epoch
            << " active=" << stream_.active().size()
            << " generated=" << s.generated << " evicted=" << s.evicted
            << " cancelled=" << s.cancelled << " walked_m=" << walked_
            << " revision=" << state_.revision << '\n';
}
} // namespace omg::planet
