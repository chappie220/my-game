#include "engine/settlement/global.hpp"
#include "engine/planet/coordinates.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <set>
#include <tuple>

namespace omg::city {
namespace {
Tier tierFor(Id population) {
  if (population >= 10000000)
    return Tier::Megacity;
  if (population >= 1000000)
    return Tier::LargeCity;
  if (population >= 200000)
    return Tier::MediumCity;
  if (population >= 50000)
    return Tier::SmallCity;
  if (population >= 5000)
    return Tier::Town;
  return Tier::Village;
}

struct Bid {
  unsigned region;
  Id capacity;
  double quality;
  long double weight{}, remainder{};
  Id assigned{};
};

// Cap a rank-size distribution at each cell's carrying capacity. Saturated
// cells leave the pool once. Largest remainders conserve whole people.
void distribute(GlobalPlan &plan) {
  auto &regions = plan.regions;
  std::vector<Bid> bids;
  for (unsigned i = 0; i < regions.size(); ++i) {
    auto &p = regions[i];
    if (!p.excluded.empty() || !p.capacity || p.suitability < .25)
      continue;
    double market = 0;
    for (auto j : p.adjacent)
      market += regions[j].suitability * .25;
    double quality =
        p.suitability * (.5 + .25 * market + .15 * p.features.water +
                         .10 * p.features.resources);
    auto &d = plan.policies[i].demand;
    double jobs = .4 * d.industry + .35 * d.commerce + .25 * d.agriculture;
    quality *= .69 + .15 * jobs + .08 * d.housing + .05 * d.urban +
               .03 * p.features.accessibility;
    bids.push_back({i, p.capacity, quality});
  }
  std::ranges::sort(bids, {},
                    [](auto &b) { return std::pair{-b.quality, b.region}; });
  // Keep very small targets concentrated instead of scattering single people.
  auto target = plan.config.population;
  Id unmet = target;
  for (size_t i = 0; i < bids.size(); ++i) {
    unmet -= std::min(unmet, bids[i].capacity);
    if (!unmet && i + 1 >= target / 500) {
      bids.resize(i + 1);
      break;
    }
  }
  long double pool = 0;
  for (size_t i = 0; i < bids.size(); ++i) {
    auto &b = bids[i];
    b.weight = b.quality * b.quality / std::pow(double(i + 1), 1.24);
    pool += b.weight;
  }
  std::ranges::sort(bids, {}, [](auto &b) {
    return std::pair{b.capacity / b.weight, b.region};
  });
  auto next = bids.begin();
  for (; next != bids.end(); ++next) {
    if (target < next->capacity ||
        target * next->weight < next->capacity * pool)
      break;
    next->assigned = next->capacity;
    target -= next->capacity;
    pool -= next->weight;
  }
  if (next != bids.end()) {
    Id left = target;
    for (auto it = next; it != bids.end(); ++it) {
      long double quota = target * it->weight / pool;
      it->assigned = std::min({Id(quota), it->capacity, left});
      left -= it->assigned;
      it->remainder = quota - it->assigned;
    }
    std::sort(next, bids.end(), [](const Bid &a, const Bid &b) {
      return std::pair{-a.remainder, a.region} <
             std::pair{-b.remainder, b.region};
    });
    for (; next != bids.end() && left; ++next)
      if (next->assigned < next->capacity) {
        ++next->assigned;
        --left;
      }
    target = left;
  }
  plan.unallocated = target;
  for (auto &b : bids)
    if (b.assigned)
      plan.centers.push_back({derive(regions[b.region].id, 601), b.region,
                              b.assigned, tierFor(b.assigned)});
  std::ranges::sort(plan.centers, {},
                    [](auto &c) { return std::pair{~c.population, c.region}; });
}

void allocateLand(GlobalPlan &plan) {
  plan.land.assign(plan.regions.size(), {});
  for (auto &e : plan.transport.corridors) {
    // Reserve half of each right of way on each side of the shared edge.
    constexpr double widths[] = {38, 26, 18, 12, 8, 4};
    for (auto i : {e.a, e.b})
      plan.land[i].transport += .5 * e.meters * widths[unsigned(e.road)];
  }
  std::vector<Id> residents(plan.land.size());
  for (auto &c : plan.centers)
    residents[c.region] = c.population;
  for (unsigned i = 0; i < plan.land.size(); ++i) {
    auto &p = plan.regions[i];
    auto &l = plan.land[i];
    double area = p.features.area;
    l.transport = std::min(area, l.transport);
    double available = (area - l.transport) * (1. - p.features.protection);
    if (p.excluded.empty()) {
      double urbanShare = std::clamp(std::log10(1. + residents[i]) * .22 - .69 +
                                         .24 * plan.policies[i].demand.urban,
                                     0., .98);
      l.urban =
          std::min(available, urbanShare * residents[i] * 10000. / p.density);
      l.rural = std::min(available - l.urban,
                         (1. - urbanShare) * residents[i] * 950.);
      // Nearby markets can also support production outside a settled cell.
      double demand = residents[i] ? 1. : l.transport > 0 ? .65 : .0;
      for (auto j : p.adjacent)
        if (residents[j])
          demand = std::max(demand, .42);
      const double potential = std::ranges::max(plan.agriculture[i].scores);
      l.farmland = (available - l.urban - l.rural) * demand *
                   std::min(p.agriculture, potential) *
                   (.55 + .45 * plan.policies[i].demand.agriculture);
    }
    l.reserve =
        std::max(0., area - l.transport - l.urban - l.rural - l.farmland);
    partition(l, p, plan.policies[i]);
  }
}
} // namespace

Id planId(const GlobalConfig &config) {
  config.world.validate();
  if (config.level < 1 || config.level > 6 ||
      config.population > 1000000000000ULL)
    throw std::invalid_argument("unsupported global settlement configuration");
  auto &world = config.world;
  Id key = derive(world.id, 600, world.seed);
  for (Id value : std::array<Id, 7>{
           world.generator, world.topology, std::bit_cast<Id>(world.radius),
           regionalVersion, Policy{}.version, config.level, config.population})
    key = derive(key, 600, value);
  for (auto [i, identity] : config.identities) {
    if (i >= (6u << (config.level * 2)) || identity > Identity::North)
      throw std::invalid_argument("invalid regional override");
    key = derive(key, i, unsigned(identity));
  }
  return key;
}

GlobalPlan planSettlements(const GlobalConfig &config) {
  GlobalPlan plan;
  Id key = planId(config);
  auto &world = config.world;
  plan.config = config;
  plan.id = key;
  using Clock = std::chrono::steady_clock;
  auto start = Clock::now();
  auto lap = [&] {
    auto now = Clock::now();
    double dt = std::chrono::duration<double, std::milli>(now - start).count();
    start = now;
    return dt;
  };
  plan.climate = std::make_shared<PlanningClimate>(world, config.level);
  plan.ms.climate = lap();
  plan.regions = classifyRegions(*plan.climate);
  plan.policies = policies(plan.regions, config.identities);
  plan.ms.classification = lap();
  plan.agriculture.reserve(plan.regions.size());
  for (auto &r : plan.regions)
    plan.agriculture.push_back(r.excluded.empty() ? agronomy(r.features)
                                                  : Agronomy{});
  plan.ms.agronomy = lap();
  distribute(plan);
  plan.ms.population = lap();
  // Reserve land before routing. The second pass reconciles actual right of
  // way.
  allocateLand(plan);
  plan.ms.land = lap();
  plan.transport = connectRegions(world, plan.regions, plan.centers, plan.land);
  plan.ms.routing = lap();
  allocateLand(plan);
  plan.ms.land += lap();
  populate(plan);
  plan.ms.placement = lap();
  std::set<Id> seen{key};
  auto check = [&](auto &list) {
    for (auto &item : list)
      if (!seen.insert(item.id).second)
        throw std::runtime_error("global settlement ID collision");
  };
  check(plan.regions);
  check(plan.centers);
  check(plan.transport.corridors);
  return plan;
}

// Compact radial interpolation on the sphere. Never choose a dominant cube
// face or interpolate longitude, including at the poles and antimeridian.
RegionalBlend GlobalPlan::sample(glm::dvec3 up) const {
  up = planet::unitDirection(up);
  RegionalBlend out;
  double total = 0;
  double support = std::ldexp(2.5, -int(config.level));
  for (size_t i = 0; i < regions.size(); ++i) {
    auto &p = regions[i];
    double d = glm::distance(up, p.up) / support;
    if (d >= 1.)
      continue;
    double w = (1. - d) * (1. - d) / std::max(1.e-24, d * d);
    auto add = [w](Blend &dst, const Blend &src) {
      for (size_t k = 0; k < dst.size(); ++k)
        dst[k] += w * src[k];
    };
    add(out.climate, p.climate);
    add(out.geography, p.geography);
    add(out.agroEcology, p.agroEcology);
    add(out.settlement, p.settlement);
    add(out.morphology, p.morphology);
    add(out.culture, p.culture);
    add(out.geological, p.geological);
    add(out.industrial, p.industrial);
    add(out.ecological, p.ecological);
    // Only soft preferences cross boundaries. Hard vetoes stay local.
    auto &policy = policies.at(i);
    double ratio = w / (total + w);
    auto mix = [ratio](auto &a, const auto &b, auto fields) {
      for (auto field : fields)
        a.*field = std::lerp(a.*field, b.*field, ratio);
    };
    using A = Architecture;
    using P = Preferences;
    mix(out.demand, policy.demand,
        std::array{&P::urban, &P::agriculture, &P::industry, &P::commerce,
                   &P::housing, &P::green, &P::protection});
    mix(out.architecture, policy.architecture,
        std::array{&A::pitched, &A::timber, &A::lightness, &A::shade,
                   &A::coastal, &A::insulation, &A::balcony, &A::courtyard});
    for (auto field : {&A::height, &A::footprint})
      for (size_t k = 0; k < 3; ++k) {
        auto &value = (out.architecture.*field)[k];
        value = std::lerp(value, (policy.architecture.*field)[k], ratio);
      }
    total += w;
  }
  if (!total)
    throw std::logic_error("incomplete region coverage");
  for (auto *group : {&out.climate, &out.geography, &out.agroEcology,
                      &out.settlement, &out.morphology, &out.culture,
                      &out.geological, &out.industrial, &out.ecological})
    for (auto &v : *group)
      v /= total;
  return out;
}

Config GlobalPlan::local(Id center) const {
  auto place = std::ranges::find(places, center, &Place::id);
  if (place != places.end() && place->parent) {
    auto hub = std::ranges::find(centers, place->region, &Center::region);
    if (hub == centers.end())
      throw std::logic_error("satellite missing its regional center");
    auto c = local(hub->id);
    auto blend = sample(place->up);
    c.region->architecture = blend.architecture;
    c.region->zoning.demand = blend.demand;
    c.settlement = center;
    c.anchor = place->up;
    c.rings = place->type <= SettlementType::SmallTown ? 2 : 1;
    c.kind = place->type == SettlementType::Farmstead   ? Kind::Farm
             : place->type <= SettlementType::SmallTown ? Kind::Town
                                                        : Kind::Village;
    c.region->residents = place->residents;
    c.region->shorefront = false;
    c.region->density = std::min(c.region->density, c.rings == 1 ? 26. : 52.);
    c.region->zoning.industry = 0.;
    c.region->zoning.commerce *= .22;
    c.region->zoning.demand.urban *= .32;
    return c;
  }
  auto it = std::ranges::find(centers, center, &Center::id);
  if (it == centers.end())
    throw std::out_of_range("unknown global settlement");
  auto i = it->region;
  auto &p = regions.at(i);
  auto &l = land.at(i);
  Config c;
  c.world = config.world;
  c.settlement = center;
  c.anchor = p.up;
  constexpr unsigned rings[] = {1, 2, 2, 3, 3, 4};
  c.rings = rings[unsigned(it->tier)];
  c.kind = it->tier >= Tier::SmallCity ? Kind::Urban
           : it->tier == Tier::Town    ? Kind::Town
           : p.features.coast > .55    ? Kind::Coastal
           : p.agriculture > .25       ? Kind::Farm
           : p.features.slope > .05    ? Kind::Mountain
                                       : Kind::Village;
  auto &design = c.region.emplace();
  design.plan = id;
  design.residents = place == places.end() ? it->population : place->residents;
  design.zoning = designation(policies[i], p, l);
  design.climate = climate;
  design.density = p.density;
  auto &a = policies.at(i);
  design.architecture = a.architecture;
  design.density *= .65 + .85 * a.demand.urban;
  design.shorefront =
      (a.identity == Identity::Xiangzhou || a.identity == Identity::Zhuhai ||
       (place != places.end() && place->role == Function::Port &&
        p.features.elevation < 40.)) &&
      p.features.coast > 0.;
  if (a.demand.urban < .28 && it->tier <= Tier::SmallCity)
    c.kind = Kind::Mountain;
  design.drainage = p.drainage;
  design.spacing = 72. - 12. * p.morphology[0] + 9. * p.morphology[2];
  design.spacing = std::clamp(
      design.spacing + 8. * (a.blockSize[2] - a.blockSize[0]), 55., 85.);
  design.aspect = 1.05 + .42 * p.morphology[1] + .18 * p.geography[2];
  design.farming = allocation(i, false);
  if (design.farming.share > 0) {
    auto farm = landscape(i);
    if (farm.region->farming.share > 0)
      design.farmReserve = farm.anchor;
  }
  c.weights.transport += p.roads[0] + p.roads[1];
  c.weights.resources += p.settlement[2] + p.agriculture;
  c.weights.ecology += 2. * p.features.protection;
  c.weights.water += 1. - p.features.water;
  const Corridor *main = nullptr;
  for (auto &edge : transport.corridors)
    if ((edge.a == i || edge.b == i) &&
        (!main || std::tie(edge.road, edge.cost, edge.id) <
                      std::tie(main->road, main->cost, main->id)))
      main = &edge;
  if (main) {
    auto other = regions.at(main->a == i ? main->b : main->a).up;
    design.corridor =
        glm::normalize(Point(planet::Tangent::at(p.up).local(other)));
  }
  return c;
}
} // namespace omg::city
