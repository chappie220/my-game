#include "game/runtime/metro_view.hpp"
#include <algorithm>
#include <format>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <iostream>
#include <unordered_set>

namespace omg::city::metro {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
constexpr V up{0, 0, 1};
double height(const CityModel &city, Point q) {
  auto &p = city.plan;
  auto i = city.index.locate(p, q);
  if (i == none)
    return 0.;
  return city.surface.height(p, i, q);
}
// Select an actual surface street near the requested center. Keep the camera
// off elevated corridors and away from bridge approaches.
struct Stand {
  Point at, forward;
};
Stand street(const Plan &p, unsigned center) {
  auto &c = p.cells[p.centers.at(center).cell];
  std::vector<Point> elevated;
  for (auto &node : p.nodes)
    if (node.elevated && glm::distance(node.point, c.center) < 1300.)
      elevated.push_back(node.point);
  double best = -1.e12;
  Stand result{c.center, {0., 1.}};
  for (auto &s : p.streets) {
    if (s.crossing != Crossing::Surface || s.kind > StreetClass::Residential ||
        s.kind < StreetClass::Primary || !p.cells[s.cell].built())
      continue;
    auto a = p.nodes[s.a].point, b = p.nodes[s.b].point;
    if (glm::distance(a, c.center) < glm::distance(b, c.center))
      std::swap(a, b);
    double distance = glm::distance(a, c.center);
    if (distance > 1000.)
      continue;
    auto direction = glm::normalize(b - a);
    auto at = glm::mix(a, b, .42);
    auto &owner = p.cells[s.cell];
    double score = 2.7 * s.width - .047 * distance + 16. * owner.density -
                   200. * owner.slope;
    score -= .04 * std::abs(glm::distance(a, b) - 126.);
    if (std::ranges::any_of(
            elevated, [&](Point q) { return glm::distance(q, at) < 150.; }))
      score -= 150.;
    if (score > best) {
      result = {at + Point(direction.y, -direction.x) * (s.width * .215),
                direction};
      best = score;
    }
  }
  return result;
}
} // namespace
View::View(const RuntimeConfig &config, ResourceManager &catalog, Entity camera,
           std::shared_ptr<const GlobalPlan> g, Id place)
    : camera_(camera), ortho_(config.orthographic), motion_(config.moveCamera),
      shadows_(config.shadows), interactive_(!config.frames),
      traverseFrames_(config.route == "metro" ? config.frames : 0),
      descentFrames_(config.route == "metro-descent" ? config.frames : 0) {
  if (descentFrames_)
    ortho_ = true;
  if (config.cityView == "bridge")
    mode_ = Mode::Bridge;
  if (config.cityView == "street")
    mode_ = Mode::Street;
  if (config.cityView == "junction")
    mode_ = Mode::Junction;
  if (config.cityView == "skyline" || motion_)
    mode_ = Mode::Skyline;
  if (g) {
    auto options = config.metroOptions;
    auto key = std::format("world/{}/{}/{}/{}/{}/{}", g->id, place,
                           options.target, options.development,
                           options.jurisdiction, options.extraCenters);
    display_.emplace(
        catalog, key, [g, place, options] { return plan(*g, place, options); },
        config.cityChanges);
  } else {
    auto s = study(std::string_view(config.settlement).substr(6));
    display_.emplace(
        catalog, std::string(s.key), [s] { return plan(s); },
        config.cityChanges);
  }
}
void View::frameSite(const CityModel &city, float aspect) {
  const auto &p = city.plan;
  bool animate = initialized_;
  if (animate && ortho_) {
    // Start the perspective flight at the same ground footprint.
    current_ = current_.perspective();
    ortho_ = false;
  }
  initialized_ = true;
  target_ = p.cells[p.centers.at(center_).cell].center;
  yaw_ = -.52;
  auto stand = street(p, center_);
  switch (mode_) {
  case Mode::Overview: {
    Point lo{1.e12}, hi{-1.e12};
    for (auto &cell : p.cells)
      if (cell.built())
        for (auto q : cell.corners) {
          lo = glm::min(lo, q);
          hi = glm::max(hi, q);
        }
    target_ = (lo + hi) * .5;
    yaw_ = 0.;
    pitch_ = ortho_ ? 1.57079 : 1.15;
    auto extent = std::max((hi.x - lo.x) / aspect, hi.y - lo.y);
    range_ = extent * (ortho_ ? 1.11 : 1.24);
    break;
  }
  case Mode::Skyline:
    range_ = std::min(1480.,
                      std::max(450., .72 * std::sqrt(p.budget.target) * 1000.));
    pitch_ = .308;
    yaw_ = 1.04;
    break;
  case Mode::Junction:
    target_ = stand.at + stand.forward * (p.pitch * .145);
    range_ = 164.;
    pitch_ = .86;
    yaw_ = -std::atan2(stand.forward.x, stand.forward.y) - .39;
    break;
  case Mode::Bridge: {
    const Link *best = nullptr;
    double nearest = 1.e20;
    for (auto &l : p.links) {
      if (l.deck.empty())
        continue;
      double d = glm::distance(target_, Point(l.deck[l.deck.size() / 2]));
      if (d < nearest) {
        best = &l;
        nearest = d;
      }
    }
    if (!best) {
      if (!animate)
        throw std::invalid_argument(
            "this metropolitan survey contains no river bridge");
      mode_ = Mode::Skyline;
      frameSite(city, aspect);
      return;
    }
    auto &deck = best->deck;
    auto forward = glm::normalize(Point(deck.back() - deck.front()));
    if (glm::distance(target_, Point(deck.front())) <
        glm::distance(target_, Point(deck.back())))
      forward = -forward;
    target_ = Point(deck[deck.size() / 2]);
    yaw_ = -std::atan2(forward.x, forward.y) + .51;
    pitch_ = .385;
    range_ =
        std::clamp(.58 * glm::distance(deck.front(), deck.back()), 340., 1400.);
    break;
  }
  case Mode::Street:
    target_ = stand.at;
    range_ = 1.86;
    pitch_ = -.135;
    yaw_ = -std::atan2(stand.forward.x, stand.forward.y);
    break;
  }
  desiredRange_ = range_;
  if (animate) {
    flight_.emplace(current_, pose(city));
    redirect_ = true;
  }
  std::cout << std::format(
      "Metro camera={} center={} role={} x={:.2f} y={:.2f} range={:.2f}\n",
      unsigned(mode_), p.centers.at(center_).id, name(p.centers[center_].role),
      target_.x, target_.y, range_);
}
Shot View::pose(const CityModel &city) const {
  auto &p = city.plan;
  bool walking = mode_ == Mode::Street;
  auto aim =
      project(p, target_, height(city, target_) + (walking ? range_ : 1.));
  Shot shot{aim, yaw_, pitch_, range_, glm::radians(walking ? 67. : 52.)};
  if (!walking)
    shot.eye -= shot.forward() * range_;
  shot.datum = project(p, Point(shot.eye), height(city, Point(shot.eye))).z;
  return shot;
}

