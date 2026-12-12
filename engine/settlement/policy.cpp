#include "engine/settlement/policy.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace omg::city {
namespace {
struct Prior {
  std::string_view label;
  Identity parent;
  Preferences intent;
};
using enum Identity;
// Relative policy levers, used only when explicitly requested. No geographic
// coordinates, census measurements, or prebuilt parcels are encoded here.
constexpr std::array<Prior, 13> priors{{
    {"Auto", Auto, {.50, .50, .50, .50, .50, .50, .50}},
    {"Guangxi", Auto, {.36, .90, .40, .34, .46, .75, .76}},
    {"Nanning", Guangxi, {.79, .67, .49, .83, .73, .72, .52}},
    {"Liuzhou", Guangxi, {.65, .57, .95, .58, .58, .56, .50}},
    {"Guilin", Guangxi, {.41, .74, .23, .58, .43, .89, .96}},
    {"Guangdong", Auto, {.81, .48, .78, .81, .77, .57, .47}},
    {"Delta", Guangdong, {.95, .38, .87, .94, .89, .57, .40}},
    {"Guangzhou", Guangdong, {.96, .38, .68, .99, .84, .65, .44}},
    {"Shenzhen", Guangdong, {.99, .24, .78, .98, .96, .61, .42}},
    {"Foshan", Guangdong, {.78, .42, .99, .67, .67, .51, .42}},
    {"Zhuhai", Guangdong, {.75, .51, .58, .82, .78, .82, .61}},
    {"Xiangzhou", Zhuhai, {.89, .28, .37, .94, .91, .94, .72}},
    {"North", Guangdong, {.23, .82, .28, .32, .34, .83, .95}},
}};
const Prior &prior(Identity id) { return priors.at(unsigned(id)); }

Preferences mix(Preferences a, Preferences b, double t) {
  for (auto member :
       {&Preferences::urban, &Preferences::agriculture, &Preferences::industry,
        &Preferences::commerce, &Preferences::housing, &Preferences::green,
        &Preferences::protection})
    a.*member = std::lerp(a.*member, b.*member, t);
  return a;
}

double unit(double x) { return std::clamp(x, 0., 1.); }
std::array<double, 3> distribution(double low, double mid, double high) {
  double sum = low + mid + high;
  return {low / sum, mid / sum, high / sum};
}

void lineage(Policy &out, const RegionProfile &p) {
  // Named priors are a scenario override. In automatic worlds the same
  // ancestor tile has the same identity regardless of child evaluation order.
  Identity county = out.identity == Xiangzhou ? Xiangzhou : Auto;
  Identity city = county == Auto ? out.identity : prior(county).parent;
  Identity province = prior(city).parent;
  if (province == Auto) {
    province = city;
    city = Auto;
  }
  std::array names{province, city, county, Auto};
  p.tile.validate();
  auto parent = Id{};
  Preferences inherited{};
  for (unsigned i = 0; i < names.size(); ++i) {
    auto &l = out.levels[i];
    l.identity = names[i];
    auto shift = std::min(p.tile.level, 3u - i);
    l.tile = {p.tile.face, p.tile.level - shift, p.tile.x >> shift,
              p.tile.y >> shift};
    const auto &t = l.tile;
    auto address = derive(
        derive(derive(p.worldKey, out.version, i), t.face, t.level), t.x, t.y);
    l.id = derive(address, unsigned(l.identity), parent);
    l.parent = parent;
    parent = l.id;
    l.boundary = {planet::direction(t, 0, 0),
                  planet::direction(t, planet::cells, 0),
                  planet::direction(t, planet::cells, planet::cells),
                  planet::direction(t, 0, planet::cells)};
    l.weight = i == 0 ? 1. : l.identity == Auto ? 0. : .72;
    l.demand = mix(inherited, prior(l.identity).intent, l.weight);
    inherited = l.demand;
  }
}

void builtForm(Policy &out, const RegionProfile &p) {
  auto &a = out.architecture = p.architecture;
  const auto &d = out.demand;
  const auto &f = p.features;
  const double dense = unit(.5 * d.urban + .3 * d.commerce + .2 * d.housing);
  const double ridge = unit(.5 * p.geography[1] + .5 * unit(f.slope / .11));
  const double yard = d.industry * (1. - ridge);
  const double shade =
      unit(p.climate[2] * .5 + f.humidity * .25 + d.green * .25);
  a.shade = unit(shade + .32 * unit((f.temperature - 286.) / 12.));
  a.coastal = unit(f.coast * 1.2 + .15 * unit(glm::length(f.wind) / 10.) +
                   .25 * p.geography[3]);
  a.insulation = unit(.7 * p.climate[0] + .6 * f.seasonality +
                      .35 * unit((278. - f.temperature) / 15.));
  a.balcony = unit(.18 + .42 * d.housing + .25 * a.shade - .42 * a.insulation -
                   .18 * ridge);
  a.courtyard =
      unit(.15 + .36 * d.green + .7 * p.culture[2] + .12 * (1. - dense));
  a.pitched = unit(.72 * a.pitched + .16 * shade + .12 * (1. - dense));
  a.timber = unit(.75 * a.timber + .25 * f.vegetation * (1. - d.industry));
  a.lightness = unit(.8 * a.lightness + .2 * shade);
  a.height = distribution(a.height[0] + .55 * (1. - dense) + .3 * ridge,
                          a.height[1] + .32 * d.housing,
                          a.height[2] + .83 * dense * dense * (1. - ridge));
  a.footprint = distribution(a.footprint[0] + .4 * ridge + .25 * d.commerce,
                             a.footprint[1] + .3 * d.housing,
                             a.footprint[2] + .64 * yard);
  out.blockSize =
      distribution(.22 + .43 * d.commerce + .55 * ridge, .4 + .4 * d.housing,
                   .19 + .66 * yard + .35 * d.agriculture);
  out.density = distribution(.15 + ridge + 1. - dense, .32 + d.housing,
                             dense * (1. - ridge));
}
void finish(Policy &out, const RegionProfile &p) {
  const auto &f = p.features;
  // Transport potential from the same terrain evidence as site scoring.
  const double access = unit(p.terms[4] / .14);
  const double dry = (1. - f.flood) * (1. - f.protection);
  const double viability = unit(p.suitability * 1.45);
  const double food = std::sqrt(unit(p.agriculture));
  const double energy = .5 * f.resources + .5 * access;
  const double services = .5 * access + .5 * viability;
  const double habitat =
      unit(.45 * f.vegetation + .30 * f.river + .25 * f.coast);
  Preferences local{services,
                    food,
                    energy,
                    .68 * access + .32 * p.morphology[0],
                    viability,
                    habitat,
                    std::max(f.protection, habitat)};
  auto &zone = out.levels.back();
  zone.weight = out.identity == Auto ? .8 : .42;
  auto d = mix(out.levels[2].demand, local, zone.weight);
  d.urban *= viability;
  d.agriculture *= food;
  d.industry *= dry * std::sqrt(unit(f.water * energy)) * unit(2. * access);
  d.commerce *= services;
  d.housing *= viability;
  d.green *= .5 + .5 * viability;
  d.protection = std::max(f.protection, d.protection);
  if (!p.excluded.empty())
    d = {0, 0, 0, 0, 0, 0, 1};
  out.demand = zone.demand = d;
  // Two days of weather constrain confidence. Vetoes on sampled water or
  // permanent ice have more direct evidence than economic forecasts.
  out.confidence = f.cover == Cover::Ocean || f.cover == Cover::Ice
                       ? .90
                       : .35 + .20 * std::ranges::max(p.geography) +
                             .15 * std::ranges::max(p.climate) +
                             .10 * std::abs(2. * f.flood - 1.);
  builtForm(out, p);
}
} // namespace

