#include "game/gameplay/neighborhood.hpp"
#include "engine/environment/world.hpp"
#include "engine/settlement/city_style.hpp"
#include "engine/planet/coordinates.hpp"
#include "game/runtime/home_garden.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace omg::city::home {
namespace {
constexpr auto turn = 2. * std::numbers::pi;
Point horizontal(double yaw) { return {std::cos(yaw), std::sin(yaw)}; }

// Acquire a long stair before its first tread, even when the toe is
// outside the normal doorway handoff. Do not extend into adjoining yards.
double entranceDistance(const Address &lot, Point q,
                        const std::map<Id,Residence> &residents) {
  const auto distance=lot.distance(q);
  auto d=distance;
  if (d>2.35 && d<lot.building->apron+1.1 &&
      glm::dot(q-lot.building->entrance,lot.y)<0. &&
      std::abs(glm::dot(q-lot.building->entrance,lot.x))<1.3) {
    const auto &steps=residents.at(lot.building->id).plan.surfaces;
    for(const auto &step:steps)
      if(step.hi.y<=0.) d=std::min(d,2.35+std::max(0.,distance+step.lo.y));
  }
  return d;
}
} // namespace

Neighborhood::Neighborhood(const Snapshot &snapshot, const Mesh &paths,
                           std::function<bool(Vec)> streetClear, std::optional<Id> place)
    : s_(snapshot), ground_(snapshot, paths), streetClear_(std::move(streetClear)), planetPlace_(place) {
  for (auto &b : s_.buildings) {
    auto &f = b.footprint;
    auto u = f[1] - f[0], v = f[3] - f[0];
    lots_.emplace(b.id, Address{&b, glm::normalize(u), glm::normalize(v),
                                glm::length(u), glm::length(v)});
  }
  // Commit the complete topology with the graded district. Draw meshes
  // and the furniture collider cache remain proximity streamed.
  if (planetPlace_)
    for (const auto &b:s_.buildings) residence(b.id);
}

Neighborhood::Neighborhood(const Snapshot &snapshot, const Config &cfg,
                           const Mesh &paths, std::string key,
                           std::optional<Id> start, std::filesystem::path slot,
                           double hour)
    : Neighborhood(snapshot, paths, {}, std::nullopt) {
  key_ = std::format("home/1/{}/{}", key, hour);
  slot_ = std::move(slot);
  startHour_ = hour;
  if (!(hour >= 0. && hour < 24.))
    throw std::invalid_argument("invalid local hour");
  auto &selection = s_.site.candidates.at(s_.site.chosen.value());
  auto field = cfg.region ? cfg.region->climate
                          : std::make_shared<PlanningClimate>(cfg.world, 3);
  auto &world = *field->snapshot;
  auto sample = world.local(selection.up, selection.ground.height);
  site_.up = site_.normal = glm::normalize(selection.up);
  site_.height = selection.ground.height;
  site_.cloud = std::clamp(sample.cloud, 0., 1.);
  axes_ = glm::transpose(planet::Tangent::at(site_.up * cfg.world.radius).axes);
  longitude_ = std::atan2(-site_.up.z, site_.up.x) / turn * 24.;
  weather_.outside = {sample.temperature, sample.pressure,
                      std::clamp(sample.humidity, 0., 1.), 0.};

  climate();
  choose(start);
  if (!slot_.empty())
    if (auto stored = loadHome(slot_, key_, resolver())) {
      session_ = std::move(*stored);
      climate();
    }
  locate();
  auto &house = residence(nearby_);
  if (!std::isfinite(ground_.height(Point(session_.feet))) ||
      !canStand(collision(house), house.plan.local(session_.feet)))
    throw std::runtime_error("home pose does not stand on a clear surface");
  eyeHeight_ = session_.feet.z + 1.62;
}

void Neighborhood::climate() {
  auto &w = weather_;
  w.hour = std::fmod(startHour_ + session_.seconds / 3600., 24.);
  auto sun = env::sunlight(
      {}, startHour_ - 12. - longitude_ + session_.seconds / 3600., site_);
  w.sun = axes_ * sun.direction;
  w.outside.solar = sun.irradiance;
}

