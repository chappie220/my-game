#include "engine/settlement/metro/farming.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <queue>
#include <stdexcept>

namespace omg::city::metro {
namespace {
constexpr double areaPerWorker = 42000.;
bool compatible(Crop crop, RuralUse use) {
  bool permanent = crop == Crop::Fruit || crop == Crop::Tea;
  if (use == RuralUse::Garden)
    return permanent;
  if (use == RuralUse::Cropland)
    return !permanent && crop != Crop::Forage && crop != Crop::Timber;
  return use == RuralUse::None;
}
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
    if (slope >= 1. || c.elevation >= n.elevation ||
        !compatible(crop, c.rural)) {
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
  const bool managed =
      c.rural == RuralUse::Garden || c.rural == RuralUse::Cropland;
  auto preferred = c.rural == RuralUse::Garden ? Crop::Tea : Crop::Rice;
  if (managed)
    weight[unsigned(preferred)] = 0.;
  if (managed && std::ranges::max(weight) == 0.)
    weight = scores;
  double total = 0.;
  double best = std::ranges::max(weight);
  for (auto &w : weight) {
    w = w > .43 * best ? w * w * w : 0.;
    total += w;
  }
  if (!(total > 0.) || c.pattern != Pattern::Farmland)
    throw std::invalid_argument("no cultivable land in farm layout");
  // Two adjacent strips share a crop. Rotating their order by a stable
  // offset keeps partial paddy fields from always occupying one corner.
  auto select = [&](unsigned pair) {
    if (managed && scores[unsigned(preferred)] > 0. &&
        (pair + (c.id & 3u)) % 4 < c.preferredPairs)
      return preferred;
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

namespace {
double farmDemand(const Plan &p) {
  if (std::ranges::max(p.agriculture.scores) <= 0.)
    return 0.;
  auto &land = p.budget.rural;
  if (land.basis != RuralBasis::Model)
    return std::min(p.farmBudget, (land.cropland + land.garden) * 1.e6);
  double demand =
      (.14 + .58 * p.policy.demand.agriculture + .45 * p.region.agriculture) *
      (p.budget.jurisdiction - p.budget.development) * 1.e6;
  return std::min(p.farmBudget, demand);
}

double quality(const Plan &p, const Neighborhood &c) {
  if (c.terrain != GroundType::Land || c.pattern == Pattern::Outside ||
      c.development || c.waterfront || c.frozenSoil || c.slope >= .052 ||
      c.soil + .48 * p.region.agriculture <=
          .46 + 3. * c.slope + .32 * c.incision)
    return 0.;
  return std::ranges::max(suitability(p, c)) /
         std::ranges::max(p.agriculture.scores);
}

using Step = std::pair<double, unsigned>;
// Incremental multi-source shortest paths. Opening a new rural market
// only changes sites for which the new approach really costs less.
struct Markets {
  const Plan &p;
  const std::vector<bool> &road;
  std::vector<double> distance;
  std::vector<unsigned> service, previous;
  std::priority_queue<Step, std::vector<Step>, std::greater<>> pending;

  void open(unsigned i) {
    pending.emplace(0., i);
    distance[i] = 0.;
    service[i] = i;
    previous[i] = none;
  }
  Markets(const Plan &plan, const std::vector<bool> &routes)
      : p(plan), road(routes),
        distance(p.cells.size(), std::numeric_limits<double>::infinity()),
        service(p.cells.size(), none), previous(p.cells.size(), none) {
    for (auto &s : p.centers)
      if (s.role == Function::Agriculture || s.role == Function::Village)
        open(s.cell);
    if (p.scale <= Scale::SmallCity)
      for (unsigned i = 0; i < p.cells.size(); ++i)
        if (p.cells[i].urban())
          open(i);
  }
  void cover() {
    while (!pending.empty()) {
      auto [cost, i] = pending.top();
      pending.pop();
      if (cost > distance[i])
        continue;
      for (unsigned j = 0; j < 4; ++j) {
        auto k = p.neighbor(i, j);
        if (k == none)
          continue;
        auto &c = p.cells[k];
        if (c.terrain != GroundType::Land || c.pattern == Pattern::Outside ||
            c.urban())
          continue;
        double step = glm::distance(p.cells[i].center, c.center);
        double next = cost + step * (1. + 7. * c.slope + .86 * c.incision +
                                     .74 * (1. - c.soil) - .28 * road[k]);
        if (next < distance[k]) {
          distance[k] = next;
          service[k] = service[i];
          previous[k] = i;
          pending.emplace(next, k);
        }
      }
    }
  }
};
} // namespace

unsigned additionalMarkets(const Plan &p) {
  if (p.scale < Scale::SmallCity)
    return 0;
  // One rural service district per roughly 2,600 agricultural jobs.
  // Protect the main city in places with a very large rural hinterland.
  double demand = std::ceil(farmDemand(p) / (2600. * areaPerWorker));
  double allowance = .025 * p.budget.target * 1.e6 / (p.pitch * p.pitch);
  auto count = unsigned(std::min({demand, std::floor(allowance), 40.}));
  unsigned initial = p.scale == Scale::SmallCity ? 0 : 4;
  return count > initial ? count - initial : 0;
}

std::vector<unsigned> marketSites(const Plan &p,
                                  std::span<const unsigned> sites,
                                  const std::vector<bool> &road,
                                  unsigned extra) {
  Markets markets(p, road);
  std::vector<unsigned> chosen;
  std::vector<double> fit(p.cells.size());
  for (auto i : sites)
    fit[i] = quality(p, p.cells[i]);
  // Favor broad cultivable terraces over an isolated dry point in a ravine.
  // The neighborhood average also steers a market away from the survey rim.
  std::vector<Step> candidates;
  for (auto i : sites) {
    auto &c = p.cells[i];
    if (!fit[i] || c.built() || c.slope > .037)
      continue;
    double value = 0.;
    for (unsigned side = 0; side < 4; ++side) {
      auto j = p.neighbor(i, side);
      if (j != none && !p.cells[j].built())
        value += fit[j];
    }
    if (value > .85)
      candidates.emplace_back(.14 * fit[i] + .215 * value + .12 * road[i], i);
  }
  double radius = std::sqrt((p.budget.jurisdiction - p.budget.development) *
                            1.e6 / (std::numbers::pi * (3. + extra)));
  markets.cover();
  // A village across a river may be close on a map but unable to collect
  // crops on this bank. Measure the entire unserved terrace before paying
  // for a new crossing. Candidate sites already have surveyed access back
  // to the metropolitan network, including any necessary bridge deck.
  std::vector<double> isolated(p.cells.size());
  std::vector<unsigned> patch;
  for (auto [fertility, i] : candidates) {
    if (std::isfinite(markets.distance[i]) || isolated[i])
      continue;
    patch.clear();
    patch.push_back(i);
    isolated[i] = -1.;
    double arable = 0.;
    for (size_t k = 0; k < patch.size(); ++k) {
      auto index = patch[k];
      arable += fit[index] * p.cells[index].area;
      for (unsigned dir = 0; dir < 4; ++dir) {
        auto j = p.neighbor(index, dir);
        if (j == none || isolated[j] ||
            p.cells[j].terrain != GroundType::Land ||
            p.cells[j].pattern == Pattern::Outside || p.cells[j].urban())
          continue;
        isolated[j] = -1.;
        patch.push_back(j);
      }
    }
    for (auto j : patch)
      isolated[j] = arable;
  }
  while (chosen.size() < extra) {
    markets.cover();
    unsigned best = none;
    double score = 0.;
    for (auto [fertility, i] : candidates) {
      double gap = markets.distance[i] / radius;
      if (gap < .92)
        continue;
      double value = std::isfinite(gap)
                         ? std::min(3.2, gap)
                         : 5. * glm::smoothstep(1.e6, 24.e6, isolated[i]);
      auto benefit = (.25 + fertility) * value;
      if (benefit > score) {
        best = i;
        score = benefit;
      }
    }
    if (best == none)
      break;
    markets.open(best);
    chosen.push_back(best);
  }
  return chosen;
}

namespace {
// Resolve references in area, not in independent per-holding draws. Small
// catchments may have only a few eligible paddies. A fractional preference
// should not disappear at random when the area fits a pair of strips.
void distribute(Plan &p, RuralUse use, double share) {
  const auto crop = use == RuralUse::Garden ? Crop::Tea : Crop::Rice;
  std::vector<Step> sites;
  double desired = 0.;
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (c.rural != use)
      continue;
    desired += share * c.area;
    auto scores = suitability(p, c);
    double score = scores[unsigned(crop)];
    if (score <= 0.)
      continue;
    scores[unsigned(crop)] = 0.;
    if (std::ranges::max(scores) <= 0.) {
      c.preferredPairs = 4;
      desired -= c.area;
      continue;
    }
    // Irrigated rice benefits from flat low ground and tea from drainage.
    double drainage = 2. * c.slope + .08 * c.position - .04 * c.incision;
    sites.emplace_back((crop == Crop::Tea ? -drainage : drainage) - score, i);
  }
  std::ranges::sort(sites);
  for (auto [cost, i] : sites) {
    if (desired <= 0.)
      break;
    auto &c = p.cells[i];
    c.preferredPairs = static_cast<unsigned char>(
        std::min(4., std::round(4. * desired / c.area)));
    desired -= c.preferredPairs * .25 * c.area;
  }
}
} // namespace

void cultivate(Plan &p) {
  double remaining = farmDemand(p);
  if (remaining <= 0.)
    return;
  std::vector<bool> road(p.cells.size());
  for (auto &link : p.links)
    road[link.a] = road[link.b] = true;
  Markets markets(p, road);
  markets.cover();
  auto &previous = markets.previous;
  auto &service = markets.service;
  // Resolve access before allocating the quota. A steep patch can be
  // traversed to reach a more productive terrace without being cultivated.
  double reach = std::max(4. * p.pitch,
                          std::sqrt(p.budget.target * 1.e6 / std::numbers::pi));
  std::vector<Step> candidates;
  std::vector<double> viability(p.cells.size());
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    double cost = markets.distance[i];
    if (!std::isfinite(cost))
      continue;
    double score = quality(p, c);
    if (score <= 0.)
      continue;
    double relief = std::abs(c.elevation - .25 * (c.heights[0] + c.heights[1] +
                                                  c.heights[2] + c.heights[3]));
    double preparation = 19. * c.slope + .8 * c.incision + 1.5 * (1. - score) +
                         22. * relief / p.pitch + .67 * c.relief +
                         .42 * c.position;
    viability[i] = score / (1. + std::max(0., preparation));
    candidates.emplace_back(cost / reach + preparation, i);
  }
  // Adjacent holdings can share drainage, turning space and machinery. Pool
  // the viability of the surrounding terrace without spreading a crop over
  // a barrier, the urban reserve or a parcel outside the land account.
  if (p.scale >= Scale::SmallCity && !candidates.empty()) {
    auto next = viability;
    for (unsigned iteration = 0; iteration < 8; ++iteration) {
      for (auto [cost, i] : candidates) {
        double share = 0.;
        for (unsigned dir = 0; dir < 4; ++dir) {
          auto j = p.neighbor(i, dir);
          if (j != none)
            share += viability[j];
        }
        next[i] = .28 * viability[i] + .18 * share;
      }
      std::swap(viability, next);
    }
    for (auto &[cost, i] : candidates)
      cost -= 1.55 * viability[i];
  }
  auto allocate = [&](const std::vector<Step> &order, RuralUse use,
                      double quota) {
    for (auto [cost, i] : order) {
      auto &c = p.cells[i];
      if (c.pattern != Pattern::Natural || remaining < c.area ||
          (use == RuralUse::None ? quota < c.area : quota < .5 * c.area))
        continue;
      c.pattern = Pattern::Farmland;
      c.rural = use;
      c.farmService = service[i];
      remaining -= c.area;
      quota -= c.area;
      // Publish only paths serving allocated holdings. Positive transport
      // costs give every selected field a unique, acyclic way to market.
      // A shared trunk needs just one predecessor per intermediate cell.
      for (auto j = i; previous[j] != none && p.cells[j].farmParent == none;
           j = previous[j])
        p.cells[j].farmParent = previous[j];
    }
  };
  auto &land = p.budget.rural;
  if (land.basis == RuralBasis::Model) {
    std::ranges::sort(candidates);
    allocate(candidates, RuralUse::None, remaining);
    return;
  }
  // Reference figures are targets rounded to the nearest whole holding.
  // The regional ledger remains a hard limit, including the final holding.
  remaining = p.farmBudget;
  // Two separate gross land accounts. Competition for flat irrigable land
  // favors annual crops. Orchards can use better-drained higher terraces.
  // Neither target relaxes the soil, frost or crop suitability exclusions.
  for (auto use : {RuralUse::Cropland, RuralUse::Garden}) {
    std::vector<Step> eligible;
    for (auto [cost, i] : candidates) {
      auto &c = p.cells[i];
      if (c.pattern != Pattern::Natural)
        continue;
      auto scores = suitability(p, c);
      double best = 0.;
      for (unsigned k = 0; k < scores.size(); ++k)
        if (compatible(Crop(k), use))
          best = std::max(best, scores[k]);
      if (best <= 0.)
        continue;
      double adjustment = use == RuralUse::Garden
                              ? -.56 * c.position - 10. * c.slope
                              : .23 * c.position + 9. * c.slope;
      eligible.emplace_back(cost + adjustment - best, i);
    }
    std::ranges::sort(eligible);
    allocate(eligible, use,
             1.e6 * (use == RuralUse::Garden ? land.garden : land.cropland));
    distribute(p, use,
               use == RuralUse::Garden ? land.teaShare : land.paddyShare);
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
