#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <numbers>
#include <queue>
#include <tuple>

namespace omg::city::metro {
namespace {
using enum Function;
double jobWeight(Function f) {
  switch (f) {
  case Core:
    return 1.;
  case Commercial:
  case Transit:
    return .92;
  case Industry:
  case HighDensity:
    return .77;
  case Education:
  case Health:
  case Government:
  case Logistics:
    return .65;
  case Historic:
  case Waterfront:
    return .55;
  case Ecology:
    return .15;
  default:
    return .37;
  }
}
double suitability(Function f, const Neighborhood &c, double distance,
                   double clearance) {
  // Prefer complementary rings of services and a peripheral freight belt.
  // Waterfront sites must actually border the surveyed water network.
  double radius = .66, weight = 1., fit = -3. * c.slope;
  switch (f) {
  case Historic:
    radius = .27;
    fit += .36 * c.waterfront;
    break;
  case Commercial:
    radius = .52;
    fit += .1 * c.waterfront;
    break;
  case HighDensity:
  case Health:
  case Government:
    radius = .49;
    break;
  case Transit:
    radius = .71;
    fit -= .12 * c.waterfront;
    break;
  case Industry:
  case Logistics:
    radius = .94;
    fit -= .62 * c.waterfront + 5. * c.slope;
    break;
  case LowDensity:
    radius = .99;
    break;
  case Ecology:
    fit += .48 * c.waterfront + 6. * c.slope;
    radius = .86;
    break;
  case Waterfront:
    if (!c.waterfront)
      return -1.e6;
    weight = .32;
    break;
  default:
    break;
  }
  return fit + .84 * clearance - weight * std::abs(distance - radius);
}
void seedCenters(Plan &p, const std::vector<unsigned> &urban, double radius) {
  if (urban.size() < 4)
    return;
  std::vector<double> clearance(p.cells.size(), 1.e12);
  auto update = [&](unsigned chosen) {
    for (unsigned i : urban)
      clearance[i] =
          std::min(clearance[i],
                   glm::distance(p.cells[i].center, p.cells[chosen].center));
  };
  update(p.core);
  auto add = [&](Function role, bool secondary) {
    double best = -1.e5;
    unsigned chosen = none;
    for (unsigned i : urban) {
      if (clearance[i] < std::max(.91 * p.pitch, .107 * radius))
        continue;
      auto &c = p.cells[i];
      double dist = glm::distance(c.center, p.cells[p.core].center);
      double quality =
          suitability(role, c, dist / radius, clearance[i] / radius);
      if (quality > best) {
        chosen = i;
        best = quality;
      }
    }
    if (chosen == none)
      return;
    auto &c = p.cells[chosen];
    double reach =
        std::clamp(radius * (secondary ? .22 : .14), 1.6 * p.pitch, 5800.);
    p.centers.push_back({derive(c.id, 958, unsigned(role)), role, chosen, none,
                         reach, secondary});
    update(chosen);
  };
  constexpr std::array first{Commercial, HighDensity,   Historic,   Industry,
                             Government, MediumDensity, Waterfront, Transit,
                             LowDensity, Education,     Health,     Logistics,
                             Ecology};
  // Rural services share the village crossroads. Do not partition one
  // village into fictitious city districts just because its blocks are small.
  unsigned n = p.scale == Scale::Village
                   ? 0u
                   : std::min<unsigned>(first.size(), urban.size() / 6);
  for (unsigned i = 0; i < n; ++i) {
    auto f = first[i];
    add(f, f == Commercial || f == Transit || f == Industry ||
               f == HighDensity || f == Government || f == Health);
  }
  auto &d = p.policy.demand;
  unsigned count = unsigned(p.budget.target / (29. - 7. * d.housing));
  for (unsigned i = n; i < count; ++i) {
    auto roll = double(derive(p.id, 961, i) % 1000) * .001;
    Function role = roll < .16 * d.commerce                      ? Commercial
                    : roll < .16 * d.commerce + .13 * d.industry ? Industry
                    : roll < .34                                 ? HighDensity
                    : roll < .66                                 ? MediumDensity
                    : roll < .88                                 ? LowDensity
                    : i % 2                                      ? Transit
                                                                 : Education;
    add(role, role == Transit || role == Commercial);
  }
  for (unsigned i = 0; i < p.budget.extraCenters; ++i)
    add(i % 2 ? Commercial : Transit, true);
}

// Network Voronoi cells remain connected to their own seed. A bridge has
// real length and a transfer penalty; a geometric near neighbor across an
// uncrossed river cannot win a district on the other bank.
void catchments(Plan &p) {
  using Step = std::tuple<double, unsigned, unsigned>;
  std::priority_queue<Step, std::vector<Step>, std::greater<>> queue;
  std::vector<std::vector<unsigned>> edges(p.cells.size());
  for (auto &link : p.links) {
    if (!p.cells[link.a].built() ||
        p.cells[link.a].pattern != p.cells[link.b].pattern)
      continue;
    edges[link.a].push_back(link.b);
    edges[link.b].push_back(link.a);
  }
  for (unsigned i = 0; i < p.centers.size(); ++i) {
    auto &s = p.centers[i];
    s.district = i;
    District d;
    d.id = derive(s.id, 962);
    d.role = s.role;
    d.center = i;
    p.districts.push_back(std::move(d));
    queue.emplace(0., i, s.cell);
  }
  while (!queue.empty()) {
    auto [time, k, i] = queue.top();
    queue.pop();
    auto &c = p.cells[i];
    if (c.district != none)
      continue;
    c.district = k;
    auto &d = p.districts[k];
    d.cells.push_back(i);
    d.area += c.area;
    for (unsigned j : edges[i]) {
      auto &q = p.cells[j];
      if (q.district != none)
        continue;
      double dist = glm::distance(c.center, q.center);
      double cost = dist * (1. + q.slope * 3. + .4 * (dist > p.pitch * 1.6));
      queue.emplace(time + cost, k, j);
    }
  }
}
double demand(const Plan &p, const Neighborhood &c, double radius) {
  auto role = p.districts.at(c.district).role;
  if (!c.urban()) {
    if (role == Satellite)
      return .47;
    if (role == Industry || role == Logistics)
      return .31;
    return .1;
  }
  if (p.scale == Scale::Village)
    return .12;
  auto &d = p.policy.demand;
  double primary = glm::distance(c.center, p.cells[p.core].center) / radius;
  double peak = 0.;
  for (auto &s : p.centers) {
    if (!s.secondary)
      continue;
    auto offset = c.center - p.cells[s.cell].center;
    double w = glm::dot(offset, offset) / (s.influence * s.influence);
    peak = std::max(peak, jobWeight(s.role) / (1. + w));
  }
  double centrality = 1. / (1. + 4.5 * primary * primary);
  double value = .08 + .62 * centrality + .33 * peak + .14 * jobWeight(role) +
                 .07 * d.urban + .05 * d.commerce - 1.15 * c.slope -
                 .06 * c.waterfront;
  if (role == LowDensity || role == Ecology)
    value *= .61;
  if (role == Industry || role == Logistics)
    value *= .82;
  if (p.place.type >= SettlementType::Town)
    value *= .72;
  return std::clamp(value, .08, 1.);
}
} // namespace

void divide(Plan &p) {
  std::vector<unsigned> urban;
  for (unsigned i = 0; i < p.cells.size(); ++i)
    if (p.cells[i].urban())
      urban.push_back(i);
  double radius = std::sqrt(p.budget.target * 1.e6 / std::numbers::pi);
  seedCenters(p, urban, radius);
  catchments(p);
  for (unsigned i = 0; i < p.cells.size(); ++i) {
    auto &c = p.cells[i];
    if (!c.built())
      continue;
    c.density = demand(p, c, radius);
    auto &d = p.districts.at(c.district);
    for (unsigned dir = 0; dir < 4; ++dir) {
      auto j = p.neighbor(i, dir);
      if (j == none || p.cells[j].district != c.district)
        d.boundary.push_back({c.corners[dir], c.corners[(dir + 1) % 4]});
    }
  }
}
} // namespace omg::city::metro