Shot View::travel(const CityModel &city, unsigned index) {
  auto &p = city.plan;
  if (!traverse_) {
    traverse_.emplace(p);
    std::cout << std::format(
        "Metro traverse from={} to={} distance_m={:.2f} frames={}\n",
        p.districts[p.cells[traverse_->before].district].id,
        p.districts[p.cells[traverse_->after].district].id,
        traverse_->to - traverse_->from, traverseFrames_);
  }
  double t = double(index) / (traverseFrames_ - 1);
  auto &trip = *traverse_;
  auto q = trip.location(t);
  auto cell = city.index.locate(p, q);
  if (cell != none && p.cells[cell].district != none &&
      p.cells[cell].district != routeDistrict_) {
    routeDistrict_ = p.cells[cell].district;
    auto &d = p.districts[routeDistrict_];
    std::cout << std::format(
        "Metro crossing frame={} district={} role={} density={:.4f}\n", index,
        d.id, name(d.role), p.cells[cell].density);
  }
  auto ease = glm::smoothstep(0., 1., t);
  auto altitude = std::lerp(475., 178., ease);
  auto eye = project(p, q, height(city, q) + altitude);
  auto yaw = -std::atan2(trip.direction.x, trip.direction.y) + .27 - .49 * ease;
  double pitch = .555 + .37 * ease;
  return {eye, yaw, pitch, altitude / std::sin(pitch), glm::radians(57.)};
}

