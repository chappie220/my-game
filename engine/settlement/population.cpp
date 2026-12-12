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
    constexpr std::array<Id, 4> limits{3200, 870, 132, 12};
    for (size_t j = 0; j < std::min(candidates.size(), limits.size()); ++j) {
      auto [score, up] = candidates[j];
      if (remaining < 4 || score < -.1)
        break;
      Id count = std::min(remaining, limits[j]);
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
  // Reserve one disjoint allowance per resident site and one for open land.
  // This is independent of the order in which the surveys actually load.
  auto count = 1 + std::ranges::count(places, i, &Place::region);
  double catchment = std::min(200000., l.farmland / double(count));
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
  // In a populated region, reserve a distinct survey inside the farm belt.
  // The inscribed margin must accommodate the full 2 m grid and its apron.
  if (d.farming.share > 0 &&
      std::ranges::contains(centers, i, &Center::region)) {
    double best = -1.e9;
    std::vector<glm::dvec3> neighbors;
    for (auto &a : places)
      if (a.region == i)
        neighbors.push_back(a.up);
    for (auto &z : l.zones) {
      if (z.use != Land::Agriculture)
        continue;
      auto &q = z.boundary;
      for (double along : {.5, .25, .75}) {
        auto up = glm::normalize(glm::mix(q[0] + q[1], q[2] + q[3], along));
        bool inside = true;
        for (unsigned j = 0; j < 4; ++j) {
          auto normal = glm::normalize(glm::cross(q[j], q[(j + 1) % 4]));
          inside &= std::abs(glm::dot(up, normal)) * c.world.radius > 490.;
        }
        if (!inside || std::ranges::any_of(neighbors, [&](auto v) {
              return glm::distance(up, v) * c.world.radius < 2400.;
            }))
          continue;
        auto g = planet::sample(c.world, up);
        double slope = glm::length(glm::cross(up, g.normal));
        if (g.water > .1 || g.ice > .2 || g.height < 6. || slope > .11)
          continue;
        auto score = g.soil + g.vegetation * .35 - 3. * slope;
        if (score > best) {
          c.anchor = up;
          best = score;
        }
      }
    }
    if (best == -1.e9)
      d.farming = {};
  }
  return c;
}
} // namespace omg::city
