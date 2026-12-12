#include "engine/settlement/metro/farming.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <queue>
#include <stdexcept>

namespace omg::city::metro {
namespace {
constexpr double areaPerWorker = 42000.;
Scores suitability(const Plan &p, const Neighborhood &c) {
  auto scores = p.agriculture.scores;
  for (unsigned j = 0; j < scores.size(); ++j) {
    if (scores[j] <= 0.)
      continue;
    auto crop = Crop(j);
    auto &n = needs(crop);
    // Regional temperature and growing season constrain all crops. Adjust
    // for local runoff, soil and the work needed to terrace this site.
    double wet = .5 * (p.region.features.moisture + p.region.features.water) +
                 .22 * c.incision - std::min(.27, 4. * c.slope);
    double slope = c.slope / n.slope;
    if (slope >= 1. || c.elevation >= n.elevation) {
      scores[j] = 0.;
      continue;
    }
    scores[j] *= (.42 + .58 * c.soil) * (1. - slope * slope) *
                 std::max(.2, 1. - .85 * std::abs(n.moisture - wet));
  }
  return scores;
}

Practice practice(Crop crop, double rain) {
  switch (crop) {
  case Crop::Rice:
    return Practice::Paddy;
  case Crop::Fruit:
    return Practice::Orchard;
  case Crop::Tea:
    return Practice::Tea;
  case Crop::Forage:
    return Practice::Pasture;
  case Crop::Timber:
    return Practice::Forestry;
  case Crop::Sugarcane:
    return Practice::Plantation;
  default:
    return dailyWater(crop) > rain ? Practice::Irrigated : Practice::Dryland;
  }
}

double fraction(Id id, unsigned k) {
  return double(derive(id, 985, k) >> 11) * 0x1p-53;
}
} // namespace

Farm farmLayout(const Plan &p, const Neighborhood &c) {
  auto scores = suitability(p, c);
  auto weight = scores;
  double total = 0.;
  double best = std::ranges::max(scores);
  for (auto &w : weight) {
    w = w > .43 * best ? w * w * w : 0.;
    total += w;
  }
  if (!(total > 0.) || c.pattern != Pattern::Farmland)
    throw std::invalid_argument("no cultivable land in farm layout");
  // Two adjacent strips share a crop. A stable holding preference preserves
  // diversity among viable crops independent of streaming and page order.
  auto select = [&](unsigned pair) {
    double quota = fraction(c.id, pair) * total;
    for (unsigned j = 0; j < weight.size(); ++j)
      if ((quota -= weight[j]) < 0.)
        return Crop(j);
    return Crop(std::ranges::max_element(weight) - weight.begin());
  };

  Farm result;
  // Keep the long dimension on the contour. Leave the two actual center
  // approaches clear on road cells and narrow unpaved paths elsewhere.
  auto &h = c.heights;
  bool rotate =
      std::abs(h[0] + h[1] - h[2] - h[3]) > std::abs(h[0] + h[3] - h[1] - h[2]);
  const double track = std::min(.022, 3.2 / p.pitch);
  const double gap = std::min(.09, (c.throughRoad ? 20. : 4.6) / p.pitch);
  auto point = [&](double x, double y) {
    double u = rotate ? 1. - y : x, v = rotate ? x : y;
    return glm::mix(glm::mix(c.corners[0], c.corners[1], u),
                    glm::mix(c.corners[3], c.corners[2], u), v);
  };
  for (unsigned k = 0; k < result.size(); ++k) {
    auto crop = select(k / 2);
    double split = .25 + .12 * (fraction(c.id, 4 + k / 2) - .5);
    double x = (k % 4) / 2 * .5, y = k / 4 * .5;
    double left = x + (k % 2 ? split + track : gap);
    double right = x + (k % 2 ? .5 - gap : split - track);
    result[k] = {derive(c.id, 973, k),
                 {point(left, y + gap), point(right, y + gap),
                  point(right, y + .5 - gap), point(left, y + .5 - gap)},
                 crop,
                 practice(crop, p.agriculture.rainfall),
                 scores[unsigned(crop)]};
  }
  return result;
}

double farmAllocation(const GlobalPlan &g, const Place &site) {
  // Ring-fence the outer holdings before allocating the main catchment.
  // All local surveys of the same region must fit the single land ledger.
  double regional = g.land.at(site.region).farmland;
  Id ruralJobs = 0;
  for (auto &other : g.places)
    if (other.region == site.region && other.parent)
      ruralJobs += other.jobs;
  if (!ruralJobs)
    return site.parent ? 0. : regional;
  double share = std::min(areaPerWorker, regional / (3. * ruralJobs));
  return site.parent ? share * site.jobs : regional - share * ruralJobs;
}

void cultivate(Plan &p) {
  double demand =
      (.14 + .58 * p.policy.demand.agriculture + .45 * p.region.agriculture) *
      (p.budget.jurisdiction - p.budget.development) * 1.e6;
  double remaining = std::min(p.farmBudget, demand);
  auto potential = std::ranges::max(p.agriculture.scores);
  if (remaining <= 0. || potential <= 0.)
    return;

  using Step = std::pair<double, unsigned>;
  std::priority_queue<Step, std::vector<Step>, std::greater<>> crops;
  std::vector<Step> candidates;
  std::vector<double> distances(p.cells.size(),
                                std::numeric_limits<double>::infinity());
  std::vector<unsigned> service(p.cells.size(), none);
  std::vector<unsigned> previous(p.cells.size(), none);
  std::vector<bool> road(p.cells.size());
  for (auto &link : p.links)
    road[link.a] = road[link.b] = true;
  for (auto &s : p.centers)
    if (s.role == Function::Agriculture || s.role == Function::Village) {
      crops.emplace(0., s.cell);
      distances[s.cell] = 0.;
      service[s.cell] = s.cell;
    }
  // Small settlements can serve their own fields directly at the edge.
  if (crops.empty() && p.scale <= Scale::SmallCity)
    for (unsigned i = 0; i < p.cells.size(); ++i)
      if (p.cells[i].urban()) {
        crops.emplace(0., i);
        distances[i] = 0.;
        service[i] = i;
      }

  // Resolve access before allocating the quota. A steep patch can be
  // traversed to reach a more productive terrace without being cultivated.
  double reach = std::max(4. * p.pitch,
                          std::sqrt(p.budget.target * 1.e6 / std::numbers::pi));
  while (!crops.empty()) {
    auto [cost, i] = crops.top();
    crops.pop();
    if (cost > distances[i])
      continue;
    auto &c = p.cells[i];
    if (!c.development && !c.waterfront && !c.frozenSoil && c.slope < .052 &&
        c.soil + .48 * p.region.agriculture >
            .46 + 3. * c.slope + .32 * c.incision) {
      double quality = std::ranges::max(suitability(p, c)) / potential;
      if (quality > 0.) {
        double relief =
            std::abs(c.elevation - .25 * (c.heights[0] + c.heights[1] +
                                          c.heights[2] + c.heights[3]));
        double preparation = 35. * c.slope + .96 * c.incision +
                             1.5 * (1. - quality) + 45. * relief / p.pitch;
        candidates.emplace_back(cost / reach + preparation, i);
      }
    }
    for (unsigned j = 0; j < 4; ++j) {
      auto k = p.neighbor(i, j);
      if (k == none)
        continue;
      auto &nextCell = p.cells[k];
      if (nextCell.terrain != GroundType::Land ||
          nextCell.pattern == Pattern::Outside || nextCell.urban())
        continue;
      double step = glm::distance(c.center, nextCell.center);
      double transport =
          step * (1. + 7. * nextCell.slope + .86 * nextCell.incision +
                  .74 * (1. - nextCell.soil) - .28 * road[k]);
      double next = cost + transport;
      if (next < distances[k]) {
        distances[k] = next;
        service[k] = service[i];
        previous[k] = i;
        crops.emplace(next, k);
      }
    }
  }
  std::ranges::sort(candidates);
  for (auto [cost, i] : candidates) {
    auto &c = p.cells[i];
    if (remaining >= c.area) {
      c.pattern = Pattern::Farmland;
      c.farmService = service[i];
      remaining -= c.area;
      // Publish only paths serving allocated holdings. Positive transport
      // costs give every selected field a unique, acyclic way to market.
      // A shared trunk needs just one predecessor per intermediate cell.
      for (auto j = i; previous[j] != none && p.cells[j].farmParent == none;
           j = previous[j])
        p.cells[j].farmParent = previous[j];
    }
  }
}

void assignFarmJobs(Plan &p) {
  // Count only planted strips, not tracks, service roads or clearances.
  std::vector<double> service(p.cells.size());
  p.crops = {};
  for (auto &c : p.cells)
    if (c.pattern == Pattern::Farmland) {
      auto &area = service.at(c.farmService);
      for (auto &strip : farmLayout(p, c)) {
        auto &crop = p.crops[unsigned(strip.crop)];
        auto planted = p.area(strip.boundary);
        ++crop.plots;
        crop.area += planted;
        crop.irrigation += planted * std::max(0., dailyWater(strip.crop) -
                                                      p.agriculture.rainfall);
        area += planted;
      }
    }
  // A village may also serve regional holdings outside its local survey.
  // Family capacity is bounded by buildings and its own regional share.
  constexpr unsigned sector = unsigned(Sector::Agriculture);
  if (p.scale == Scale::Village &&
      std::ranges::max(p.agriculture.scores) > 0.) {
    Id workers = Id(p.farmBudget / areaPerWorker);
    for (auto &c : p.cells)
      if (c.built() && workers) {
        auto slots = std::min(workers, 2 * c.totals.buildings);
        c.totals.capacity.jobs[sector] = slots;
        workers -= slots;
      }
    return;
  }
  double net = 0.;
  Id assigned = 0;
  for (unsigned i = 0; i < service.size(); ++i)
    if (service[i] > 0.) {
      net += service[i];
      auto workers = Id(net / areaPerWorker);
      p.cells[i].totals.capacity.jobs[sector] = workers - assigned;
      assigned = workers;
    }
}
} // namespace omg::city::metro
