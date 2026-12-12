#include "engine/settlement/site.hpp"
#include "engine/environment/world.hpp"
#include "engine/planet/coordinates.hpp"
#include <algorithm>
#include <bit>
#include <numbers>
#include <numeric>
#include <queue>

namespace omg::city {
namespace {
using D = glm::dvec3;
double unit(double x) { return std::clamp(x, 0., 1.); }
struct Profile {
  double spacing, aspect, density;
};
constexpr Profile profiles[] = {{67, 1.08, 34}, {82, 1.48, 15}, {65, 1.25, 88},
                                {84, 1.25, 22}, {62, 1.1, 105}, {69, 1.5, 48},
                                {65, 1.45, 28}, {61, 1.15, 155}};
Ground ground(const planet::Surface &s, D up, double wet) {
  Ground g;
  g.height = s.height;
  g.water = s.water;
  g.slope = std::tan(std::acos(std::clamp(glm::dot(up, s.normal), .001, 1.)));
  g.soil = s.soil;
  g.rock = s.rock;
  g.vegetation = s.vegetation;
  g.flood = unit((6. - g.height) / 6. + .1 * wet);
  g.stability =
      unit(1. - .44 * s.sand - .65 * s.ice - 1.8 * g.slope - .18 * wet);
  g.groundwater = std::min(g.height, 8. - 5. * wet);
  g.color = s.color;
  return g;
}
Candidate assess(const Config &c, const env::World &world, D up, Point offset,
                 double reach) {
  Candidate a{};
  a.up = up;
  a.offset = offset;
  const auto s = planet::sample(c.world, up);
  const auto climate = world.local(up, s.height);
  const auto &cell = world.grid()[world.index(up)];
  const auto &plants = world.communities()[world.index(up)];
  auto &g = a.ground;
  g = ground(s, up, climate.wet);
  a.temperature = climate.temperature;
  a.precipitation = cell.precip;
  a.river = s.incision * (.4 + .6 * unit(std::log1p(cell.flow) / 10.));
  auto basis = planet::Tangent::at(up * c.world.radius);
  double usable = 0, access = 0, totalSlope = 0, laplace = 0, lowest = 1e9;
  for (int j = 0; j < 8; ++j) {
    const double angle = j * std::numbers::pi / 8;
    Point dir{std::cos(angle), std::sin(angle)};
    double cost = 0;
    for (int sign : {-1, 1}) {
      double prev = s.height;
      for (int k = 1; k <= 4; ++k) {
        D v = glm::normalize(basis.planet(D(dir * (sign * k * reach / 4), 0.)));
        auto p = ground(planet::sample(c.world, v), v, climate.wet);
        double grade = std::abs(p.height - prev) * 4 / reach;
        cost += grade + p.slope + 2 * p.water + p.flood;
        totalSlope += p.slope;
        if (p.slope < .115 && p.water < .5 && p.flood < .8)
          ++usable;
        if (k == 1)
          laplace += p.height - s.height;
        prev = p.height;
      }
    }
    // Prefer the regional approach only among terrain-surveyed axes.
    if (c.region && glm::length(c.region->corridor) > .5)
      cost += .85 * (1. - std::abs(glm::dot(dir, c.region->corridor)));
    if (cost < lowest) {
      a.corridor = dir;
      lowest = cost;
    }
    access += unit(1. - cost / 1.6);
  }
  g.curvature = laplace * 4 / (reach * reach);
  double water =
      unit(.4 * climate.wet + .35 * a.river + .1 * unit(cell.groundwater / 20) +
           .15 * unit(a.precipitation));
  double resources = unit(.45 * g.soil * cell.nutrients + .25 * g.vegetation +
                          .30 * (s.rock + s.gravel));
  if (c.kind == Kind::Farm)
    resources = unit(g.soil * cell.nutrients + water * .4);
  if (c.kind == Kind::Coastal)
    resources = unit(1. - g.height / 50.) * (1. - g.flood);
  if (c.kind == Kind::Industrial)
    resources = unit(.4 * water + .4 * access / 8. + .2 * g.stability);
  const auto &w = c.weights;
  a.terms = {w.terrain * usable / 64. * unit(1 - std::abs(g.curvature) * 20),
             w.foundation * g.stability,
             w.water * water,
             w.climate * unit(1 - std::abs(290. - a.temperature) / 40. -
                              g.height / 24000.),
             w.resources * resources,
             w.transport * access / 8.,
             -w.flood * g.flood,
             -w.slope * (totalSlope / 64. + g.slope) * 5.,
             -w.ecology * unit(plants.weights[9] +
                               .25 * g.vegetation * cell.vegetation + s.ice)};
  a.score = std::accumulate(a.terms.begin(), a.terms.end(), 0.);
  if (g.water >= .5)
    a.rejected = "water";
  else if (c.region && c.region->farmReserve &&
           glm::distance(up, *c.region->farmReserve) * c.world.radius < 2100.)
    a.rejected = "reserved agricultural survey";
  else if (g.flood >= .8)
    a.rejected = "inundation";
  else if (g.slope > .11 || usable < 48)
    a.rejected = "insufficient buildable terrain";
  else if (s.ice > .65 || plants.weights[9] > .9)
    a.rejected = "protected habitat";
  else if (g.stability < .3)
    a.rejected = "unstable ground";
  a.continuous = g.slope <= .045 && totalSlope / 64. <= .03 && usable >= 61;
  return a;
}
} // namespace
Config scenario(std::string_view name) {
  Config c;
  if (name == "bay") {
    c.anchor = {-0.952357153896, 0.271956000000, -0.138042694437};
    c.kind = Kind::Coastal;
  } else if (name == "plain")
    c.anchor = {.914309826442, .02, -.404521373072};
  else if (name == "valley") {
    c.anchor = {.548075840330, .030875, .835858605041};
    c.kind = Kind::Farm;
  } else if (name == "coast") {
    c.anchor = {.449527928404, .04215, -.892271269898};
    c.kind = Kind::Coastal;
  } else if (name == "hills") {
    c.anchor = {-.873073893077, .02019, .487169725175};
    c.kind = Kind::Town;
  } else if (name == "mountain") {
    c.anchor = {-.337263587375, .04988, .940087899205};
    c.kind = Kind::Mountain;
  } else if (name == "irregular") {
    c.anchor = {.595330402500, .020115, .803229169437};
    c.kind = Kind::Industrial;
  } else if (name == "flood") {
    c.anchor = {.749548742202, .042555, -.660579862725};
    c.kind = Kind::Farm;
  } else if (name == "cold")
    c.anchor = {-.124861628704, .780005, -.613189834923};
  else
    throw std::invalid_argument("unknown settlement terrain");
  return c;
}
Id Config::key() const {
  world.validate();
  if (generator != 2 || !configuration || environment != 1 || !rings ||
      rings > 4 || unsigned(kind) >= std::size(profiles))
    throw std::invalid_argument("unsupported settlement definition");
  planet::unitDirection(anchor);
  Id h = derive(world.seed, 1, settlement);
  // Planet 1 is implicit in the original regression worlds.
  if (world.id != 1)
    h = derive(h, 4, world.id);
  for (unsigned x : {world.generator, world.topology, generator, configuration,
                     environment, rings, unsigned(kind)})
    h = derive(h, 1, x);
  for (double x :
       {anchor.x, anchor.y, anchor.z, world.radius, weights.terrain,
        weights.foundation, weights.water, weights.climate, weights.resources,
        weights.transport, weights.flood, weights.slope, weights.ecology}) {
    if (!(std::abs(x) <= 1.e8))
      throw std::invalid_argument("invalid survey parameter");
    h = derive(h, 2, std::bit_cast<Id>(x));
  }
  if (region) {
    const auto &r = *region;
    if (!r.climate || r.climate->definition.key() != world.key() ||
        !(r.density > 0 && r.density <= 1000 && r.drainage >= 0 &&
          r.drainage <= 1.e5 && r.spacing >= 55 && r.spacing <= 85 &&
          r.aspect >= 1 && r.aspect <= 1.7 &&
          glm::length(r.corridor) <= 1.000001))
      throw std::invalid_argument("invalid regional survey");
    h = derive(h, 602, r.plan);
    h = derive(h, 607 + r.landscape, r.residents);
    if (r.alignment) {
      if (!r.landscape || r.alignment->nodes.empty() ||
          r.alignment->id != settlement)
        throw std::invalid_argument("invalid road section");
      h = derive(h, 610, r.alignment->id);
      for (auto &n : r.alignment->nodes)
        for (auto x : {n.position.x, n.position.y, n.position.z})
          h = derive(h, 611, std::bit_cast<Id>(x));
    }
    h = derive(h, 603, r.climate->level);
    for (auto v : {r.corridor.x, r.corridor.y, r.density, r.spacing, r.aspect,
                   r.drainage})
      h = derive(h, 604, std::bit_cast<Id>(v));
    auto fraction = [&](double x) {
      if (!(x >= 0 && x <= 1))
        throw std::invalid_argument("invalid regional weight");
      h = derive(h, 605, std::bit_cast<Id>(x));
    };
    const auto &z = r.zoning;
    h = derive(h, 606, z.parent);
    auto &d = z.demand;
    for (auto v : {d.urban, d.agriculture, d.industry, d.commerce, d.housing,
                   d.green, d.protection, z.industry, z.green, z.commerce,
                   z.civic, z.energy, z.water, z.accessibility})
      fraction(v);
    h = derive(h, 615, r.shorefront);
    auto &a = r.architecture;
    for (double v : {a.shade, a.coastal, a.insulation, a.balcony, a.courtyard})
      fraction(v);
    for (auto v :
         {a.timber, a.pitched, a.lightness, r.farming.share, r.farming.water})
      fraction(v);
    for (auto &distribution : {a.height, a.footprint}) {
      for (auto v : distribution)
        fraction(v);
      if (std::abs(
              std::accumulate(distribution.begin(), distribution.end(), 0.) -
              1.) > 1.e-10)
        throw std::invalid_argument("unnormalized architectural distribution");
    }
    if (!(r.farming.rain >= 0 && std::isfinite(r.farming.rain)))
      throw std::invalid_argument("invalid effective rainfall");
    h = derive(h, 614, std::bit_cast<Id>(r.farming.rain));
    if (!(r.farming.supply >= 0 && std::isfinite(r.farming.supply)))
      throw std::invalid_argument("invalid daily water supply");
    h = derive(h, 612 + r.farming.independent,
               std::bit_cast<Id>(r.farming.supply));
    for (auto v : r.farming.suitability)
      fraction(v);
    for (auto v : r.farming.crops)
      fraction(v);
  }
  return h;
}
Site selectSite(const Config &c, std::span<const SiteFailure> failures) {
  Site site;
  auto &l = site.layout;
  l.id = c.key();
  l.kind = c.kind;
  l.rings = c.rings;
  auto profile = profiles[unsigned(c.kind)];
  if (c.region) {
    const auto &r = *c.region;
    profile = {r.spacing, r.aspect, r.density};
    l.architecture = r.architecture;
  }
  l.spacing = profile.spacing;
  l.aspect = profile.aspect;
  auto climate = c.region ? c.region->climate
                          : std::make_shared<PlanningClimate>(c.world, 3);
  const auto &world = *climate->snapshot;
  auto home = world.index(c.anchor);
  auto basis =
      planet::Tangent::at(planet::unitDirection(c.anchor) * c.world.radius);
  double width = c.rings * l.spacing, length = width * l.aspect;
  // Trace outwards from the regional anchor, bracket the nearest high-water
  // line, then survey a dry headland just inland of it, within this same cell.
  Point focus{};
  if (c.region && c.region->shorefront) {
    double best = -1.e9;
    for (unsigned k = 0; k < 24; ++k) {
      double t = k * std::numbers::pi / 12;
      Point dir{std::cos(t), std::sin(t)};
      auto water = [&](double r) {
        auto up = glm::normalize(basis.planet(D(r * dir, 0.)));
        return world.index(up) == home &&
               planet::sample(c.world, up).water >= .5;
      };
      for (double r = 100; r < 32000.; r *= 1.35) {
        if (!water(r))
          continue;
        double lo = 0., hi = r;
        for (unsigned n = 0; n < 15; ++n) {
          double m = (lo + hi) * .5;
          (water(m) ? hi : lo) = m;
        }
        Point inland = dir * std::max(0., hi - 1.26 * width);
        auto up = glm::normalize(basis.planet(D(inland, 0.)));
        auto g = ground(planet::sample(c.world, up), up, 0.);
        double rank = std::min(12., g.height) - 35. * g.slope - hi / 8000.;
        if (rank > best) {
          focus = inland;
          best = rank;
        }
        break;
      }
    }
  }
  auto survey = [&](double step, double angle = 0.) {
    bool extended = !site.candidates.empty();
    for (int j = -2; j <= 2; ++j)
      for (int i = -2; i <= 2; ++i) {
        if (extended && !i && !j)
          continue;
        Point p =
            focus + step * Point(i * std::cos(angle) - j * std::sin(angle),
                                 j * std::cos(angle) + i * std::sin(angle));
        auto up = glm::normalize(basis.planet(D(p, 0.)));
        if (c.region && world.index(up) != home)
          continue;
        auto a = assess(c, world, up, p, length);
        for (auto &failure : failures)
          if (failure.candidate == site.candidates.size())
            a.rejected = failure.reason;
        auto rank = [&](const Candidate &value) {
          bool waterfront =
              c.region && c.region->shorefront && glm::length(focus) > 0.;
          double bonus =
              waterfront ? -2. * glm::length(value.offset - focus) / width
              : c.region ? -.9 * std::log1p(glm::length(value.offset) / 3500.)
                         : 0.;
          return std::pair{c.region && value.continuous && !waterfront &&
                               glm::length(value.offset) < 10000.,
                           value.score + bonus};
        };
        if (a.rejected.empty() &&
            (!site.chosen || rank(a) > rank(site.candidates[*site.chosen])))
          site.chosen = site.candidates.size();
        site.candidates.push_back(a);
      }
  };
  double step = std::max(88., width * .8);
  if (c.region && c.region->landscape) {
    Candidate a{};
    a.up = planet::unitDirection(c.anchor);
    a.corridor = {1., 0.};
    a.ground = ground(planet::sample(c.world, a.up), a.up, 0.);
    site.candidates.push_back(a);
    site.chosen = 0;
  } else
    survey(step);
  // A small coastal survey may lie entirely below the high-water line.
  // Include the next inland terraces once, retaining the same exclusions.
  if (!site.chosen && c.kind == Kind::Coastal && !c.region)
    survey(step * 2.25);
  // Search for buildable terraces farther from a coarse regional anchor.
  // Never transfer a center to a neighbouring (possibly protected) cell.
  if (c.region && !c.region->landscape) {
    // Try the best nearby terrace before chasing a flatter site across
    // the cell. Expand the catchment after each failed street survey.
    constexpr std::array radii{2.25, 5.,   12.,  28.,   64.,
                               150., 350., 800., 1800., 3600.};
    for (size_t i = 0; i < radii.size(); ++i) {
      if ((site.chosen && (site.candidates[*site.chosen].continuous ||
                           (c.region->shorefront && glm::length(focus) > 0.) ||
                           i >= 4 + (failures.size() + 2) / 3)) ||
          step * radii[i] > std::sqrt(world.grid()[home].area))
        break;
      // The first square lattice can miss narrow, oblique valleys.
      // Exhaust a second fan of nearby sites before leaving the catchment.
      if (i == 4) {
        for (unsigned j = 0; j < 6; ++j)
          survey(step * (2. + 3.75 * j), (.37 + .17 * j));
        if (site.chosen && failures.size() < 6)
          break;
      }
      survey(step * radii[i]);
    }
  }
  if (!site.chosen)
    return site;
  auto &best = site.candidates[*site.chosen];
  auto local = world.local(best.up, best.ground.height);
  site.wetness = local.wet;
  auto axes = planet::Tangent::at(best.up).axes;
  l.wind = Point(glm::transpose(axes) * local.wind);
  if (glm::length(l.wind) > .001)
    l.wind = glm::normalize(l.wind);
  else
    l.wind = {0, 1};
  l.axis = best.corridor;
  l.rainfall = c.region ? c.region->drainage : 4. + best.precipitation;
  l.population = unsigned(4 * length * width * profile.density / 10000.);
  Point cross{-l.axis.y, l.axis.x};
  auto point = [&](double x, double y) {
    return l.axis * x * length + cross * y * width;
  };
  double pad = .6 * l.spacing;
  for (Point sign : {Point{-1, -1}, Point{1, -1}, Point{1, 1}, Point{-1, 1}})
    l.boundary.push_back(
        point(sign.x * (1 + pad / length), sign.y * (1 + pad / width)));
  if (c.region) {
    l.population = unsigned(std::min<Id>(c.region->residents, l.population));
    if (c.region->landscape)
      return site;
  }
  auto district = [&](Zone z, Point p, double r) {
    l.districts.push_back({derive(l.id, 3, unsigned(z)), z, p, r * width});
  };
  if (c.region) {
    auto &z = c.region->zoning;
    auto &d = z.demand;
    district(Zone::Public, point(-.26, .44), .24 + .37 * d.green);
    district(Zone::Commercial, point(.32, .18), .23 + .34 * d.commerce);
    district(Zone::Residential, point(-.52, -.42), .4 + .32 * d.housing);
    district(Zone::Mixed, point(.48, -.47), .28 + .26 * d.urban);
    if (z.industry > 0)
      district(Zone::Industrial, point(.91, 0), .15 + z.industry);
    if (c.region->farming.share > 0)
      district(Zone::Agricultural, point(-.92, .7), .26 + .38 * d.agriculture);
    if (d.urban > .55 && l.rings >= 3)
      l.districts.push_back({derive(l.id, 5), Zone::Commercial,
                             point(-.52, .18),
                             (.16 + .21 * d.commerce) * width});
    return site;
  }
  district(Zone::Public, point(-.35, .35), .38);
  district(Zone::Commercial, point(.38, .31), .43);
  district(Zone::Residential, point(-.5, -.48), .58);
  district(c.kind == Kind::Farm ? Zone::Agricultural : Zone::Mixed,
           point(.5, -.5), .55);
  district(Zone::Industrial, point(.93, 0), .31);
  if (c.kind != Kind::Farm)
    district(Zone::Agricultural, point(-.92, .7), .4);
  return site;
}
Grid::Grid(const Config &c, const Site &s) {
  if (!s.chosen || c.key() != s.layout.id)
    throw std::invalid_argument("missing or stale site");
  auto basis =
      planet::Tangent::at(s.candidates.at(*s.chosen).up * c.world.radius);
  double radius = 0;
  for (auto p : s.layout.boundary)
    radius = std::max({radius, std::abs(p.x), std::abs(p.y)});
  if (!(radius > 0 && radius < 1000))
    throw std::invalid_argument("invalid survey extent");
  side_ = 2 * unsigned(std::ceil((radius + 24) / pitch)) + 1;
  cells_.resize(side_ * side_);
  std::vector<float> incision(cells_.size());
  using Entry = std::pair<double, unsigned>;
  std::priority_queue<Entry, std::vector<Entry>, std::greater<>> flood;
  std::vector<bool> visited(cells_.size());
  for (unsigned i = 0; i < cells_.size(); ++i) {
    D u = glm::normalize(basis.planet(D(point(i), 0.)));
    auto surface = planet::sample(c.world, u);
    cells_[i] = ground(surface, u, s.wetness);
    incision[i] = surface.incision;
    if (i % side_ == 0 || i % side_ == side_ - 1 || i < side_ ||
        i >= cells_.size() - side_) {
      flood.emplace(cells_[i].height, i);
      visited[i] = true;
    }
  }
  // Priority flood: every interior cell drains to an earlier, no higher spill
  // surface.
  std::vector<unsigned> parent(cells_.size(), ~0u), order,
      area(cells_.size(), 1);
  while (!flood.empty()) {
    auto [level, i] = flood.top();
    flood.pop();
    order.push_back(i);
    auto &g = cells_[i];
    g.flood = unit(g.flood + (level - g.height) * 2);
    for (unsigned j : {i - 1, i + 1, i - side_, i + side_}) {
      if (j >= cells_.size() || visited[j])
        continue;
      visited[j] = true;
      parent[j] = i;
      flood.emplace(std::max(level, cells_[j].height), j);
    }
  }
  for (auto it = order.rbegin(); it != order.rend(); ++it) {
    auto i = *it;
    if (parent[i] == ~0u)
      continue;
    area[parent[i]] += area[i];
    auto &g = cells_[i];
    g.curvature =
        (cells_[i - 1].height + cells_[i + 1].height +
         cells_[i - side_].height + cells_[i + side_].height - 4 * g.height) /
        (pitch * pitch);
    g.flood = unit(g.flood + .15 * unit(area[i] * pitch * pitch / 8000.));
    // Gate the coarse valley mask by the local contributing area. A
    // tributary's bank occupies neighbouring cells too, even on a flat bed.
    double channel =
        incision[i] * unit((area[i] * pitch * pitch - 8000.) / 16000.);
    if (channel > 0)
      for (unsigned j : {i, i - 1, i + 1, i - side_, i + side_})
        cells_[j].river = std::max(cells_[j].river, channel);
    g.groundwater *= 1. - g.flood;
  }
}
Ground Grid::operator()(Point p) const {
  if (!(std::abs(p.x) <= extent() && std::abs(p.y) <= extent()))
    throw std::out_of_range("outside local survey");
  Point t = (p + extent()) / pitch;
  unsigned x = std::min(unsigned(t.x), side_ - 2),
           y = std::min(unsigned(t.y), side_ - 2);
  t -= Point(x, y);
  unsigned i = y * side_ + x;
  auto &a = cells_[i], &b = cells_[i + (t.x >= t.y ? 1 : side_)],
       &c = cells_[i + side_ + 1];
  double u = 1 - std::max(t.x, t.y), v = std::abs(t.x - t.y),
         w = std::min(t.x, t.y);
  auto f = [&](double Ground::*m) {
    return u * (a.*m) + v * (b.*m) + w * (c.*m);
  };
  return {f(&Ground::height),
          f(&Ground::slope),
          f(&Ground::curvature),
          f(&Ground::flood),
          f(&Ground::water),
          f(&Ground::stability),
          f(&Ground::soil),
          f(&Ground::vegetation),
          f(&Ground::groundwater),
          f(&Ground::rock),
          float(u) * a.color + float(v) * b.color + float(w) * c.color,
          f(&Ground::river)};
}
} // namespace omg::city