void View::warmDestination(Frame &frame, float aspect) {
  // A near-vertical descent briefly culls the entire skyline. Returning
  // those buffers on the single frame that reveals the horizon stalls input.
  if (flight_ && redirect_) {
    redirect_ = false;
    auto city = display_->snapshot();
    // A tilted lens at approach altitude can see behind tower roofs
    // which will occlude the same sector after reaching the street.
    std::array<glm::mat4, 9> views;
    for (unsigned j = 0; j < views.size(); ++j) {
      auto shot = flight_->sample(1. - .05 * j);
      Camera camera;
      camera.nearPlane = .12f;
      camera.farPlane = float(std::max(400000., 2. * shot.range));
      camera.verticalFov = float(shot.fov);
      auto orientation = glm::lookAtRH(V{}, V(shot.forward()), up);
      views[j] = camera.projection(aspect) * orientation *
                 glm::translate(glm::mat4{1}, -V(shot.eye));
    }
    std::unordered_set<const Mesh *> previous;
    for (auto &v : frame.draws)
      previous.insert(v.mesh.get());
    for (auto &v : frame.residentMeshes)
      previous.insert(v.get());
    destination_.clear();
    auto include = [&](const Mesh &mesh) {
      if (!mesh.indices.empty() &&
          std::ranges::any_of(views, [&](const auto &vp) {
            return intersectsFrustum(mesh.bounds, vp);
          }))
        destination_.emplace_back(city, &mesh);
    };
    include(city->horizon);
    for (auto &chunk : city->overview)
      include(chunk.mesh);
    auto pending = std::partition(
        destination_.begin(), destination_.end(),
        [&](auto &mesh) { return previous.contains(mesh.get()); });
    prepared_ = size_t(pending - destination_.begin());
  }
  frame.residentMeshes.clear();
  if (!flight_ || (descentFrames_ && current_.eye == flight_->to.eye)) {
    destination_.clear();
    prepared_ = 0;
    return;
  }
  size_t bytes = 0;
  auto prefix = prepared_;
  while (prepared_ < destination_.size() && prepared_ - prefix < 12) {
    auto size = meshBytes(*destination_[prepared_]);
    if (bytes && bytes + size > 4 * 1024 * 1024)
      break;
    bytes += size;
    ++prepared_;
  }
  frame.residentMeshes.insert(frame.residentMeshes.end(), destination_.begin(),
                              destination_.begin() + prepared_);
}
bool View::update(Frame &frame, Scene &scene, const Window &window,
                  const FrameTiming &timing, float aspect,
                  unsigned frameIndex) {
  auto city = display_->poll();
  if (!city)
    return false;
  auto &p = city->plan;
  auto &keys = window.input();
  auto input = interactive_ ? window.controls() : Controls{};
  double dt = std::min(.05, timing.variableDelta);
  if (!interactive_ && !motion_)
    dt = 0.;
  if (descentFrames_) {
    if (!initialized_) {
      frameSite(*city, aspect);
      current_ = pose(*city);
    }
    double t = double(frameIndex) / (descentFrames_ - 1);
    if (t > .04) {
      if (!flight_) {
        mode_ = Mode::Street;
        frameSite(*city, aspect);
      }
      current_ = flight_->sample((t - .04) / .84);
    }
  } else if (traverseFrames_)
    current_ = travel(*city, frameIndex);
  else {
    if (!initialized_)
      frameSite(*city, aspect);
    for (unsigned i = 0; i < 5; ++i)
      if (interactive_ && keys.button(Key(30 + i)).pressed) {
        mode_ = Mode(i);
        frameSite(*city, aspect);
      }
    if (interactive_ &&
        (keys.button(Key::left).pressed || keys.button(Key::right).pressed)) {
      auto n = unsigned(p.centers.size());
      center_ = (center_ + (keys.button(Key::left).pressed ? n - 1 : 1)) % n;
      if (mode_ == Mode::Overview)
        mode_ = Mode::Skyline;
      frameSite(*city, aspect);
    }
    if (flight_) {
      current_ = flight_->advance(timing.elapsed);
      if (flight_->arrived())
        flight_.reset();
    } else {
      bool walking = mode_ == Mode::Street;
      yaw_ += input.drag * .005;
      if (motion_ && frameIndex)
        yaw_ += dt * .25;
      if (interactive_ && keys.mouseWheel().y)
        desiredRange_ = std::clamp(
            desiredRange_ * std::exp(-.145 * keys.mouseWheel().y),
            walking ? 1.7 : 9., walking ? 180. : p.pitch * p.side * 1.55);
      range_ = std::lerp(range_, desiredRange_, 1. - std::exp(-dt * 13.));
      pitch_ = std::clamp(pitch_ + dt * (int(keys.button(Key::up).down) -
                                         int(keys.button(Key::down).down)),
                          walking ? -1.45 : .04, 1.57079);
      Point right{std::cos(yaw_), std::sin(yaw_)}, forward{-right.y, right.x};
      double speed = walking ? std::max(5., range_) : range_ * .44;
      if (input.sideways || input.forward) {
        auto next = target_ + dt * speed *
                                  (double(input.sideways) * right +
                                   double(input.forward) * forward);
        if (city->index.locate(p, next) != none)
          target_ = next;
      }
      current_ = pose(*city);
    }
  }
  auto eye = current_.eye;
  auto look = current_.forward();
  auto floor = height(*city, Point(eye));
  auto minHeight = project(p, Point(eye), floor).z;
  eye.z = std::max(eye.z, minHeight + 1.7);
  auto &transform = scene.transform(camera_);
  transform.position = eye;
  transform.rotation = glm::quatLookAtRH(V(look), up);
  auto &lens = *scene.entities().get<Camera>(camera_);
  lens.mode = ortho_ ? Projection::Orthographic : Projection::Perspective;
  lens.nearPlane = ortho_ ? 1.f : .12f;
  lens.farPlane = float(std::max(400000., current_.range * 2.));
  lens.orthographicHeight = float(current_.range);
  lens.verticalFov = float(current_.fov);
  frame.orthographic = ortho_;
  warmDestination(frame, aspect);
  frame.draws.clear();
  frame.visible = frame.culled = 0;
  frame.viewProjection = scene.cameraViewProjection(camera_, aspect, eye);
  frame.reverseNear = ortho_ ? 0.f : lens.nearPlane;
  frame.eyeWorld = {};
  frame.materialOrigin = V(eye);
  auto altitude = eye.z - minHeight;
  frame.altitude = float(altitude);
  frame.clear = {.261, .48, .847};
  frame.sky = {0, 0, 1, .16};
  frame.fog = {.684, .885, 1.106,
               ortho_ ? 0.f
                      : float(glm::smoothstep(.08, .54, current_.fov) *
                              std::min(.00011, .071 / std::max(1., altitude)))};
  frame.exposure = 1.08f;
  auto sun = glm::normalize(V{-.54, -.68, .76});
  float radius = std::clamp(float(current_.range * .88), 91.f, 2700.f);
  auto shift =
      V(look) * std::min(.59f * radius, float(current_.range * .79 + 28.));
  auto shadow = glm::orthoRH_ZO(-radius, radius, -radius, radius, 1.f,
                                6 * radius + 450.f);
  shadow[1][1] *= -1;
  frame.shadows = shadows_ && altitude < 5700.;
  frame.shadowStrength = 1.f - glm::smoothstep(3400.f, 5700.f, frame.altitude);
  frame.light = {sun, shadow * glm::lookAtRH(shift + sun * (3 * radius + 200.f),
                                             shift, up)};
  frame.light.intensity = 5.1f;
  return display_->draw(
      frame, glm::translate(glm::mat4{1}, -V(eye)), Point(eye), altitude,
      (traverseFrames_ || descentFrames_) && frameIndex ? 1. / 30.
                                                        : timing.elapsed);
}
} // namespace omg::city::metro
