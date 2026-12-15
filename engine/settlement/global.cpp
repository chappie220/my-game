#include "engine/settlement/global.hpp"
#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/planet/macro_field.hpp"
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

std::vector<Bid> evaluate(GlobalPlan &plan, GenerationQueue &queue) {
  auto &regions = plan.regions;
  std::vector<Bid> bids(regions.size());
  queue.run(Stage::Candidate, dependency(Stage::Agriculture), [&](unsigned i) {
    const auto &p = regions[i];
    const auto &land = plan.survey[i];
    auto &reason = plan.reason[i];
    if (!p.excluded.empty()) {
      reason = p.excluded;
      return;
    }
    if (!(land.usableMask & (1u << land.anchor))) {
      reason = "unsuitable anchor";
      return;
    }
    if (!p.capacity || !land.usable) {
      reason = "no buildable capacity";
      return;
    }
    if (p.suitability < .25) {
      reason = "low suitability";
      return;
    }
    // A stronger neighbouring service centre can support low-access
    // cropland without a second urban nucleus competing for the same water.
    if (p.suitability < .47 && p.agriculture > .16 &&
        p.features.accessibility < .42 && p.features.water > .25 &&
        std::ranges::max(plan.agriculture[i].scores) > .12 &&
        std::ranges::any_of(p.adjacent, [&](unsigned j) {
          const auto &peer = regions[j];
          return plan.survey[j].landmass == land.landmass &&
                 peer.suitability > p.suitability + .15 &&
                 peer.features.accessibility > p.features.accessibility;
        })) {
      reason = "agricultural service area";
      return;
    }
    reason = "population budget";
    double market = 0;
    for (auto j : p.adjacent)
      if (plan.survey[j].landmass == land.landmass)
        market += regions[j].suitability * .25;
    auto &f = p.features;
    auto &d = plan.policies[i].demand;
    double jobs = .4 * d.industry + .35 * d.commerce + .25 * d.agriculture;
    double quality =
        p.suitability * (.5 + .25 * market + .15 * f.water + .10 * f.resources);
    quality *= .69 + .15 * jobs + .08 * d.housing + .05 * d.urban +
               .03 * f.accessibility;
    // A narrow shelf on an island cannot compete as an entire fertile cell.
    quality *= (.52 + .48 * std::sqrt(land.buildableArea / f.area)) *
               (1. - .18 * f.geologicalRisk + .1 * p.agriculture);
    bids[i] = {i, p.capacity, quality};
  });
  std::erase_if(bids, [](const Bid &b) { return !b.capacity; });
  return bids;
}

// Cap a rank-size distribution at each cell's carrying capacity. Saturated
// cells leave the pool once. Largest remainders conserve whole people.
void distribute(GlobalPlan &plan, std::vector<Bid> bids) {
  auto &regions = plan.regions;
  std::ranges::sort(bids, {},
                    [](auto &b) { return std::pair{-b.quality, b.region}; });
  // Where the budget supports several hubs, let the best site on each
  // substantial landmass compete before allocating extra satellites. The
  // service bonus changes selection at low budgets, never the physical veto.
  auto target = plan.config.population;
  for (auto [region, count] : plan.config.regionalPopulation) {
    const auto it = std::ranges::find(bids, region, &Bid::region);
    if (it == bids.end() || count > it->capacity)
      throw std::invalid_argument("metropolitan population exceeds viable regional capacity");
    target -= count;
    plan.reason[region].clear();
    plan.centers.push_back({derive(regions[region].id, 601), region,
                            count, tierFor(count)});
    bids.erase(it);
  }
  const size_t limit = std::max<Id>(1, target / 500);
  if (limit < bids.size() && limit > 1) {
    std::set<Id> represented;
    std::vector<Bid> priority, remaining;
    for (auto b : bids) {
      auto &s = plan.survey[b.region];
      if (s.massArea >= 1.e10 && represented.insert(s.landmass).second)
        priority.push_back(b);
      else
        remaining.push_back(b);
    }
    priority.insert(priority.end(), remaining.begin(), remaining.end());
    bids.swap(priority);
  }
  // Keep very small targets concentrated instead of scattering single people.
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
    if (b.assigned) {
      plan.reason[b.region].clear();
      plan.centers.push_back({derive(regions[b.region].id, 601), b.region,
                              b.assigned, tierFor(b.assigned)});
    }
  std::ranges::sort(plan.centers, {},
                    [](auto &c) { return std::pair{~c.population, c.region}; });
}

