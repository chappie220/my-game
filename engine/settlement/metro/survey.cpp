#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <numbers>
#include <numeric>
#include <queue>

namespace omg::city::metro {
namespace {
// Sample the corridor and shore once in the place's frame. No tile chooses
// its own grid direction. Orthogonal curvature follows the regional style.
struct Chart {
  Point along, across;
  double pitch, phase, bend;
  Chart(const Plan &p, Point approach) {
    if (glm::length(approach) < .5)
      approach = {1., 0.};
    Point water{};
    for (int i = 0; i < 20; ++i) {
      double a = std::numbers::pi * .1 * i;
      Point d{std::cos(a), std::sin(a)};
      for (double r : {2400., 6000., 12000., 22000.}) {
        auto s = planet::sample(p.world, p.up(d * r));
        water += d * ((s.water + .24 * s.incision) * (2400. / r));
      }
    }
    if (glm::length(water) > .1) {
      auto coast = glm::normalize(Point(-water.y, water.x));
      if (glm::dot(coast, approach) < 0.)
        coast = -coast;
      double w = std::clamp(.18 + .54 * p.policy.architecture.coastal, .18, .8);
      approach = glm::mix(approach, coast, w);
    }
    along = glm::normalize(approach);
    across = {-along.y, along.x};
    pitch = p.pitch;
    phase = double(p.id % 10007) * .000628;
    bend = .48 + .36 * p.region.morphology[2] +
           .32 * p.policy.architecture.coastal;
  }
  Point at(double x, double y) const {
    // Composed low-amplitude shears preserve shared corners and orientation.
    double u =
        x + bend * (2.4 * (std::sin(y * .106 + phase) - std::sin(phase)) +
                    .32 * std::sin(y * .52 + x * .14));
    double v =
        y + bend * (1.86 * (std::sin(u * .138 - phase) + std::sin(phase)) +
                    .27 * std::sin(u * .73 - y * .19));
    return (along * u + across * v) * pitch;
  }
};
struct Sample {
  double height, slope, soil, water, channel, ice;
  float vegetation;
};
Sample probe(const Plan &p, Point point) {
  auto up = p.up(point);
  auto s = planet::sample(p.world, up);
  double incline = glm::length(glm::cross(up, s.normal)) /
                   std::max(.01, glm::dot(up, s.normal));
  return {s.height, incline, s.soil, s.water, s.incision, s.ice, s.vegetation};
}

Id address(Id parent, int x, int y) {
  return derive(parent, 956, (Id(std::uint32_t(x)) << 32) | std::uint32_t(y));
}
using Rank = std::pair<double, unsigned>;

// Compare the mean height of a terrace with the broader watershed. Sample
// across the entire chart before drawing any boundaries. An administrative
// line must never turn a coastal valley or forest into a ridge.
void relief(Plan &p, std::vector<Rank> &ranked) {
  const unsigned stride = p.side + 1;
  std::vector<glm::dvec3> sums(stride * stride, glm::dvec3{});
  auto at = [&](unsigned x, unsigned y) -> auto & {
    return sums[y * stride + x];
  };
  for (unsigned y = 0; y < p.side; ++y) {
    glm::dvec3 row{};
    for (unsigned x = 0; x < p.side; ++x) {
      auto &c = p.cells[y * p.side + x];
      if (c.terrain != GroundType::Ocean)
        row += glm::dvec3{1., c.elevation, c.elevation * c.elevation};
      at(x + 1, y + 1) = row + at(x + 1, y);
    }
  }
  auto sample = [&](unsigned x, unsigned y, unsigned radius) {
    auto x0 = x - std::min(x, radius), x1 = std::min(p.side, x + radius + 1);
    auto y0 = y - std::min(y, radius), y1 = std::min(p.side, y + radius + 1);
    auto data = at(x1, y1) - at(x0, y1) - at(x1, y0) + at(x0, y0);
    double mean = data.y / data.x;
    return std::pair{mean,
                     std::sqrt(std::max(0., data.z / data.x - mean * mean))};
  };
  auto near = unsigned(std::round(1000. / p.pitch));
  auto far = unsigned(std::round(4800. / p.pitch));
  std::vector<double> affinity(p.cells.size());
  for (auto [rank, i] : ranked) {
    auto &c = p.cells[i];
    auto [local, height] = sample(i % p.side, i / p.side, near);
    auto [region, spread] = sample(i % p.side, i / p.side, far);
    c.position = float(std::tanh((local - region) / std::max(4., spread)));
    c.relief = float(glm::smoothstep(1.25, 15., height));
    // Crossing a local divide costs more than continuing down its valley.
    affinity[i] = rank * (1. + .17 * c.position + .09 * c.relief);
  }
  // Grow a connected catchment. The search can cross marine water to an
  // island, but the passage never counts towards the terrestrial area.
  std::priority_queue<Rank, std::vector<Rank>, std::greater<>> next;
  std::vector<bool> queued(p.cells.size());
  auto offer = [&](unsigned i) {
    if (i == none || queued[i])
      return;
    queued[i] = true;
    auto &c = p.cells[i];
    double score =
        c.terrain == GroundType::Ocean ? glm::length(c.center) : affinity[i];
    next.emplace(score, i);
  };
  offer(unsigned(p.cells.size() / 2));
  ranked.clear();
  auto remaining = p.budget.jurisdiction * 1.e6;
  while (remaining > 0. && !next.empty()) {
    auto [score, i] = next.top();
    next.pop();
    auto &c = p.cells[i];
    if (c.terrain != GroundType::Ocean) {
      ranked.emplace_back(score, i);
      remaining -= c.area;
    }
    for (unsigned dir = 0; dir < 4; ++dir)
      offer(p.neighbor(i, dir));
  }
}
} // namespace
void survey(Plan &p, Point approach) {
  Chart chart(p, approach);
  // Enclose the jurisdiction with enough spare coastline to replace ocean.
  int n =
      int(std::ceil(.84 * std::sqrt(p.budget.jurisdiction * 1.e6) / p.pitch)) +
      3;
  n = std::max(n, 9);
  if (n > 220)
    throw std::invalid_argument(
        "jurisdiction too large for neighborhood scale");
  p.side = unsigned(2 * n + 1);
  p.cells.resize(p.side * p.side);
  std::vector<std::pair<double, unsigned>> ranked;
  ranked.reserve(p.cells.size());
  std::vector<Sample> probes(p.cells.size());
  for (int y = -n; y <= n; ++y)
    for (int x = -n; x <= n; ++x) {
      unsigned i = unsigned(y + n) * p.side + unsigned(x + n);
      auto &c = p.cells[i];
      c.id = address(p.id, x, y);
      c.corners = {chart.at(x - .5, y - .5), chart.at(x + .5, y - .5),
                   chart.at(x + .5, y + .5), chart.at(x - .5, y + .5)};
      c.center =
          std::accumulate(c.corners.begin(), c.corners.end(), Point{}) * .25;
      auto &s = probes[i];
      s = probe(p, c.center);
      c.elevation = s.height;
      c.soil = s.soil;
      c.slope = s.slope;
      c.incision = s.channel;
      c.vegetation = s.vegetation;
      c.frozenSoil = s.ice > .2;
      c.area = p.area(c.corners);
      c.heights.fill(s.height);
      if (s.height <= 0. || s.water >= .5) {
        c.terrain = GroundType::Ocean;
        continue;
      }
      // Administrative catchments include mountains and inland channels. Marine
      // area never uses the land quota, even in the island/coast studies.
      double radial = glm::length(c.center);
      if (p.scale <= Scale::Town)
        radial += p.pitch * (s.ice > maximumSettlementIce || s.height < 6. ||
                                     s.channel > .91 || s.slope > .07
                                 ? 8.
                                 : 0.);
      ranked.emplace_back(
          .68 * radial + .32 * p.pitch * std::hypot(.86 * x, 1.14 * y) +
              .35 * std::abs(s.height - p.region.features.elevation),
          i);
    }
  if (p.scale >= Scale::SmallCity)
    relief(p, ranked);
  else
    std::ranges::sort(ranked);
  const auto quota = p.budget.jurisdiction * 1.e6;
  double assigned = 0.;
  struct Corner {
    Sample value{};
    bool loaded{};
  };
  std::vector<Corner> samples((p.side + 1) * (p.side + 1));
  for (auto [distance, i] : ranked) {
    auto &c = p.cells[i];
    if (assigned >= quota || (assigned > 0. && quota - assigned < .5 * c.area))
      break;
    c.pattern = Pattern::Natural;
    assigned += c.area;
    auto s = probes[i];

    double minZ = s.height, maxZ = s.height, ice = s.ice, grade = 0.;
    unsigned corner = i + i / p.side;
    unsigned indices[] = {corner, corner + 1, corner + p.side + 2,
                          corner + p.side + 1};
    for (unsigned j = 0; j < 4; ++j) {
      auto &q = samples[indices[j]];
      if (!q.loaded) {
        q.value = probe(p, c.corners[j]);
        q.loaded = true;
      }
      c.heights[j] = q.value.height;
      minZ = std::min(minZ, c.heights[j]);
      maxZ = std::max(maxZ, c.heights[j]);
      ice = std::max(ice, q.value.ice);
      c.incision = std::max(c.incision, q.value.channel);
    }
    for (unsigned j = 0; j < 4; ++j) {
      auto k = (j + 1) % 4;
      grade = std::max(grade, std::abs(c.heights[k] - c.heights[j]) /
                                  glm::distance(c.corners[k], c.corners[j]));
      if (c.incision > .48 && c.incision < .9625) {
        auto h = probe(p, .5 * (c.corners[k] + c.corners[j]));
        c.incision = std::max(c.incision, h.channel);
      }
    }
    c.slope = std::max(c.slope, grade);
    // The threshold for cultivating a field is stricter than that for a
    // foundation. Short town streets can follow steeper terraces without
    // relaxing the grade limit on any road or elevated corridor.
    c.frozenSoil = ice > .2;
    const bool local = p.scale <= Scale::Town;
    if (minZ < 6.)
      c.terrain = GroundType::Wetland;
    else if (ice > maximumSettlementIce)
      c.terrain = GroundType::Preserve;
    else if (c.incision >= .9625)
      c.terrain = GroundType::River;
    else if (c.slope > .092 || grade > (local ? .082 : .055) ||
             maxZ - minZ > (local ? .11 : .073) * p.pitch)
      c.terrain = GroundType::Mountain;
  }
  for (auto &other : p.reserves) {
    auto center = Point(p.frame.local(other.up * p.world.radius));
    double radius = std::max(700., other.radius) + p.pitch * .84;
    for (auto &c : p.cells)
      if (c.pattern != Pattern::Outside && c.terrain == GroundType::Land &&
          glm::distance(center, c.center) < radius)
        c.terrain = GroundType::Preserve;
  }
  // Continue shared survey vertices across the outer, unsurveyed apron.
  // Use adjacent center samples only where no precise survey exists.
  for (unsigned y = 0; y <= p.side; ++y)
    for (unsigned x = 0; x <= p.side; ++x) {
      auto &v = samples[y * (p.side + 1) + x];
      if (v.loaded)
        continue;
      unsigned count = 0;
      for (unsigned j = y ? y - 1 : 0; j <= std::min(p.side - 1, y); ++j)
        for (unsigned i = x ? x - 1 : 0; i <= std::min(p.side - 1, x); ++i) {
          v.value.height += std::max(0., p.cells[j * p.side + i].elevation);
          ++count;
        }
      v.value.height /= count;
    }
  for (unsigned i = 0; i < p.cells.size(); ++i)
    if (p.cells[i].pattern == Pattern::Outside) {
      auto j = i + i / p.side;
      p.cells[i].heights = {samples[j].value.height,
                            samples[j + 1].value.height,
                            samples[j + p.side + 2].value.height,
                            samples[j + p.side + 1].value.height};
    }
  if (assigned < .5 * quota)
    throw std::runtime_error("insufficient terrestrial area in survey");
  // Compact settlements often straddle a ravine. Prefer the closest terrace
  // that actually fits the target to a nearer but isolated dry knoll.
  std::vector<double> fit;
  if (p.scale <= Scale::Town) {
    fit.resize(p.cells.size());
    std::vector<unsigned> patch;
    for (unsigned start = 0; start < p.cells.size(); ++start) {
      auto dry = [&](unsigned i) {
        return i != none && !fit[i] && p.cells[i].pattern != Pattern::Outside &&
               p.cells[i].terrain == GroundType::Land;
      };
      if (!dry(start))
        continue;
      patch.clear();
      patch.push_back(start);
      fit[start] = -1.;
      double area = 0.;
      for (size_t h = 0; h < patch.size(); ++h) {
        auto i = patch[h];
        area += p.cells[i].area;
        for (unsigned dir = 0; dir < 4; ++dir) {
          auto j = p.neighbor(i, dir);
          if (dry(j)) {
            fit[j] = -1.;
            patch.push_back(j);
          }
        }
      }
      for (unsigned i : patch)
        fit[i] = area;
    }
  }
  double best = std::numeric_limits<double>::infinity();
  for (auto [distance, i] : ranked) {
    auto &c = p.cells[i];
    if (c.pattern == Pattern::Outside)
      continue;
    unsigned count = 0;
    for (unsigned j = 0; j < 4; ++j) {
      auto k = p.neighbor(i, j);
      if (k == none || p.cells[k].pattern == Pattern::Outside)
        p.boundary.push_back({c.corners[j], c.corners[(j + 1) % 4]});
      if (k == none)
        continue;
      auto terrain = p.cells[k].terrain;
      c.waterfront |= terrain == GroundType::River ||
                      terrain == GroundType::Wetland ||
                      terrain == GroundType::Ocean;
      count += terrain == GroundType::Land;
    }
    if (c.terrain != GroundType::Land)
      continue;
    // Prefer a local terrace with room for several through routes.
    double cost = distance + p.pitch * (7. * c.slope + .85 * (4 - count) -
                                        .17 * c.waterfront);
    if (!fit.empty() && fit[i] < p.budget.target * 1.e6) {
      cost += 1.e6 + (p.budget.target * 1.e6 - fit[i]) / p.pitch;
      if (fit[i] < compactTownArea * p.place.residents)
        cost += 1.e6;
    }
    if (cost < best) {
      best = cost;
      p.core = i;
    }
  }
  if (p.core == none)
    throw LandShortfall("no buildable metropolitan terrace");
}
} // namespace omg::city::metro
