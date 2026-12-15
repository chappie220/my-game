#include "engine/settlement/survey.hpp"
#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/land.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>
#include <unordered_set>

namespace omg::city {
namespace {
using D = glm::dvec3;
constexpr unsigned side = 5, count = side * side;
constexpr unsigned probe[]{2, 5, 8, 11, 14}, border[]{0, 4, 7, 9, 12, 16};
enum Side : unsigned { Left, Right, Bottom, Top };

double area(planet::Tile t, unsigned k, double radius) {
  unsigned x = k % side, y = k / side;
  auto at = [&](unsigned i, unsigned j) {
    return planet::direction(t, border[i], border[j]);
  };
  return sphericalArea(
             {at(x, y), at(x + 1, y), at(x + 1, y + 1), at(x, y + 1)}) *
         radius * radius;
}
D boundary(planet::Tile t, unsigned k, unsigned edge) {
  unsigned x = k % side, y = k / side;
  return planet::direction(
      t, edge < Bottom ? border[x + (edge == Right)] : probe[x],
      edge >= Bottom ? border[y + (edge == Top)] : probe[y]);
}
unsigned outer(unsigned edge, unsigned along) {
  if (edge < Bottom)
    return along * side + (edge == Left ? 0 : side - 1);
  return along + (edge == Bottom ? 0 : count - side);
}

double unit(double x) { return std::clamp(x, 0., 1.); }

double moisture(double rain, const planet::Surface &h) {
  return rain * (.25 + .6 * h.soil);
}
double freshwater(double rain, const planet::Surface &h) {
  return .4 * moisture(rain, h) + .08 * h.incision + .15 * rain;
}

// The air column is shared with the ocean cell; substrate, slope, elevation
// and cover come from the actual dry point. There is no simulated aquifer
// under a marine anchor, so credit rainfall and channel clues only.
void recover(const PlanningClimate &climate, RegionProfile &p,
             const LandSurvey &s, const planet::Surface &h, double slope) {
  auto &f = p.features;
  p.up =
      planet::direction(p.tile, probe[s.anchor % side], probe[s.anchor / side]);
  auto angles = planet::angles(p.up);
  f.latitude = angles.x;
  f.longitude = angles.y;
  f.temperature += .006 * (f.elevation - h.height);
  f.elevation = h.height;
  f.slope = slope;
  f.curvature = 0.;
  for (auto j : p.adjacent) {
    auto &neighbor = climate.snapshot->grid()[j];
    double d =
        planet::arcDistance(p.up, neighbor.up, climate.definition.radius);
    f.curvature += (neighbor.height - h.height) / (d * d);
  }
  f.coast = 1. - double(s.dry) / count;
  f.geology = h.ice > maximumSettlementIce ? Geology::Glacial
              : h.rock + h.gravel > .44    ? Geology::Bedrock
              : h.sand > .42               ? Geology::Sand
                                           : Geology::Sediment;
  f.soil = f.temperature < 271.15 ? env::Soil::frozen
           : h.rock > .58         ? env::Soil::rocky
           : h.sand > .42         ? env::Soil::sand
                                  : env::Soil::loam;
  f.vegetation = h.vegetation;
  f.macroSuitability=h.macroSuitability;
  f.cover = h.ice > maximumSettlementIce ? Cover::Ice
            : h.vegetation > .5          ? Cover::Forest
            : h.vegetation > .12         ? Cover::Grass
                                         : Cover::Bare;
  f.nutrients = unit(.4 * h.soil + .18 * h.vegetation);
  f.depth = .05 + .3 * h.soil;
  f.drainage = unit((.5 + .35 * h.sand) / (1. + 2. * slope));
  const double rain = unit(f.precipitation / 4.);
  f.flow = 0.;
  f.river = .4 * h.incision;
  f.moisture = moisture(rain, h);
  f.water = freshwater(rain, h);
  f.protection = unit(h.ice + .2 * h.vegetation);
  f.flood = unit((6. - h.height) / 6. + .25 * f.river + h.water);
  f.resources = unit(.4 * (h.rock + h.gravel) + .35 * f.vegetation +
                     .25 * f.nutrients * h.soil);
}
} // namespace

RegionProfile surveyRegion(const PlanningClimate &climate, unsigned index,
                           LandSurvey &s) {
  auto p = observedCenter(climate, index);
  const auto &world = climate.definition;
  const auto &grid = climate.snapshot->grid();
  s = {};
  s.samples = count;
  const auto lake = [](const env::Cell &c) {
    return !c.ocean && (c.closed || c.spill > c.height + 1.) && c.water > 0.;
  };
  s.lakeside = lake(grid[index]) ||
               std::ranges::any_of(p.adjacent,
                                   [&](unsigned i) { return lake(grid[i]); });
  double best = -std::numeric_limits<double>::infinity(), grade{};
  planet::Surface selected;
  // Compare alternative foundations inside the same catchment. Preserve
  // waterfront and valley evidence tied to the hydrological grid, and vetoes.
  const auto &f = p.features;
  const bool interior = !grid[index].ocean && f.cover != Cover::Ice &&
                        f.cover != Cover::Wetland && f.protection <= .85 &&
                        f.flood < .8 && f.slope <= .08 && f.river < .5 &&
                        f.elevation > 40 && f.coast < .5;
  for (unsigned k = 0; k < count; ++k) {
    auto up = planet::direction(p.tile, probe[k % side], probe[k / side]);
    auto h = planet::sample(world, up);
    if (h.water >= .5)
      continue;
    s.dryMask |= 1u << k;
    double a = area(p.tile, k, world.radius);
    s.landArea += a;
    double slope =
        std::tan(std::acos(std::clamp(glm::dot(h.normal, up), .01, 1.)));
    s.plain |= slope < .04 && h.height < 900.;
    s.mountain |= slope > .11 || h.height > 1500.;
    s.valley |= h.incision > .25 && slope < .11;
    bool usable = h.height >= 6. && h.water < .1 &&
                  h.ice <= maximumSettlementIce && slope <= .11;
    if (usable) {
      s.usableMask |= 1u << k;
      s.buildableArea += a;
    }
    if (!grid[index].ocean && (!interior || !usable))
      continue;
    // Favor viable foundations with freshwater, then terrain quality.
    bool supplied = freshwater(unit(p.features.precipitation / 4.), h) >=
                    minimumRecoveredWater;
    double score = 8. * usable + 4. * supplied + h.soil + .4 * h.vegetation +
                   .2 * h.incision - unit(4. * slope) -
                   .35 * unit(h.height / 3000.);
    if (interior) {
      if (h.height < 8 || h.ice > .1 || slope > .08)
        continue;
      // A nearby site can use existing river access more cheaply.
      score = .48 * h.soil + .24 * h.vegetation + .12 * h.incision -
              4. * slope - .00008 * h.height -
              .035 * std::hypot(double(k % side) - 2., double(k / side) - 2.);
    }
    if (usable && h.macroSuitability>=0.f) score+=.36*double(h.macroSuitability);
    if (score > best) {
      s.anchor = k;
      best = score;
      selected = h;
      grade = slope;
    }
  }
  s.dry = std::popcount(s.dryMask);
  s.usable = std::popcount(s.usableMask);
  s.landArea = std::min(s.landArea, p.features.area);
  s.buildableArea = std::min(s.buildableArea, s.landArea);
  s.lakeside &= s.dry != 0;
  s.coast = s.dry && (s.dry < count || p.features.coast > 0.);
  if (grid[index].ocean && s.dry) {
    s.recovered = true;
    recover(climate, p, s, selected, grade);
  }
  if (interior && s.anchor != 12) {
    // Preserve shared catchment water and ecological masks. Sample the
    // selected terrace's ground and lapse rate, not a second climate cell.
    auto basin = p.features;
    recover(climate, p, s, selected, grade);
    auto &site = p.features;
    site.coast = basin.coast;
    site.flow = basin.flow;
    site.flood = std::max(site.flood, basin.flood);
    site.protection = std::max(site.protection, basin.protection);
    site.river = .7 * basin.river + .3 * site.river;
    site.water = basin.water;
    site.moisture = basin.moisture;
    site.depth = basin.depth;
    site.drainage = basin.drainage;
    site.nutrients = .7 * basin.nutrients + .3 * site.nutrients;
  }
  // Each interior edge and each cross-tile edge is sampled by one owner.
  // A dry endpoint alone cannot bridge the sea to another dry endpoint.
  for (unsigned k = 0; k < count; ++k) {
    if (!(s.dryMask & (1u << k)))
      continue;
    unsigned x = k % side, y = k / side;
    for (unsigned e = 0; e < 4; ++e) {
      bool outside = e == Left     ? !x
                     : e == Right  ? x + 1 == side
                     : e == Bottom ? !y
                                   : y + 1 == side;
      if (outside) {
        if (p.adjacent[e] < index)
          continue;
      } else if ((e != Right && e != Top) ||
                 !(s.dryMask & (1u << (k + (e == Right ? 1 : side))))) {
        continue;
      }
      if (planet::sample(world, boundary(p.tile, k, e)).water < .5)
        s.links[e] |= 1u << k;
    }
  }
  return p;
}

void detail::labelLandmasses(const PlanningClimate &climate,
                             std::span<const RegionProfile> profiles,
                             std::span<LandSurvey> survey) {
  auto &grid = climate.snapshot->grid();
  std::vector<unsigned> parent(survey.size() * count);
  std::iota(parent.begin(), parent.end(), 0u);
  auto root = [&](unsigned a) {
    while (parent[a] != a) {
      parent[a] = parent[parent[a]];
      a = parent[a];
    }
    return a;
  };
  auto join = [&](unsigned a, unsigned b) {
    a = root(a);
    b = root(b);
    parent[std::max(a, b)] = std::min(a, b);
  };
  for (unsigned i = 0; i < survey.size(); ++i) {
    auto &s = survey[i];
    if (s.anchor >= count || (s.dry && !(s.dryMask & (1u << s.anchor))))
      throw std::invalid_argument("invalid land survey anchor");
    if (!s.dry)
      continue;
    for (unsigned k = 0; k < count; ++k) {
      if ((s.links[Right] >> k & 1u) && k % side + 1 < side)
        join(i * count + k, i * count + k + 1);
      if ((s.links[Top] >> k & 1u) && k + side < count)
        join(i * count + k, i * count + k + side);
    }
    for (unsigned e = 0; e < 4; ++e) {
      unsigned j = grid[i].adjacent[e];
      if (j <= i || !survey[j].dry)
        continue;
      // Adjacent faces may exchange x and y and reverse the edge direction.
      auto &adj = grid[j].adjacent;
      unsigned other = std::ranges::find(adj, i) - adj.begin();
      if (other == 4)
        throw std::logic_error("nonreciprocal survey edge");
      bool flip = boundary(grid[i].tile, outer(e, 0), e) !=
                  boundary(grid[j].tile, outer(other, 0), other);
      for (unsigned n = 0; n < side; ++n) {
        auto a = outer(e, n), b = outer(other, flip ? side - 1 - n : n);
        if ((s.links[e] >> a & 1u) && (survey[j].dryMask >> b & 1u))
          join(i * count + a, j * count + b);
      }
    }
  }
  // The smallest canonical probe is the component key, independent of worker
  // completion order. Areas are reduced in the same canonical order.
  std::vector<double> areas(parent.size());
  std::vector<Id> ids(parent.size());
  std::unordered_set<Id> seen;
  for (unsigned i = 0; i < survey.size(); ++i)
    for (unsigned k = 0; k < count; ++k)
      if (survey[i].dryMask >> k & 1u) {
        auto r = root(i * count + k);
        if (!ids[r]) {
          ids[r] = derive(profiles[i].id, 917, k);
          if (!ids[r] || !seen.insert(ids[r]).second)
            throw std::runtime_error("landmass ID collision");
        }
        areas[r] += area(grid[i].tile, k, climate.definition.radius);
      }
  for (unsigned i = 0; i < survey.size(); ++i) {
    auto &s = survey[i];
    s.components.clear();
    auto r = root(i * count + s.anchor);
    s.landmass = ids[r];
    s.massArea = areas[r];
    for (unsigned k = 0; k < count; ++k)
      if (s.dryMask >> k & 1u) {
        auto c = root(i * count + k);
        auto it = std::ranges::find(s.components, ids[c], &LandComponent::id);
        if (it == s.components.end())
          s.components.push_back({ids[c], 1u << k, areas[c]});
        else
          it->mask |= 1u << k;
      }
  }
}
} // namespace omg::city