void Neighborhood::choose(std::optional<Id> wanted) {
  std::vector<std::pair<double, Id>> choices;
  for (auto &[id, lot] : lots_) {
    auto &b = *lot.building;
    if (wanted && id != *wanted)
      continue;
    // Prefer a family home with a well-lit street frontage and a full
    // flight of stairs. No address or seed is hard-coded.
    double score = (b.use == Use::House       ? 40.
                    : b.use == Use::Apartment ? 20.
                                              : 0.) +
                   (b.floors >= 2 ? 32. : 0.) + std::min(11., lot.width) +
                   std::min(13., lot.depth) -
                   6. * glm::dot(lot.y, Point(weather_.sun)) -
                   .024 * glm::length(b.entrance);
    if (lot.width < 7.5 || lot.depth < 9.)
      score -= 15;
    choices.emplace_back(-score, id);
  }
  std::ranges::sort(choices);
  for (auto [_, id] : choices) {
    auto &p = residence(id).plan;
    if (p.levels.empty())
      continue;
    auto &b = *lots_.at(id).building;
    auto parcel = std::ranges::find(s_.parcels, b.parcel, &Parcel::id);
    if (parcel == s_.parcels.end())
      continue;
    sidewalk_ = parcel->access - p.y * .68;
    auto &edge = s_.graph.edges.at(parcel->edge);
    auto start = sidewalk_ - p.y * std::min(4.6, edge.width * .45) -
                 p.x * std::min(2.15, lots_.at(id).width * .18);
    if (!std::isfinite(ground_.height(start)) || nearest(start))
      start = sidewalk_;
    if (!std::isfinite(ground_.height(start)))
      continue;
    start_ = id;
    approachEdge_ = parcel->edge;
    session_.feet = Vec(start, ground_.height(start));
    auto d = b.entrance - start;
    session_.yaw = std::atan2(d.y, d.x);
    session_.pitch = .186;
    return;
  }
  throw std::invalid_argument(
      "no walkable address for the selected building or settlement");
}

Residence &Neighborhood::residence(Id id) {
  auto [it, inserted] = residents_.try_emplace(id);
  if (inserted && id) {
    auto &lot = lots_.at(id);
    auto &b = *lot.building;
    auto &p = it->second.plan;
    if (auto plan = layout(b, s_.utilities, std::cref(*s_.grid))) {
      p = std::move(*plan);
      p.planetary = planetPlace_.has_value();
      if (p.planetary && b.use == Use::Shop)
        p.storefront = cityStyle(*planetPlace_, id, Program::shop).rhythm;
    } else {
      if (planetPlace_)
        throw std::logic_error("missing Planet residence");
      // Unfitted shells still obstruct the player.
      p.x = lot.x;
      p.y = lot.y;
      p.origin = Vec(b.footprint[0], b.base);
      p.building = b.id;
      p.barriers.push_back(
          {{0., 0., -b.foundation}, {lot.width, lot.depth, b.height}});
    }
  }
  return it->second;
}
const std::shared_ptr<const Mesh> &Neighborhood::frontage(Id id) {
  auto &r = residence(id);
  if (!r.yard && !r.plan.levels.empty()) {
    auto &b = *lots_.at(id).building;
    auto parcel = std::ranges::find(s_.parcels, b.parcel, &Parcel::id);
    if (parcel == s_.parcels.end())
      throw std::logic_error("missing frontage parcel");
    auto yard = garden(r.plan, b, *parcel, *s_.grid, weather_.outside.kelvin,
                       s_.site.wetness);
    r.yard = std::make_shared<Mesh>(std::move(yard.mesh));
    r.furniture.insert(r.furniture.end(), yard.obstacles.begin(),
                       yard.obstacles.end());
  }
  return r.yard;
}
void Neighborhood::release(Id id) {
  if (!planetPlace_ && id != nearby_ && !session_.homes.contains(id))
    residents_.erase(id);
  else if (id != nearby_) {
    auto &r = residents_.at(id);
    r.furniture.clear();
    r.yard.reset();
    r.rooms.clear();
  }
}
FindPlan Neighborhood::resolver() {
  return [this](Id id) -> const Plan * {
    if (!lots_.contains(id))
      return nullptr;
    auto &p = residence(id).plan;
    return p.levels.empty() ? nullptr : &p;
  };
}
Id Neighborhood::nearest(Point q) const {
  double best = 3.4;
  Id found{};
  for (auto &[id, lot] : lots_) {
    auto d = planetPlace_ ? entranceDistance(lot,q,residents_) : lot.distance(q);
    if (d < best) {
      best = d;
      found = id;
    }
  }
  return found;
}
void Neighborhood::locate() {
  auto id = nearest(Point(session_.feet));
  auto &r = residence(id);
  auto &p = r.plan;
  nearby_ = id;
  room_ = roomAt(p, p.local(session_.feet));
  if (p.levels.empty())
    return;
  if (!session_.homes.contains(id))
    session_.homes.emplace(id, initial(p, weather_.outside));
  frontage(id);
  r.fit();
}

Collision Neighborhood::collision(const Residence &r) const {
  auto &p = r.plan;
  std::span<const double> apertures;
  if (!p.levels.empty())
    apertures = session_.homes.at(p.building).doors;
  return {p, r.furniture, apertures, [this, &p](Point q) {
            return ground_.height(Point(p.world(Vec(q, 0.)))) - p.origin.z;
          }};
}
Vec Neighborhood::facing() const {
  return {horizontal(session_.yaw) * std::cos(session_.pitch),
          std::sin(session_.pitch)};
}

