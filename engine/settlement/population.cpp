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
void populate(GlobalPlan &plan, GenerationQueue &queue) {
  if (queue.size() != plan.regions.size() || queue.size() != plan.land.size() ||
      queue.size() != plan.policies.size())
    throw std::invalid_argument("incomplete settlement inputs");
  std::vector<const Center *> hubs(plan.regions.size());
  std::vector<std::vector<Place>> results(hubs.size());
  for (auto &c : plan.centers)
    hubs.at(c.region) = &c;
  queue.run(Stage::Settlement, dependency(Stage::Reconcile), [&](unsigned i) {
    if (!hubs[i])
      return;
    auto &c = *hubs[i];
    auto &places = results[i];
    places.clear();
    auto &p = plan.regions[i];
    auto &f = p.features;
    auto &land = plan.land[i];
    auto &d = plan.policies[i].demand;
    auto &world = plan.config.world;
    auto &boundary = plan.policies[i].levels.back().boundary;
    // A spherical cap inside the owning polygon cannot collide with another
    // region, even at face seams. Reserve an apron between local surveys.
    auto inscribed = [&](glm::dvec3 up) {
      double margin = world.radius;
      for (unsigned j = 0; j < 4; ++j) {
        auto normal =
            glm::normalize(glm::cross(boundary[j], boundary[(j + 1) % 4]));
        margin =
            std::min(margin, std::abs(glm::dot(normal, up)) * world.radius);
      }
      return margin * .9;
    };
    Function role = f.coast >= .5 && f.accessibility > .55 && d.commerce > .31
                        ? Function::Port
                    : d.industry > .19 && land.area(Land::Industrial) > 4000
                        ? Function::Industrial
                    : f.resources > .32 && f.geologicalRisk > .22
                        ? Function::Resource
                    : d.agriculture > d.commerce ? Function::Agricultural
                                                 : Function::Residential;
    auto add = [&](Id id, Id parent, glm::dvec3 up, Id count, Function use,
                   double radius, Id capacity) {
      double ratio = .16 + .16 * d.industry + .15 * d.commerce +
                     .14 * d.agriculture + .08 * f.accessibility;
      places.push_back({id, parent, i, up, sizeFor(count), use, count,
                        Id(count * ratio), (count + 2) / 3, radius, capacity});
    };
    const double core =
        std::min(inscribed(p.up),
                 std::max(430., .4 * std::sqrt(land.urban + .1 * land.rural)));
    // Service limits affect the settlement, not the physical profile.
    Id capacity =
        land.transport ? p.capacity : std::min<Id>(p.capacity, 999999);
    add(c.id, 0, p.up, c.population, role, core, capacity);
    if (plan.config.regionalPopulation.contains(i) ||
        land.farmland < 40000 || c.population < 400)
      return;
    // Use the actual rural land boundary. A site failing terrain checks stays
    // unoccupied and its people remain in the main population account.
    Id remaining = std::min<Id>(c.population / 3, Id(land.rural / 950.));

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
    // Reserve a farmstead on the production belt, independently of whether
    // the rural fringe supplied a village. Keep it within road-service range.
    auto farm = candidates.size();
    double best = -.1;
    glm::dvec3 field{};
    for (auto &z : land.zones) {
      if (z.use != Land::Agriculture)
        continue;
      auto &q = z.boundary;
      auto inner = glm::normalize(q[0] + q[3]);
      auto outer = glm::normalize(q[1] + q[2]);
      double reach = planet::arcDistance(inner, outer, world.radius);
      if (reach < 3200.)
        continue;
      auto up =
          glm::normalize(glm::mix(inner, outer, std::min(.4, 15000. / reach)));
      auto h = planet::sample(world, up);
      double slope = glm::length(glm::cross(up, h.normal));
      if (h.height < 6 || h.water > .1 || h.ice > .2 || slope > .075)
        continue;
      double quality = h.soil + .4 * h.vegetation - 4. * slope;
      if (quality > best) {
        best = quality;
        field = up;
      }
    }
    if (best > -.1) {
      if (farm > 3) {
        candidates.resize(3);
        farm = 3;
      }
      candidates.emplace_back(best, field);
    }
    constexpr std::array<Id, 4> limits{3200, 870, 132, 12};
    for (size_t j = 0; j < std::min(candidates.size(), limits.size()); ++j) {
      auto [score, up] = candidates[j];
      if (remaining < 4 || score < -.1)
        break;
      auto rank = j == farm ? 3u : unsigned(j);
      Id count = std::min(remaining, limits[rank]);
      if (j + 1 < candidates.size() && remaining > 50)
        count = std::min(count, remaining * 3 / 4);
      double radius = 220. + 6. * std::sqrt(double(count));
      if (inscribed(up) < radius)
        continue;
      double nearest = std::numeric_limits<double>::infinity();
      Id parent = 0;
      bool conflict = false;
      for (auto &other : places) {
        double meters = planet::arcDistance(up, other.up, world.radius);
        if (meters < std::max(1600., other.radius + radius + 350.)) {
          conflict = true;
          break;
        }
        if (meters >= nearest)
          continue;
        bool dry = true;
        for (double t : {.2, .25, .4, .5, .6, .75, .8}) {
          auto h =
              planet::sample(world, glm::normalize(glm::mix(other.up, up, t)));
          if (h.water >= .5 || h.ice >= .65) {
            dry = false;
            break;
          }
        }
        if (dry) {
          nearest = meters;
          parent = other.id;
        }
      }
      if (conflict || !parent)
        continue;
      auto id = derive(c.id, 812, rank);
      add(id, parent, up, count, Function::Agricultural, radius, limits[rank]);
      remaining -= count;
    }
    Id count = c.population;
    for (auto j = 1u; j < places.size(); ++j)
      count -= places[j].residents;
    auto &center = places.front();
    center.jobs = Id(center.jobs * (double(count) / c.population));
    center.homes = (count + 2) / 3;
    center.residents = count;
    center.type = sizeFor(count);
    center.capacity -= c.population - count;
  });
  for (auto &c : plan.centers)
    plan.places.insert(plan.places.end(), results[c.region].begin(), results[c.region].end());
}
Farming GlobalPlan::allocation(unsigned i, bool independent) const {
  auto &p = regions.at(i);
  auto &l = land.at(i);
  auto &a = agriculture.at(i);
  auto &f = p.features;
  // Only the representative farm catchment can support this survey. Reserve
  // part of the available daily recharge for ecological flow and residents.
  // Reserve one disjoint allowance per resident site and one for open land.
  // This is independent of the order in which the surveys actually load.
  auto count = 1 + std::ranges::count(places, i, &Place::region);
  // When the market shrinks, shrink the production belt instead of
  // spreading isolated square metres across a whole climate cell. Every
  // local survey fits in a square of side 2048 m including the apron.
  double allowance = l.farmland / double(count);
  double share = std::min(l.farmIntensity, allowance / (2048. * 2048.));
  double catchment = std::min(200000., allowance);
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
