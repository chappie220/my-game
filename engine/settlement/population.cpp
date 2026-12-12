#include "engine/planet/coordinates.hpp"
#include "engine/settlement/global.hpp"
#include <algorithm>
#include <cmath>
namespace omg::city {
namespace {
SettlementType sizeFor(Id count) {
  using enum SettlementType;
  return count >= 10000000  ? Megacity
         : count >= 1000000 ? LargeCity
         : count >= 200000  ? MediumCity
         : count >= 50000   ? SmallCity
         : count >= 5000    ? Town
         : count >= 2000    ? SmallTown
         : count >= 250     ? Village
         : count >= 30      ? Hamlet
                            : Farmstead;
}
} // namespace
void populate(GlobalPlan &plan) {
  for (auto &c : plan.centers) {
    auto i = c.region;
    auto &p = plan.regions[i];
    auto &f = p.features;
    auto &land = plan.land[i];
    auto &d = plan.policies[i].demand;
    auto main = plan.places.size();
    Function role = f.coast >= .5 && f.accessibility > .55 && d.commerce > .31
                        ? Function::Port
                    : d.industry > .19 && land.area(Land::Industrial) > 4000
                        ? Function::Industrial
                    : f.resources > .32 && f.geologicalRisk > .22
                        ? Function::Resource
                    : d.agriculture > d.commerce ? Function::Agricultural
                                                 : Function::Residential;
    auto add = [&](Id id, Id parent, glm::dvec3 up, Id count, Function use) {
      double ratio = .16 + .16 * d.industry + .15 * d.commerce +
                     .14 * d.agriculture + .08 * f.accessibility;
      plan.places.push_back({id, parent, i, up, sizeFor(count), use, count,
                             Id(count * ratio), (count + 2) / 3});
    };
    add(c.id, 0, p.up, c.population, role);
    if (land.farmland < 40000 || c.population < 400)
      continue;
    // Use the actual rural land boundary. A site failing terrain checks stays
    // unoccupied and its people remain in the main population account.
    Id remaining = std::min<Id>(c.population / 3, Id(land.rural / 950.));
    Id parent = c.id;
    std::vector<std::pair<double, glm::dvec3>> candidates;
    for (auto &z : land.zones)
      if (z.use == Land::Rural) {
        auto up = glm::normalize(z.boundary[0] + z.boundary[1] + z.boundary[2] +
                                 z.boundary[3]);
        auto h = planet::sample(plan.config.world, up);
        double slope = glm::length(glm::cross(up, h.normal));
        if (h.height < 6 || h.water > .1 || h.ice > .2 || slope > .095 ||
            planet::arcDistance(up, p.up, plan.config.world.radius) < 600.)
          continue;
        candidates.emplace_back(
            h.soil + .4 * h.vegetation + .1 * h.incision - 3. * slope, up);
      }
    std::ranges::stable_sort(
        candidates, [](auto &a, auto &b) { return a.first > b.first; });
    for (size_t j = 0; j < candidates.size(); ++j) {
      auto [score, up] = candidates[j];
      if (remaining < 4 || score < -.1)
        break;
      Id count = std::min(remaining, std::array<Id, 4>{3200, 870, 132, 12}[j]);
      if (j + 1 < candidates.size() && remaining > 50)
        count = std::min(count, remaining * 3 / 4);
      auto id = derive(c.id, 812, j);
      add(id, parent, up, count, Function::Agricultural);
      remaining -= count;
      parent = id;
    }
    Id count = c.population;
    for (auto j = main + 1; j < plan.places.size(); ++j)
      count -= plan.places[j].residents;
    auto &center = plan.places[main];
    center.jobs = Id(center.jobs * (double(count) / c.population));
    center.homes = (count + 2) / 3;
    center.residents = count;
    center.type = sizeFor(count);
  }
}
Farming GlobalPlan::allocation(unsigned i, bool independent) const {
  auto &p = regions.at(i);
  auto &l = land.at(i);
  auto &a = agriculture.at(i);
  auto &f = p.features;
  double share = l.farmland > 0 ? l.farmland / (l.farmland + l.reserve) : 0.;
  // Only the representative farm catchment can support this survey. Reserve
  // part of the available daily recharge for ecological flow and residents.
  double catchment = std::min(200000., l.farmland);
  double recharge = .8 * f.moisture + .6 * f.water + 1.4 * f.river +
                    .35 * std::min(a.rainfall, 4.);
  double supply = catchment * recharge * (1. - f.protection);
  return {share, f.water, p.crops, a.scores, supply, independent, a.rainfall};
}
Config GlobalPlan::landscape(unsigned i) const {
  auto &p = regions.at(i);
  auto &l = land.at(i);
  Config c;
  c.world = config.world;
  c.anchor = p.up;
  c.kind = Kind::Farm;
  c.settlement = derive(p.id, 719);
  c.rings = 2;
  auto &d = c.region.emplace();
  d.plan = id;
  d.landscape = true;
  d.climate = climate;
  d.architecture = policies[i].architecture;
  d.density = 1;
  d.spacing = 75;
  d.aspect = 1.;
  d.zoning = designation(policies[i], p, l);
  d.farming = allocation(i, true);
  return c;
}
} // namespace omg::city
