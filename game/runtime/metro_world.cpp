#include "game/runtime/metro_world.hpp"
#include <algorithm>
#include <format>
#include <iostream>
#include <stdexcept>

namespace omg::city::metro {
namespace {
using D = glm::dvec3;
using V = glm::vec3;

// The warped survey has a margin beyond the administrative polygon. Use
// the inscribed circle of the actual outer contour, not an assumed grid.
double inscribed(const Plan &p) {
  if (!p.side || p.cells.size() != size_t(p.side) * p.side)
    throw std::invalid_argument("invalid metropolitan survey dimensions");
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
                       std::shared_ptr<const GlobalPlan> world,
                       bool interactive)
    : catalog_(catalog), world_(std::move(world)), interactive_(interactive) {
  for (auto &p : world_->places)
    if (!p.parent && p.type <= SettlementType::SmallCity)
      sites_.push_back(&p);
}
Catchment WorldLayer::catchment(const Place &p) const {
  return Catchment(world_->land.at(p.region).urban);
}
const Place *WorldLayer::select(const planet::FlightPose &state,
                                std::optional<Id> landing) const {
  const Place *candidate = nullptr;
  double best = 1.;
  if (!landing && state.altitude >= 80000.)
    return nullptr;
  for (auto site : sites_) {
    if (landing) {
      if (*landing == site->id)
        return site;
      continue;
    }
    double d = glm::distance(state.up, site->up) * world_->config.world.radius;
    double a = catchment(*site).priority(d, state.altitude, site == site_);
    if (a < best) {
      best = a;
      candidate = site;
    }
  }
  return candidate;
}
bool WorldLayer::update(const Place *next, const planet::FlightPose &state,
                        double seconds, bool immediate, size_t regionalPages) {
  seconds_ = seconds;
  double step = std::min(seconds, .05) / .56;
  departing_ = next != site_;
  if (departing_) {
    // A competing destination can win while the current survey still covers
    // the eye. Return its pixels to the planet before replacing the layer.
    if (!immediate && opacity_ > 0. && warmth_ > step) {
      warmth_ -= step;
      visibility(state);
      return false;
    }
    cover_.clear();
    staged_ = 0;
    departing_ = false;
    city_.reset();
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
  if (!display_)
    return true;
  if (!city_) {
    try {
      if (!display_->poll())
        return false;
    } catch (const std::runtime_error &error) {
      if (!interactive_)
        throw;
      std::cerr << "Metropolitan survey failed place=" << site_->id
                << " error=" << error.what() << '\n';
      // Do not retry a failed site every frame while the eye is stationary.
      display_.reset();
      return true;
    }
    city_ = display_->snapshot();
    auto &p = city_->plan;
    radius_ = inscribed(p);
    if (interactive_ && state.altitude > 5000.) {
      for (unsigned i = 0; i < city_->overview.size(); ++i) {
        const auto &mesh = city_->overview[i].mesh;
        const auto &bounds = mesh.bounds;
        auto center = (bounds.maximum + bounds.minimum) * .5f;
        if (!mesh.indices.empty() &&
            glm::length(center) - glm::distance(center, bounds.minimum) <
                radius_)
          cover_.push_back(i);
      }
    }
    reach_ =
        std::min(catchment(*site_).radius,
                 std::max({radius_ * 1.35, 22000.,
                           glm::length(p.cells[p.core].center) * 1.5 + 1000.}));
    std::cout << "Published region=" << site_->region << " place=" << site_->id
              << " layout=" << p.revision << " roads=" << p.streets.size()
              << " buildings=" << p.totals.buildings
              << " fields=" << city_->farms
              << " regional_pages=" << regionalPages << '\n';
  }
  // Allow the camera to travel while the GPU warms up, but leave the
  // planetary ground fully visible until the initial cover is complete.
  if (warmth_ || staged_ == cover_.size())
    warmth_ = std::min(1., warmth_ + step);
  visibility(state);
  return true;
}
void WorldLayer::retry(Id place) {
  if (site_ && !display_ && site_->id == place)
    site_ = nullptr;
}
std::optional<std::pair<D, double>> WorldLayer::destination() const {
  if (!city_)
    return std::nullopt;
  const auto &p = city_->plan;
  return std::pair{p.up(p.cells[p.core].center),
                   std::clamp(65. * std::sqrt(p.budget.target), 900., 3800.)};
}
void WorldLayer::visibility(const planet::FlightPose &state) {
  double d = glm::distance(state.up, site_->up) * world_->config.world.radius;
  opacity_ = float(glm::smoothstep(0., 1., warmth_) *
                   (1. - glm::smoothstep(.79, 1., d / reach_)) *
                   planet::altitudeCoverage(state.altitude, 14000., 70000.));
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
void WorldLayer::warmup(Frame &frame, double altitude) {
  // Keep each prefix alive through submission, including initially culled
  // casters which the shadow pass sees only later in the descent. Drain it
  // gradually after arrival. Visible meshes then live on via ordinary draws.
  constexpr size_t limit = 12, budget = 4 * 1024 * 1024;
  if (departing_ || (warmth_ >= 1. && altitude < 4800.)) {
    staged_ -= std::min(limit, staged_);
    if (!staged_ && !departing_)
      cover_.clear(); // Arrival is complete. Do not prefetch again on ascent.
  } else {
    size_t bytes = 0;
    auto start = staged_;
    while (staged_ < cover_.size() && staged_ - start < limit) {
      auto size = meshBytes(city_->overview[cover_[staged_]].mesh);
      if (bytes && bytes + size > budget)
        break;
      bytes += size;
      ++staged_;
    }
  }
  for (size_t i = 0; i < staged_; ++i)
    frame.residentMeshes.emplace_back(city_, &city_->overview[cover_[i]].mesh);
}

bool WorldLayer::draw(Frame &frame, D eye, double altitude) {
  if (city_ && !cover_.empty())
    warmup(frame, altitude);
  if (!city_ || !opacity_)
    return !display_ || (city_ && warmth_ == 1.);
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
