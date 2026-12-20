#include "game/runtime/civilization_session.hpp"
#include "game/runtime/highway_preview.hpp"
#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/replay.hpp"
#include "game/runtime/settlement_landscape.hpp"
#include <algorithm>
#include <iostream>
#include <limits>
#include <tuple>

namespace omg::city {
namespace {
using D = glm::dvec3;
GlobalPlan settlements(const RuntimeConfig &c) {
  if (!c.cityPlan.empty()) {
    auto plan=replay(c.cityPlan,c.planetMacro.expected());
    c.planetMacro.requireCompatible(plan.config.world.macro);
    return plan;
  }
  GlobalConfig spec;
  spec.world.seed = c.seed;
  spec.world.macro = c.planetMacro.options();
  spec.level = c.regionLevel.value_or(spec.level);
  spec.population = c.population.value_or(spec.population);
  return planSettlements(spec);
}
std::shared_ptr<const GlobalPlan> load(const RuntimeConfig &c) {
  auto plan = std::make_shared<GlobalPlan>(settlements(c));
  planHighways(*plan);
  return plan;
}
} // namespace
CivilizationSession::CivilizationSession(const RuntimeConfig &c,
                                         ResourceManager &catalog)
    : catalog_(catalog), plan_(load(c)), stream_(catalog, plan_),
      overlay_(*plan_, highways()),
      metropolis_(catalog, plan_, !c.frames && c.route != "settlements"),
      locations_(plan_->regions.size()), layer_(c.site=="continent_network_orbit" || c.site=="corridor_bridge_tunnel" ? 5 : c.worldLayer),
      touring_(c.route == "settlements"), interactive_(c.frames == 0),
      coastalReplay_(c.route == "land-coast") {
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
    startAtCenter_ = true;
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
  std::cout << "[Highways] routes=" << highways().routes.size()
            << " pages=" << highways().pages.size()
            << " routing_ms=" << plan_->ms.routing
            << " structures_ms=" << plan_->ms.structures << '\n';
  std::cout << "Global plan=" << plan_->id
            << " regions=" << plan_->regions.size()
            << " centers=" << plan_->centers.size()
            << " places=" << plan_->places.size()
            << " corridors=" << plan_->transport.corridors.size()
            << " layer=" << layer_ << " tour_stops=" << tour_.size() << '\n';
}
std::vector<glm::dvec4> CivilizationSession::surveyReserves() const {
  std::vector<glm::dvec4> reserves;
  const auto reserve = [&](const Snapshot &survey) {
    const auto up = survey.site.candidates.at(survey.site.chosen.value()).up;
    // Reserve the circumcircle of the complete square, including graded lots.
    reserves.emplace_back(up, std::sqrt(2.) * survey.grid->extent());
  };
  // A new survey can already own the street while the previous one fades.
  const auto current = activeSurvey();
  if (current)
    reserve(*current);
  for (const auto &[region, resident] : residents_)
    if (resident.local != current)
      reserve(*resident.local);
  return reserves;
}

Lease CivilizationSession::activeSurvey() const {
  if (!request_ || !focus_ || !focus_->place)
    return {};
  return stream_.view(focus_->region).local;
}

const Place &CivilizationSession::primaryPlace() const {
  if (plan_->places.empty())
    throw std::runtime_error("no settlements in this planetary plan");
  return *std::ranges::max_element(plan_->places, {}, &Place::residents);
}

void CivilizationSession::resumeDistrict(Id place, bool grounded) {
  auto it = std::ranges::find(plan_->places, place, &Place::id);
  if (it == plan_->places.end()) throw std::invalid_argument("unknown saved settlement");
  districtPlace_ = place;
  if (grounded)
    districtVisit_ = Destination{it->region, place, it->up};
  else
    focus_ = Destination{it->region, place, it->up};
}

void CivilizationSession::requestDistrict(std::optional<D> resume, bool animate) {
  // Request a street survey even for a place normally presented as a metro.
  flight_.reset();
  if (startAtCenter_) {
    districtPlace_ = tour_.front().place;
    return;
  }
  if (focus_ && focus_->place) {
    districtPlace_ = focus_->place;
    return;
  }
  const Place *place = &primaryPlace();
  if (resume)
    place = &*std::ranges::min_element(plan_->places, {}, [&](const Place &p) {
      return glm::distance(*resume, p.up);
    });
  districtPlace_ = place->id;
  animateDistrict_ = animate;
  districtVisit_ = Destination{place->region, place->id, place->up};
}

void CivilizationSession::cancelTravel() {
  walkArrival_=false;
  flight_.reset();
  landing_ = false;
  focus_.reset();
}

void CivilizationSession::visit(Destination d, planet::FlightPose &state,
                                bool animate) {
  if (focus_ && focus_->region == d.region && focus_->place == d.place) {
    if (animate && flight_ && !flight_->overview())
      return;
    if (stream_.status()[d.region].state == Progress::Failed)
      stream_.retry(d.region);
  }
  metropolis_.retry(d.place);
  walkArrival_=false;
  focus_ = d;
  landing_ = true;
  if (animate)
    flight_.emplace(state, d.up, world().radius);
  else {
    // A command-line entry and fixed-stop benchmark start at the chosen site.
    state.up = d.up;
    state.altitude = 680.;
    state.heading = 0.;
    jumped_ = true;
  }
}
bool CivilizationSession::coastalGround(const Place& p) const {
  if(p.type<SettlementType::Town||p.type>SettlementType::Hamlet||
     !plan_->survey.at(p.region).coast||!plan_->survey.at(p.region).usable)
    return false;
  const auto ground=planet::sample(world(),p.up);
  return ground.height>=6. && ground.water<.1f &&
         ground.ice<=maximumSettlementIce && glm::dot(ground.normal,p.up)>.9939;
}
void CivilizationSession::enterPlace(const Place& p, planet::FlightPose& state) {
  // Return on a macro-enabled, usable small coastal settlement is a
  // walk-height approach. Other destinations keep the legacy overlook.
  visit({p.region,p.id,p.up},state,true);
  walkArrival_=(coastalReplay_||world().macro.tier!=0)&&coastalGround(p);
  if(walkArrival_)
    std::cout<<"Coastal Enter selection place="<<p.id<<" region="<<p.region<<'\n';
}
void CivilizationSession::land(planet::FlightPose &state, D up,
                               double altitude) {
  if (walkArrival_) {
    const auto ground = planet::sample(world(), up);
    if (ground.height>=6. && ground.water<.1f &&
        ground.ice<=maximumSettlementIce && glm::dot(ground.normal,up)>.9939)
      altitude=1.75;
    else if(coastalReplay_)
      throw std::runtime_error("coastal survey did not publish a dry, walkable anchor");
    else {
      walkArrival_=false;
      std::cerr<<"Coastal landing unavailable; retaining overlook\n";
    }
  }
  if (flight_)
    flight_->land(up, altitude);
  else {
    state.up = up;
    state.altitude = altitude;
    jumped_ = true;
  }
  landing_ = false;
}
bool CivilizationSession::update(planet::FlightPose &state,
                                 const Window &window, unsigned frame,
                                 double seconds, bool globePresented, bool groundControls) {
  jumped_ = false;
  if (flight_) {
    // The checked headless recipe clocks the same spherical flight without
    // tying the number of steps to wall time on software Vulkan.
    state = flight_->advance(coastalReplay_ ? .05 : seconds);
    if (flight_->arrived()) {
      flight_.reset();
      if (walkArrival_) {
        state.pitch=-.10;
        walkArrival_=false;
        if(coastalReplay_) coastalArrived_=true;
      }
    }
  }
  auto &keys = window.input();
  auto pressed = [&](Key key) {
    const bool movement = key == Key::space || key == Key::right || key == Key::left;
    return interactive_ && !(groundControls && movement) && keys.button(key).pressed;
  };
  for (unsigned i = 0; i < 8; ++i)
    if (pressed(Key(i ? 29 + i : 39)))
      layer_ = i;
  if (districtVisit_) {
    visit(*districtVisit_, state, animateDistrict_);
    districtVisit_.reset();
  } else if (coastalReplay_ && globePresented && !coastalStarted_) {
    const Place* selected=nullptr;
    auto score=std::tuple{true, std::numeric_limits<double>::infinity(), Id{}};
    for (const auto &p: plan_->places) {
      // Ground replay deliberately uses a local town/village chart. The
      // metropolitan map's safe destination is a distant aerial overlook.
      if(!coastalGround(p)) continue;
      const auto key=std::tuple{p.role!=Function::Port, glm::distance(state.up,p.up), p.id};
      if (!selected || key<score) { selected=&p; score=key; }
    }
    if (!selected) throw std::runtime_error("no dry coastal town or village for land-coast");
    coastalStarted_=true;
    std::cout << "Coastal flight selected place=" << selected->id
              << " region=" << selected->region << " origin_altitude=" << state.altitude << '\n';
    enterPlace(*selected,state);
  } else if (touring_) {
    unsigned stop = frame / 12 % tour_.size();
    if (!visit_ || *visit_ != stop) {
      visit_ = stop;
      visit(tour_[stop], state);
    }
  } else if (startAtCenter_) {
    // Frame zero can repeat while terrain loads. Consume --center once.
    startAtCenter_ = false;
    visit_ = 0;
    visit(tour_.front(), state);
  } else if (pressed(Key::enter) && !plan_->places.empty()) {
    auto p = std::ranges::min_element(plan_->places, {}, [&](const Place &x) {
      return glm::distance(state.up, x.up);
    });
    enterPlace(*p,state);
  } else if (pressed(Key::space) && (!flight_ || !flight_->overview())) {
    cancelTravel();
    flight_.emplace(state, state.up, world().radius, true);
  } else if (!tour_.empty() && (pressed(Key::right) || pressed(Key::left))) {
    unsigned step = pressed(Key::right) ? 1u : unsigned(tour_.size() - 1);
    visit_ = visit_ ? unsigned((*visit_ + step) % tour_.size()) : 0;
    visit(tour_[*visit_], state, true);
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
  // A survey can straddle regional boundaries. Test physical separation
  // from the actual site and keep it pinned during an explicit approach.
  const bool approaching = landing_ || (flight_ && !flight_->overview());
  if (!approaching && focus_ &&
      (state.altitude > 12000. ||
       glm::distance(focus_->up, state.up) * world.radius > 9000.))
    focus_.reset();
  if (!flight_ && !landing_ && state.altitude < 10000.) {
    double nearest =
        focus_ ? .8 * glm::distance(focus_->up, state.up) * world.radius
               : 8000.;
    auto search = [&](unsigned region) {
      for (const auto &d : locations_[region]) {
        double meters = glm::distance(d.up, state.up) * world.radius;
        if (meters < nearest) {
          nearest = meters;
          focus_ = d;
        }
      }
    };
    search(i);
    for (auto neighbor : plan_->regions[i].adjacent)
      search(neighbor);
  }
  // A directly visited farm retains its own survey inside the catchment
  // until its local focus expires. Never replace it on the next frame.
  bool local = focus_ && request_ &&
               (!focus_->place || focus_->place == request_->config.settlement);
  const bool district = focus_ && districtPlace_ == focus_->place;
  const auto *site = district ? nullptr :
      metropolis_.select(state, (approaching || touring_ || local) && focus_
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
      request.planetFacades = true;
    }
    targets.push_back({d.region, 100, request_});
  } else
    request_.reset();
  stream_.update(targets);
  bool ready = stream_.poll();
  for (auto &[region, resident] : residents_) {
    bool keep = stream_.view(region).local == resident.local;
    double step = interactive_ && !touring_ ? std::min(.05, seconds) / .44 : 1.;
    resident.warmth =
        std::clamp(resident.warmth + (keep ? step : -step), 0., 1.);
  }
  std::erase_if(residents_, [&](auto &pair) {
    return !pair.second.warmth &&
           stream_.view(pair.first).local != pair.second.local;
  });
  auto available =
      metropolis_.update(site, state, seconds, jumped_, stream_.size());
  if (site) {
    if (available && landing_) {
      if (auto target = metropolis_.destination())
        land(state, target->first, target->second);
      else
        cancelTravel();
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
      if (coastalReplay_)
        throw std::runtime_error("coastal landing survey failed: "+status.error);
      landing_ = false;
      flight_.reset();
      return ready;
    }
    if (auto lease = stream_.view(d.region).local) {
      const auto &s = *lease;
      auto up = s.site.candidates.at(*s.site.chosen).up;
      if (landing_)
        land(state, up,
             (s.site.layout.rings + .6) * s.site.layout.spacing * 2.55);
      // A foundation can lie beyond the lookup radius of its coarse anchor.
      // Keep the target while the old survey in this region fades away.
      d.up = up;
      if (!residents_.contains(d.region)) {
        for (auto &point : locations_[d.region])
          if (point.place == d.place)
            point.up = up;
        for (auto &point : tour_)
          if (point.region == d.region && point.place == d.place)
            point.up = up;
        auto &r = residents_.try_emplace(d.region, catalog_).first->second;
        r.local = lease;
        r.warmth = interactive_ && !touring_ && !jumped_ ? 0. : 1.;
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
float CivilizationSession::pavementCoverage(double altitude) const {
  if(altitude<5000.) return 1.f;
  return layer_==0 ? std::max(metropolis_.opacity(),
              float(planet::altitudeCoverage(altitude,5000.,18000.))) : 0.f;
}
bool CivilizationSession::draw(Frame &frame, D eye, double altitude,
                               bool debug, std::optional<Id> replaced) {
  if (debug)
    return true;
  bool ready = metropolis_.draw(frame, eye, altitude);
  if (engineering(altitude) && !replaced) {
    D center = glm::normalize(eye)*world().radius;
    if (!preview_ || glm::distance(preview_->chart.origin,center)>4000.) {
      auto chart=planet::Tangent::at(center);
      preview_=RoadPage{chart, highwayPreview(highways(),world(),chart)};
    }
    if (preview_->mesh) {
      glm::mat4 model{glm::mat3(preview_->chart.axes)};
      model[3]=glm::vec4(planet::relativeFloat(preview_->chart.origin,eye),1);
      Material paint;
      paint.roughness=.93f;
      submitInstance(frame,{preview_->mesh,{}},model,{&paint,1},false);
    }
  }
  auto alpha =
      layer_ == 0
          ? std::max(metropolis_.opacity(),
                     float(planet::altitudeCoverage(altitude, 5000., 18000.)))
          : 0.f;
  if (alpha < 1.f) {
    auto first = frame.draws.size();
    overlay_.draw(frame, eye, altitude, layer_, stream_.status());
    for (auto i = first; i < frame.draws.size(); ++i)
      frame.draws[i].coverage.lower = alpha;
  }
  for (auto &[i, r] : residents_) {
    auto &s = *r.local;
    if (s.site.layout.id == replaced) continue;
    auto axis = s.site.candidates.at(*s.site.chosen).up;
    const double distance =
        glm::distance(axis, glm::normalize(eye)) * world().radius;
    const float coverage =
        float(glm::smoothstep(0., 1., r.warmth) *
              (1. - glm::smoothstep(5700., 8900., distance)) *
              planet::altitudeCoverage(altitude, 2600., 10000.));
    if (!coverage)
      continue;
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
    r.planting.draw(frame);
    if (r.farm) {
      submitInstance(frame, {r.farm, {}}, glm::mat4(1), materials);
    }
    for (auto j = first; j < frame.draws.size(); ++j) {
      frame.draws[j].model = model * frame.draws[j].model;
      frame.draws[j].coverage.upper = coverage;
    }
    frame.eyeWorld = {};
    frame.light.shadowViewProjection = shadow;
    frame.viewProjection = projection;
  }
  return ready;
}
} // namespace omg::city