std::string_view name(Identity id) { return prior(id).label; }

Policy policy(const RegionProfile &p, Identity identity) {
  Policy out;
  out.identity = identity;
  lineage(out, p);
  finish(out, p);
  return out;
}

std::vector<Policy> policies(std::span<const RegionProfile> regions,
                             const std::map<unsigned, Identity> &overrides) {
  if (!overrides.empty() && overrides.rbegin()->first >= regions.size())
    throw std::out_of_range("invalid administrative override index");
  std::vector<Policy> out;
  out.reserve(regions.size());
  for (unsigned i = 0; i < regions.size(); ++i) {
    const auto it = overrides.find(i);
    out.push_back(
        policy(regions[i], it == overrides.end() ? Auto : it->second));
  }
  // First pass: reduce autonomous leaf evidence in canonical order. A
  // different streaming or input order cannot change floating-point sums.
  std::vector<unsigned> order(out.size());
  std::iota(order.begin(), order.end(), 0u);
  std::ranges::sort(order, {}, [&](unsigned i) { return regions[i].tile; });
  struct Mean {
    Preferences value;
    double area{};
  };
  std::map<Id, Mean> totals;
  for (unsigned i : order) {
    const auto &a = out[i];
    if (a.identity != Auto)
      continue;
    const double area = regions[i].features.area;
    if (!(area > 0. && std::isfinite(area)))
      throw std::invalid_argument("invalid planning area");
    for (unsigned k = 0; k < 3; ++k) {
      auto &sum = totals[a.levels[k].id];
      sum.area += area;
      sum.value = mix(sum.value, a.demand, area / sum.area);
    }
  }
  // Second pass: each child keeps the same aggregate as its siblings, then
  // applies site constraints once to the inherited preferences.
  for (unsigned i : order) {
    auto &a = out[i];
    if (a.identity != Auto)
      continue;
    Preferences parent{};
    for (unsigned k = 0; k < 3; ++k) {
      auto &l = a.levels[k];
      l.weight = std::array{1., .55, .65}[k];
      parent = l.demand = mix(parent, totals.at(l.id).value, l.weight);
    }
    finish(a, regions[i]);
  }
  return out;
}
} // namespace omg::city