bool Neighborhood::light() {
  if (!room_)
    return false;
  auto &p = residents_.at(nearby_).plan;
  if (!p.powered)
    return false;
  auto i = std::ranges::find(p.rooms, room_, &Room::id) - p.rooms.begin();
  auto &switches = session_.homes.at(nearby_).lights;
  switches[i] = !switches[i];
  return true;
}
void Neighborhood::environment(double dt) {
  if (dt <= 0.)
    return;
  for (auto &[id, state] : session_.homes) {
    auto &p = residence(id).plan;
    ventilate(p, state, weather_.outside, dt, id == nearby_ ? room_ : 0);
  }
}
bool Neighborhood::approach(Vec feet, Vec facing, env::Outdoor outside) {
  const auto id = nearest(Point(feet));
  if (!id || entranceDistance(lots_.at(id),Point(feet),residents_) > 2.85)
    return false;
  auto &house = residence(id);
  if (house.plan.levels.empty())
    return false;
  weather_.outside = outside;
  session_.feet = feet;
  session_.feet.z = ground_.height(Point(feet));
  session_.yaw = std::atan2(facing.y, facing.x);
  session_.pitch = std::asin(std::clamp(facing.z, -1., 1.));
  locate();
  eyeHeight_ = session_.feet.z + 1.62;
  return canStand(collision(house), house.plan.local(session_.feet));
}

void Neighborhood::resume(Id id, Vec feet, Vec facing, State state, env::Outdoor outside) {
  if (!lots_.contains(id) || nearest(Point(feet)) != id)
    throw std::invalid_argument("saved pose outside surveyed address");
  auto &house = residence(id);
  ventilate(house.plan, state, outside, 0., 0);
  session_.homes.insert_or_assign(id, std::move(state));
  weather_.outside = outside;
  session_.feet = feet;
  session_.yaw = std::atan2(facing.y, facing.x);
  session_.pitch = std::asin(std::clamp(facing.z, -1., 1.));
  locate();
  eyeHeight_ = feet.z + 1.62;
  if (!canStand(collision(house), house.plan.local(feet)))
    throw std::invalid_argument("blocked surveyed home pose");
}

void Neighborhood::stepPlanet(Intent in, double dt, env::Outdoor outside, double airSeconds) {
  weather_.outside = outside;
  move(in, dt);
  if (nearby_ && session_.homes.contains(nearby_))
    ventilate(residents_.at(nearby_).plan, session_.homes.at(nearby_), outside, airSeconds, room_);
}

void Neighborhood::move(Intent in, double dt) {
  if (!(dt > 0 && dt <= .1) || !std::isfinite(glm::length(in.move)) ||
      !std::isfinite(in.turn) || !std::isfinite(in.tilt))
    throw std::invalid_argument("invalid walk input");
  // The viewer is optical. Keep the physical body, save pose and air
  // exchange inside the closed entrance for the entire look and return.
  if (in.lookThrough || peering_ > 0.) {
    bool engage = in.lookThrough && viewer().has_value();
    if (engage || peering_ > 0.) {
      peering_ = std::clamp(peering_ + dt * (engage ? 2.25 : -3.), 0., 1.);
      in = {};
    }
  }
  session_.yaw = std::remainder(session_.yaw + in.turn, turn);
  session_.pitch = std::clamp(session_.pitch + in.tilt, -1.40, 1.40);
  events_.clear();
  if (in.bolt)
    turnBolt();
  else if (in.use || in.doorNotches)
    use(in.use ? 0 : in.doorNotches);
  if (in.light)
    light();
  auto &r = residents_.at(nearby_);
  auto &p = r.plan;
  auto local = p.local(session_.feet);
  doors(dt);
  auto f = horizontal(session_.yaw);
  auto v = (f * in.move.y + Point(f.y, -f.x) * in.move.x) /
           std::max(1., glm::length(in.move));
  auto offset = v * ((in.run ? 3.85 : 1.82) * dt);
  if (glm::length(offset) > 1.e-10) {
    Point move{glm::dot(offset, p.x), glm::dot(offset, p.y)};
    auto next = walk(collision(r), local, move);
    const auto target = p.world(next);
    // The house owns the threshold and slab. On the rest of the apron
    // the street still owns cars, neighboring footprints and dry ground.
    if (!streetClear_ || lots_.at(nearby_).distance(Point(target)) <= .45 ||
        streetClear_(target)) {
      session_.feet = target;
      locate();
    }
  }
  eyeHeight_ +=
      (session_.feet.z + 1.62 - eyeHeight_) * (-std::expm1(-dt * 14.));
  // The head can still be settling after stepping onto the threshold.
  if (peering_ > 0. && !viewer())
    stopPeering();
  session_.seconds += dt;
}

void Neighborhood::step(Intent in, double dt) {
  move(in, dt);
  // Sun position is continuous at every pose, including fractional seconds
  // restored from disk. The air solver can still run at its slower cadence.
  climate();
  pendingAir_ += dt;
  if (pendingAir_ >= 1. - 1.e-9) {
    environment(pendingAir_);
    pendingAir_ = 0.;
  }
}
void Neighborhood::save() {
  if (slot_.empty())
    return;
  auto &house = residence(nearby_);
  if (!canStand(collision(house), house.plan.local(session_.feet)))
    throw std::runtime_error("refusing to save a blocked home pose");
  environment(pendingAir_);
  pendingAir_ = 0.;
  saveHome(slot_, key_, resolver(), session_);
}
} // namespace omg::city::home
