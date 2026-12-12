#include "game/runtime/civilization_session.hpp"
#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/replay.hpp"
#include "game/runtime/settlement_landscape.hpp"
#include <algorithm>
#include <iostream>

namespace omg::city {
namespace {
using D = glm::dvec3;
GlobalPlan load(const RuntimeConfig &c) {
  if (!c.cityPlan.empty())
    return replay(c.cityPlan);
  GlobalConfig spec;
  spec.world.seed = c.seed;
  spec.level = c.regionLevel.value_or(spec.level);
  spec.population = c.population.value_or(spec.population);
  return planSettlements(spec);
}
} // namespace
CivilizationSession::CivilizationSession(const RuntimeConfig &c,
                                         ResourceManager &catalog)
    : catalog_(catalog), plan_(std::make_shared<const GlobalPlan>(load(c))),
      stream_(catalog, plan_), overlay_(*plan_, stream_.network()),
      metropolis_(catalog, plan_), locations_(plan_->regions.size()),
      layer_(c.worldLayer), touring_(c.route == "settlements"),
      interactive_(c.frames == 0) {
  for (auto &p : plan_->places)
    locations_[p.region].push_back({p.region, p.id, p.up});
  // An itinerary is selected from the generated world, never from fixture
  // coordinates. Include distant peers as well as rural places and fields.
  auto add = [&](const Place &p) { tour_.push_back({p.region, p.id, p.up}); };
  if (c.center) {
    auto it = std::ranges::find(plan_->places, *c.center, &Place::id);
    if (it == plan_->places.end())
      throw std::invalid_argument("unknown planetary settlement");
    add(*it);
    visit_ = 0;
  }
  for (auto type : {SettlementType::LargeCity, SettlementType::MediumCity,
                    SettlementType::Town, SettlementType::Village,
                    SettlementType::Farmstead}) {
    const Place *best = nullptr;
    double score = -1;
    for (auto &p : plan_->places) {
      if (p.type != type)
        continue;
      double distance = 2.;
      for (auto &other : tour_)
        distance = std::min(distance, glm::distance(other.up, p.up));
      // Prefer a different landmass before selecting another point
      // on the first continent.
      if (std::ranges::none_of(tour_, [&](auto &other) {
            return plan_->survey[p.region].landmass ==
                   plan_->survey[other.region].landmass;
          }))
        distance += 2.;
      if (distance > score) {
        best = &p;
        score = distance;
      }
    }
    if (best && score > .01)
      add(*best);
  }
  if (interactive_ && !touring_) {
    auto largest =
        std::ranges::max_element(plan_->places, {}, &Place::residents);
    if (largest != plan_->places.end() &&
        largest->type == SettlementType::Megacity &&
        !std::ranges::contains(tour_, largest->id, &Destination::place))
      add(*largest);
  }
  if (!plan_->places.empty() && tour_.empty())
    add(plan_->places.front());
  if (!plan_->centers.empty()) {
    auto it =
        std::ranges::max_element(plan_->land, {}, [&](const LandUse &area) {
          unsigned i = unsigned(&area - plan_->land.data());
          return area.farmland > 0
                     ? area.farmland + (locations_[i].empty() ? 1.e20 : 0.)
                     : 0.;
        });
    if (it->farmland > 0) {
      unsigned region = unsigned(it - plan_->land.begin());
      auto farm = plan_->landscape(region);
      if (farm.region->farming.share > 0)
        tour_.push_back({region, 0, farm.anchor});
    }
  }
  if (touring_ && tour_.empty())
    throw std::invalid_argument("no populated tour stops");
  std::cout << "Global plan=" << plan_->id
            << " regions=" << plan_->regions.size()
            << " centers=" << plan_->centers.size()
            << " places=" << plan_->places.size()
            << " corridors=" << plan_->transport.corridors.size()
            << " layer=" << layer_ << " tour_stops=" << tour_.size() << '\n';
}
void CivilizationSession::visit(Destination d, planet::Expedition &state) {
  if (focus_ && focus_->region == d.region && focus_->place == d.place &&
      stream_.status()[d.region].state == Progress::Failed)
    stream_.retry(d.region);
  focus_ = d;
  state.up = d.up;
  state.altitude = 680.;
  state.heading = 0.;
  jumped_ = landing_ = true;
}
bool CivilizationSession::update(planet::Expedition &state,
                                 const Window &window, unsigned frame,
                                 double seconds) {
  jumped_ = false;
  auto &keys = window.input();
  auto pressed = [&](Key key) {
    return interactive_ && keys.button(key).pressed;
  };
  for (unsigned i = 0; i < 7; ++i)
    if (pressed(Key(i ? 29 + i : 39)))
      layer_ = i;
  if (touring_) {
    unsigned stop = frame / 12 % tour_.size();
    if (!visit_ || *visit_ != stop) {
      visit_ = stop;
      visit(tour_[stop], state);
    }
  } else if (visit_ && !focus_ && !frame) {
    visit(tour_.at(*visit_), state);
  } else if (pressed(Key(40)) && !plan_->places.empty()) {
    auto p = std::ranges::min_element(plan_->places, {}, [&](const Place &x) {
      return glm::distance(state.up, x.up);
    });
    visit({p->region, p->id, p->up}, state);
  } else if (pressed(Key::space)) {
    state.altitude = 10000000.;
    focus_.reset();
    landing_ = false;
    jumped_ = true;
  } else if (!tour_.empty() && (pressed(Key::right) || pressed(Key::left))) {
    unsigned step = pressed(Key::right) ? 1u : unsigned(tour_.size() - 1);
    cursor_ = visit_ ? unsigned((*visit_ + step) % tour_.size()) : 0;
    visit_ = cursor_;
    visit(tour_[cursor_], state);
  }
  auto &world = plan_->config.world;
  unsigned i = plan_->climate->snapshot->index(state.up);
  bool regional = state.altitude <= RegionalStream::regionalMeters;
  std::vector<Target> targets;
  if (regional) {
    if (current_ != i) {
      current_ = i;
      auto &r = plan_->regions[i];
      std::cout << "Region index=" << i << " id=" << r.id
                << " landmass=" << plan_->survey[i].landmass << " reason="
                << (plan_->reason[i].empty() ? "inhabited" : plan_->reason[i])
                << '\n';
      if (plan_->land[i].farmland > 0 &&
          !std::ranges::contains(locations_[i], Id{}, &Destination::place)) {
        auto farm = plan_->landscape(i);
        if (farm.region->farming.share > 0)
          locations_[i].push_back({i, 0, farm.anchor});
      }
    }
    targets.push_back({i, 10, {}});
    for (auto j : plan_->regions[i].adjacent)
      targets.push_back({j, 0, {}});
  } else
    current_.reset();
  // Keep an explicitly selected survey while the camera moves from the
  // regional marker to its exact dry building site.
  if (!landing_ && focus_ &&
      (focus_->region != i || state.altitude > 12000. ||
       glm::distance(focus_->up, state.up) * world.radius > 9000.))
    focus_.reset();
  if (!landing_ && state.altitude < 10000.) {
    double nearest =
        focus_ ? .8 * glm::distance(focus_->up, state.up) * world.radius
               : 8000.;
    for (auto d : locations_[i]) {
      double meters = glm::distance(d.up, state.up) * world.radius;
      if (meters < nearest) {
        nearest = meters;
        focus_ = d;
      }
    }
  }
  // A directly visited farm retains its own survey inside the catchment
  // until its local focus expires. Never replace it on the next frame.
  bool local = focus_ && request_ &&
               (!focus_->place || focus_->place == request_->config.settlement);
  const auto *site =
      metropolis_.select(state, (landing_ || touring_ || local) && focus_
                                    ? std::optional{focus_->place}
                                    : std::nullopt);
  if (site) {
    focus_ = Destination{site->region, site->id, site->up};
    targets.push_back({site->region, 100, {}});
    request_.reset();
  } else if (focus_) {
    auto &d = *focus_;
    auto id = d.place ? d.place : derive(plan_->regions[d.region].id, 719);
    if (!request_ || request_->config.settlement != id) {
      auto &request = request_.emplace();
      request.config =
          d.place ? plan_->local(d.place) : plan_->landscape(d.region);
      request.deferPavement = true;
    }
    targets.push_back({d.region, 100, request_});
  } else
    request_.reset();
  stream_.update(targets);
  bool ready = stream_.poll();
  std::erase_if(residents_, [&](auto &pair) {
    return stream_.view(pair.first).local != pair.second.local;
  });
  auto available =
      metropolis_.update(site, state, seconds, landing_, stream_.size());
  if (site) {
    if (available && landing_) {
      landing_ = false;
      jumped_ = true;
    }
    return ready && available;
  }
  if (focus_) {
    auto &d = *focus_;
    auto &status = stream_.status()[d.region];
    if (status.state == Progress::Failed) {
      // Retain the failed slot for inspection and explicit retry. Other
      // destinations remain usable and a scripted tour can advance.
      if (landing_)
        std::cerr << "Survey failed region=" << d.region << " place=" << d.place
                  << " error=" << status.error << '\n';
      landing_ = false;
      return ready;
    }
    if (auto lease = stream_.view(d.region).local) {
      const auto &s = *lease;
      auto up = s.site.candidates.at(*s.site.chosen).up;
      if (landing_) {
        state.up = up;
        state.altitude =
            (s.site.layout.rings + .6) * s.site.layout.spacing * 2.55;
        jumped_ = true;
        landing_ = false;
      }
      if (!residents_.contains(d.region)) {
        // A foundation can lie beyond the lookup radius of the coarse
        // anchor. Revisit it by its exact position after eviction.
        d.up = up;
        for (auto &point : locations_[d.region])
          if (point.place == d.place)
            point.up = up;
        for (auto &point : tour_)
          if (point.region == d.region && point.place == d.place)
            point.up = up;
        auto &r = residents_.try_emplace(d.region, catalog_).first->second;
        r.local = lease;
        r.pages.init(s, targets.back().local->key());
        r.farm = farmMesh(s);
        r.ground = surveySurface(s);
        r.planting = plantStreets(s);
        std::cout << "Published region=" << d.region << " place=" << d.place
                  << " layout=" << s.site.layout.id
                  << " roads=" << s.graph.edges.size()
                  << " buildings=" << s.buildings.size()
                  << " fields=" << s.fields.size()
                  << " regional_pages=" << stream_.size() << '\n';
      }
    }
  }
  return ready && !landing_;
}
bool CivilizationSession::draw(Frame &frame, D eye, double altitude,
                               bool debug) {
  if (debug)
    return true;
  bool ready = metropolis_.draw(frame, eye, altitude);
  auto alpha = layer_ == 0 ? metropolis_.opacity() : 0.f;
  if (alpha < 1.f) {
    auto first = frame.draws.size();
    overlay_.draw(frame, eye, altitude, layer_, stream_.status());
    for (auto i = first; i < frame.draws.size(); ++i)
      frame.draws[i].coverage.lower = alpha;
  }
  for (auto &[i, r] : residents_) {
    auto &s = *r.local;
    auto axis = s.site.candidates.at(*s.site.chosen).up;
    auto basis = planet::Tangent::at(axis * plan_->config.world.radius);
    glm::mat4 model{glm::mat3(basis.axes)};
    model[3] = glm::vec4(planet::relativeFloat(basis.origin, eye), 1);
    auto projection = frame.viewProjection;
    auto shadow = frame.light.shadowViewProjection;
    auto first = frame.draws.size();
    frame.eyeWorld = glm::vec3(basis.local(eye));
    frame.viewProjection = projection * model;
    frame.light.shadowViewProjection = shadow * model;
    std::array<Material, 8> materials{};
    submitInstance(frame, {r.ground, {}}, glm::mat4(1), materials, false);
    ready &= r.pages.draw(frame, r.local, true);
    for (auto &tree : r.planting.trees)
      submitInstance(frame, tree.palm ? r.planting.palm : r.planting.crown,
                     tree.transform, materials);
    if (r.farm) {
      submitInstance(frame, {r.farm, {}}, glm::mat4(1), materials);
    }
    for (auto j = first; j < frame.draws.size(); ++j)
      frame.draws[j].model = model * frame.draws[j].model;
    frame.eyeWorld = {};
    frame.light.shadowViewProjection = shadow;
    frame.viewProjection = projection;
  }
  return ready;
}
} // namespace omg::city
