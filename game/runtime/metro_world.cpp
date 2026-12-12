#include "game/runtime/metro_world.hpp"
#include <algorithm>
#include <format>
#include <iostream>

namespace omg::city::metro {
namespace {
using D = glm::dvec3;
using V = glm::vec3;

// The warped survey has a margin beyond the administrative polygon. Use
// the inscribed circle of the actual outer contour, not an assumed grid.
double inscribed(const Plan &p) {
  double r = std::numeric_limits<double>::max();
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    if (i >= p.side && i + p.side < p.cells.size() && i % p.side &&
        (i + 1) % p.side)
      continue;
    auto &q = p.cells[i].corners;
    for (unsigned k = 0; k < 4; ++k) {
      if (p.neighbor(i, k) != none)
        continue;
      Point a = q[k], e = q[(k + 1) % 4] - a;
      r = std::min(
          r, glm::length(
                 a - e * std::clamp(glm::dot(a, e) / glm::dot(e, e), 0., 1.)));
    }
  }
  return .995 * r;
}

// Avoid switching to a fragment coverage pipeline on tiles wholly inside
// or outside the annulus. Bounds are conservative under a rotated basis.
void feather(Draw &draw, glm::vec4 sphere, bool interior, float opacity) {
  auto &bounds = draw.mesh->bounds;
  auto local = (bounds.maximum + bounds.minimum) * .5f;
  auto center = V(draw.model * glm::vec4(local, 1.f));
  float d = glm::distance(center, V(sphere));
  float radius = glm::distance(local, bounds.minimum);
  auto &mask = draw.coverage;
  if (d - radius >= sphere.w) {
    if (interior)
      mask = {0.f, 0.f};
    return;
  }
  if (!interior)
    mask = {opacity, 1.f};
  if (d + radius > sphere.w * .8f)
    mask.region =
        interior ? Coverage::Region::Interior : Coverage::Region::Exterior;
}
} // namespace
WorldLayer::WorldLayer(ResourceManager &catalog,
                       std::shared_ptr<const GlobalPlan> world)
    : catalog_(catalog), world_(std::move(world)) {
  for (auto &p : world_->places)
    if (!p.parent && p.type <= SettlementType::SmallCity)
      sites_.push_back(&p);
}
double WorldLayer::reach(const Place &p) const {
  if (site_ == &p && city_)
    return reach_;
  return std::clamp(2.2 * std::sqrt(world_->land.at(p.region).urban) + 6000.,
                    22000., 110000.);
}
const Place *WorldLayer::select(const planet::Expedition &state,
                                std::optional<Id> landing) const {
  const Place *candidate = nullptr;
  double best = 1.;
  if (!landing && state.altitude >= 72000.)
    return nullptr;
  for (auto site : sites_) {
    if (landing) {
      if (*landing == site->id)
        return site;
      continue;
    }
    double d = glm::distance(state.up, site->up) * world_->config.world.radius;
    double a = d / reach(*site);
    if (site == site_)
      a *= .91;
    if (a < best) {
      best = a;
      candidate = site;
    }
  }
  return candidate;
}
bool WorldLayer::update(const Place *next, planet::Expedition &state,
                        double seconds, bool landing, size_t regionalPages) {
  seconds_ = seconds;
  if (next != site_) {
    city_ = nullptr;
    display_.reset();
    warmth_ = opacity_ = 0.;
    site_ = next;
    if (site_) {
      auto place = site_->id;
      display_.emplace(
          catalog_, std::format("world/{}/{}", world_->id, place),
          [world = world_, place] { return plan(*world, place); },
          std::filesystem::path{}, false);
    }
  }
  if (!site_)
    return true;
  if (!city_) {
    city_ = display_->poll();
    if (!city_)
      return false;
    auto &p = city_->plan;
    radius_ = inscribed(p);
    reach_ = std::max({radius_ * 1.35, 22000.,
                       glm::length(p.cells[p.core].center) * 1.5 + 1000.});
    std::cout << "Published region=" << site_->region << " place=" << site_->id
              << " layout=" << p.revision << " roads=" << p.streets.size()
              << " buildings=" << p.totals.buildings
              << " fields=" << city_->farms
              << " regional_pages=" << regionalPages << '\n';
  }
  auto &p = city_->plan;
  if (landing) {
    state.up = p.up(p.cells[p.core].center);
    state.altitude = std::clamp(65. * std::sqrt(p.budget.target), 900., 3800.);
  }
  warmth_ = std::min(1., warmth_ + std::min(seconds, .05) / .56);
  double d = glm::distance(state.up, site_->up) * p.world.radius;
  opacity_ = float(glm::smoothstep(0., 1., warmth_) *
                   (1. - glm::smoothstep(.79, 1., d / reach_)) *
                   (1. - glm::smoothstep(42000., 70000., state.altitude)));
  return true;
}
double WorldLayer::elevation(D up, double fallback) const {
  if (!city_ || !opacity_)
    return fallback;
  auto &p = city_->plan;
  auto q = chart(p, up);
  auto i = city_->index.locate(p, q);
  if (i == none)
    return fallback;
  auto weight = 1. - glm::smoothstep(.8, 1., glm::length(q) / radius_);
  return std::lerp(fallback, city_->surface.height(p, i, q), opacity_ * weight);
}
bool WorldLayer::draw(Frame &frame, D eye, double altitude) {
  if (!city_ || !opacity_)
    return !site_ || (city_ && warmth_ == 1.);
  auto &p = city_->plan;
  glm::mat4 model{glm::mat3(p.frame.axes)};
  model[3] = glm::vec4(planet::relativeFloat(p.frame.origin, eye), 1);
  frame.blendSphere = {V(model[3]), float(radius_)};
  for (auto &draw : frame.draws)
    feather(draw, frame.blendSphere, false, opacity_);
  auto start = frame.draws.size();
  bool ready = display_->draw(frame, model, chart(p, glm::normalize(eye)),
                              altitude, seconds_, opacity_);
  for (auto i = start; i < frame.draws.size(); ++i)
    feather(frame.draws[i], frame.blendSphere, true, opacity_);
  std::erase_if(frame.draws, [](const Draw &d) { return d.coverage.empty(); });
  return ready && warmth_ == 1.;
}
} // namespace omg::city::metro