void allocateLand(GlobalPlan &plan, GenerationQueue &queue, bool reconcile) {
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
  const Id population = plan.config.population - plan.unallocated;
  // Reserve one service district per center before funding external ones.
  // A single new market must not activate every fertile cell on the planet.
  const Id districts = population / 500;
  const Id extra = districts - std::min<Id>(districts, plan.centers.size());
  std::vector<unsigned char> external(plan.land.size(),
                                      extra >= plan.land.size());
  if (extra && extra < external.size()) {
    std::vector<std::pair<double, unsigned>> ranked;
    for (unsigned i = 0; i < plan.land.size(); ++i) {
      const auto &p = plan.regions[i];
      if (residents[i] || !p.excluded.empty() || !plan.survey[i].usable)
        continue;
      bool nearby = std::ranges::any_of(p.adjacent, [&](unsigned j) {
        return residents[j] &&
               plan.survey[j].landmass == plan.survey[i].landmass;
      });
      double fit =
          std::min(p.agriculture, std::ranges::max(plan.agriculture[i].scores));
      if (fit > 0. &&
          (nearby || (p.agriculture > .13 && p.features.water > .25)))
        ranked.emplace_back(
            -(nearby + fit * (.5 + .5 * p.features.accessibility)), i);
    }
    std::ranges::sort(ranked);
    for (size_t j = 0; j < std::min<Id>(extra, ranked.size()); ++j)
      external[ranked[j].second] = 1;
  }
  queue.run(
      reconcile ? Stage::Reconcile : Stage::Land,
      dependency(reconcile ? Stage::Roads : Stage::Candidate), [&](unsigned i) {
        auto &p = plan.regions[i];
        LandUse l;
        l.transport = plan.land[i].transport;
        double area = p.features.area;
        l.transport = std::min(area, l.transport);
        double available =
            std::max(0., std::min(area, plan.survey[i].buildableArea) -
                             l.transport) *
            (1. - p.features.protection);
        if (p.excluded.empty()) {
          double urbanShare =
              std::clamp(std::log10(1. + residents[i]) * .22 - .69 +
                             .24 * plan.policies[i].demand.urban,
                         0., .98);
          l.urban = std::min(available,
                             urbanShare * residents[i] * 10000. / p.density);
          l.rural = std::min(available - l.urban,
                             (1. - urbanShare) * residents[i] * 950.);
          // Nearby markets can also support production outside a settled cell.
          double demand = residents[i] ? 1. : l.transport > 0 ? .65 : .0;
          // Rain-fed farms can supply their own district even without an urban
          // market. Uninhabited worlds never consume the agricultural budget.
          if (population && p.agriculture > .13 && p.features.water > .25)
            demand =
                std::max(demand, .25 * plan.policies[i].demand.agriculture);
          for (auto j : p.adjacent)
            if (residents[j])
              demand = std::max(demand, .42);
          // After routing, keep only reachable external markets.
          if (!residents[i] && (!external[i] || (reconcile && !l.transport)))
            demand = 0.;
          const double potential = std::ranges::max(plan.agriculture[i].scores);
          l.farmland = (available - l.urban - l.rural) * demand *
                       std::min(p.agriculture, potential) *
                       (.55 + .45 * plan.policies[i].demand.agriculture);
        }
        l.reserve =
            std::max(0., area - l.transport - l.urban - l.rural - l.farmland);
        if (l.farmland)
          l.farmIntensity = l.farmland / (l.farmland + l.reserve);
        partition(l, p, plan.policies[i]);
        plan.land[i] = std::move(l);
      });
  // Cap the aggregate production envelope (including rotation and pasture)
  // at eight hectares per resident. Reduce in canonical order, then return
  // unused land to nature. Suitability is independent of market size.
  double wanted = 0.;
  for (auto &l : plan.land)
    wanted += l.farmland;
  const double budget = population * 80000.;
  if (wanted > budget)
    for (unsigned i = 0; i < plan.land.size(); ++i) {
      auto &l = plan.land[i];
      if (!l.farmland)
        continue;
      auto actual = l.farmland * (budget / wanted);
      l.reserve += l.farmland - actual;
      l.farmland = actual;
      partition(l, plan.regions[i], plan.policies[i]);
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
  if (world.macro.tier != 0) {
    // Domain separate the immutable macro config from existing override maps.
    constexpr Id macroDomain = Id{2} << 32;
    key = derive(key, macroDomain, world.macro.revision);
    key = derive(key, macroDomain | 1, world.macro.tier);
    key = derive(key, macroDomain | 2, world.macro.model);
  }
  for (auto [i, identity] : config.identities) {
    if (i >= (6u << (config.level * 2)) || identity > Identity::North)
      throw std::invalid_argument("invalid regional override");
    key = derive(key, i, unsigned(identity));
  }
  Id available = config.population;
  for (auto [i, count] : config.regionalPopulation) {
    if (i >= (6u << (config.level * 2)) || !count || count > available)
      throw std::invalid_argument("invalid regional population reservation");
    available -= count;
    // Identity overrides use the region index as their domain. Keep the
    // reservation outside the entire uint32 index space, even at L6.
    key = derive(key, (Id{1} << 32) | i, count);
  }
  return key;
}

static GlobalPlan planOnce(const GlobalConfig &config,
                           const Scheduling &options) {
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
  const auto count = plan.climate->snapshot->grid().size();
  plan.regions.resize(count);
  plan.progress.resize(count);
  plan.survey.resize(count);
  plan.reason.resize(count);
  plan.agriculture.resize(count);
  GenerationQueue queue(plan.progress, options);
  queue.run(Stage::Scan, 0, [&](unsigned i) {
    LandSurvey survey;
    plan.regions[i] = surveyRegion(*plan.climate, i, survey);
    plan.survey[i] = std::move(survey);
  });
  plan.ms.scan = lap();
  queue.run(Stage::Classification, dependency(Stage::Scan), [&](unsigned i) {
    auto p = plan.regions[i];
    classifySurvey(p, plan.survey[i]);
    plan.regions[i] = p;
  });
  auto incomplete = [&](unsigned i) {
    return plan.progress[i].state != Progress::Complete;
  };
  for (unsigned i = 0; i < count; ++i) {
    auto &p = plan.regions[i];
    if (incomplete(i)) {
      // Never mistake a failed survey for an uninhabited buildable region.
      plan.survey[i] = {};
      p = observedCenter(*plan.climate, i);
      p.features.cover = Cover::Ocean;
      p.features.protection = 1.;
      classifySurvey(p, plan.survey[i]);
      p.excluded = "unclassified";
    }
    plan.progress[i].id = p.id;
  }
  finishSurvey(*plan.climate, plan.regions, plan.survey);
  plan.policies = policies(plan.regions, config.identities);
  plan.ms.classification = lap();
  queue.run(Stage::Agriculture, dependency(Stage::Classification),
            [&](unsigned i) {
              auto &r = plan.regions[i];
              if (r.excluded.empty())
                plan.agriculture[i] = agronomy(r.features);
            });
  plan.ms.agronomy = lap();
  auto bids = evaluate(plan, queue);
  plan.ms.candidates = lap();
  distribute(plan, bids);
  plan.ms.population = lap();
  allocateLand(plan, queue, false);
  plan.ms.land = lap();
  plan.transport =
      connectRegions(world, plan.regions, plan.centers, plan.land, &queue);
  plan.ms.routing = lap();
  // Roads determine which sites can support a metropolitan population.
  // Rebalance before publishing the hierarchy if a large hub has no link.
  std::vector<bool> served(count);
  for (auto &edge : plan.transport.corridors)
    served[edge.a] = served[edge.b] = true;
  if (std::ranges::any_of(plan.centers, [&](auto &c) {
        return c.population >= 1000000 && !served[c.region];
      })) {
    for (auto &bid : bids)
      if (!served[bid.region])
        bid.capacity = std::min<Id>(bid.capacity, 999999);
    plan.centers.clear();
    distribute(plan, std::move(bids));
    plan.ms.population += lap();
    plan.transport =
        connectRegions(world, plan.regions, plan.centers, plan.land);
    plan.ms.routing += lap();
  }
  allocateLand(plan, queue, true);
  plan.ms.land += lap();
  populate(plan, queue);
  plan.ms.placement = lap();
  plan.peakActive = queue.peakActive();
  for (unsigned i = 0; i < count; ++i)
    if (incomplete(i)) {
      auto &r = plan.progress[i];
      plan.reason[i] =
          r.state == Progress::Cancelled ? "cancelled" : "generation failed";
      if (r.stage > Stage::Classification)
        continue; // shared demand is invalid, caller will reconcile
      auto &l = plan.land[i];
      l = {};
      l.reserve = plan.regions[i].features.area;
      partition(l, plan.regions[i], plan.policies[i]);
    }
  // Partial results cannot alias a complete plan in the resource cache.
  for (unsigned i = 0; i < count; ++i)
    if (incomplete(i))
      plan.id = derive(plan.id, 879, plan.regions[i].id);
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

GlobalPlan planSettlements(const GlobalConfig &config,
                           const Scheduling &options) {
  auto resolved=config;
  planet::prepareMacro(resolved.world);
  Scheduling retry = options;
  std::map<unsigned, RegionProgress> excluded;
  std::stop_source skipped;
  skipped.request_stop();
  // A late failure invalidates provisional demand and shared road ports.
  // Release each pool and plan before recomputing with a larger exclusion set.
  for (;;) {
    auto plan = planOnce(resolved, retry);
    bool reconcile = false;
    for (unsigned i = 0; i < plan.progress.size(); ++i) {
      auto &r = plan.progress[i];
      if (r.state == Progress::Complete)
        continue;
      excluded.try_emplace(i, r);
      retry.cancellation[i] = skipped.get_token();
      reconcile |= r.stage > Stage::Classification;
    }
    if (!reconcile) {
      for (auto &[i, r] : excluded) {
        plan.reason[i] =
            r.state == Progress::Cancelled ? "cancelled" : "generation failed";
        plan.progress[i] = std::move(r);
      }
      return plan;
    }
  }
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
