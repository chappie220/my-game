#include "engine/settlement/metro/farming.hpp"
#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <numeric>
#include <stdexcept>

namespace omg::city::metro {
Band band(Scale scale) {
  constexpr std::array bounds{Band{.04, 4.},    Band{5., 30.},
                              Band{30., 50.},   Band{50., 200.},
                              Band{200., 600.}, Band{600., 1500.}};
  return bounds.at(unsigned(scale));
}
std::string_view name(Scale v) {
  constexpr std::array n{"Village",    "Town",      "SmallCity",
                         "MediumCity", "LargeCity", "Metropolis"};
  return n.at(unsigned(v));
}
std::string_view name(GroundType v) {
  constexpr std::array n{"Land",    "Ocean",    "River",
                         "Wetland", "Mountain", "Preserve"};
  return n.at(unsigned(v));
}
std::string_view name(Pattern v) {
  constexpr std::array n{"Outside", "Natural",        "Farmland",
                         "Urban",   "Satellite",      "Village",
                         "Farm",    "IndustrialPark", "LogisticsHub"};
  return n.at(unsigned(v));
}
std::string_view name(Function v) {
  constexpr std::array n{
      "Core",       "Historic",   "HighDensity", "MediumDensity", "LowDensity",
      "Commercial", "Industry",   "Logistics",   "Education",     "Health",
      "Government", "Waterfront", "Ecology",     "Transit",       "Satellite",
      "Village",    "Agriculture"};
  return n.at(unsigned(v));
}
std::string_view name(StreetClass v) {
  constexpr std::array n{"MetropolitanExpressway",
                         "UrbanExpressway",
                         "Primary",
                         "Secondary",
                         "Collector",
                         "Local",
                         "Residential",
                         "Ramp"};
  return n.at(unsigned(v));
}
std::string_view name(Space v) {
  constexpr std::array n{"None",
                         "CentralPark",
                         "DistrictPark",
                         "CommunityPark",
                         "NeighborhoodGreen",
                         "WaterfrontPark",
                         "GreenCorridor",
                         "Plaza",
                         "Sports"};
  return n.at(unsigned(v));
}
std::string_view name(Sector v) {
  constexpr std::array n{"Commercial", "Industrial", "PublicService",
                         "Transport", "Agriculture"};
  return n.at(unsigned(v));
}
GlobalConfig Study::config() const {
  GlobalConfig c;
  c.world.seed = seed;
  c.identities.emplace(region, identity);
  c.population = worldPopulation;
  if (catchment)
    c.regionalPopulation.emplace(region, catchment);
  return c;
}
const Study &study(std::string_view key) {
  auto it = std::ranges::find(studies, key, &Study::key);
  if (it == studies.end())
    throw std::invalid_argument("unknown metropolitan study");
  return *it;
}
Id Capacity::employment() const {
  return std::accumulate(jobs.begin(), jobs.end(), Id{});
}
Capacity &Capacity::operator+=(const Capacity &b) {
  residents += b.residents;
  for (unsigned i = 0; i < jobs.size(); ++i)
    jobs[i] += b.jobs[i];
  return *this;
}
Totals &Totals::operator+=(const Totals &b) {
  capacity += b.capacity;
  assigned += b.assigned;
  buildings += b.buildings;
  footprint += b.footprint;
  floors += b.floors;
  publicSpace += b.publicSpace;
  services += b.services;
  return *this;
}
double Times::total() const {
  return survey + growth + districts + roads + parcels + buildings + analysis;
}

double Plan::area(const Quad &q) const {
  return world.radius * world.radius *
         sphericalArea({up(q[0]), up(q[1]), up(q[2]), up(q[3])});
}
unsigned Plan::neighbor(unsigned i, unsigned edge) const {
  if (i >= cells.size() || !side || edge >= 4)
    throw std::out_of_range("invalid neighborhood address");
  switch (edge) {
  case 0:
    return i >= side ? i - side : none;
  case 1:
    return i % side + 1 < side ? i + 1 : none;
  case 2:
    return i + side < cells.size() ? i + side : none;
  default:
    return i % side ? i - 1 : none;
  }
}
unsigned Plan::nearest(Point p) const {
  if (cells.empty() || !std::isfinite(p.x) || !std::isfinite(p.y))
    throw std::invalid_argument("invalid metropolitan query");
  auto it = std::ranges::min_element(cells, {}, [&](auto &c) {
    auto d = c.center - p;
    return glm::dot(d, d);
  });
  return unsigned(it - cells.begin());
}
Quad Plan::outline(const Block &b) const {
  Quad q;
  for (unsigned j = 0; j < 4; ++j)
    q[j] = nodes.at(b.nodes[j]).point;
  return q;
}
std::span<const Block> Plan::blocksOf(unsigned i) const {
  auto &c = cells.at(i);
  return std::span(blocks).subspan(c.firstBlock, c.blockCount);
}

namespace {
// The place owns parcel journals across plan changes. Streamed pages and
// spatial indices, on the other hand, must match the resolved layout and
// facade preferences, even when a survey was refined at the same budget.
// Fold explicit values only. Never hash object padding or stage timings.
Id revision(const Plan &p) {
  Id hash = derive(p.id, 953, p.source);
  auto add = [&](auto... words) {
    ((hash = (hash ^ Id(words)) * 1099511628211ULL), ...);
  };
  auto real = [&](auto... values) {
    add(std::bit_cast<Id>(double(values))...);
  };
  // A surveyed parcel is relative to this tangent frame and to the edge
  // of the actual right of way. Both affect journals and resident pages.
  add(parcelCornerDomain, parcelUnitsPerMetre, parcelPrefixBits);
  real(p.frame.origin.x, p.frame.origin.y, p.frame.origin.z);
  real(p.initialTarget, p.budget.target, p.budget.development,
       p.budget.jurisdiction, p.pitch, p.housingScale, p.workplaceScale);
  if (p.infill)
    real(p.infill);
  add(p.budget.extraCenters, p.core, p.side, p.place.residents, p.place.jobs);
  auto &land = p.budget.rural;
  add(land.basis, land.year);
  real(land.cropland, land.garden, land.woodland, land.paddyShare,
       land.teaShare);
  for (auto &c : p.centers) {
    add(c.id, c.role, c.cell, c.district, c.secondary);
    real(c.influence);
  }
  for (auto &c : p.cells) {
    add(c.id, c.terrain, c.pattern, c.rural, c.preferredPairs, c.development,
        c.waterfront, c.frozenSoil, c.district, c.farmService, c.farmParent,
        c.throughRoad, c.totals.assigned.residents);
    for (auto jobs : c.totals.assigned.jobs)
      add(jobs);
    real(c.center.x, c.center.y, c.elevation, c.slope, c.soil, c.incision,
         c.position, c.relief, c.vegetation, c.canopy, c.density, c.access,
         c.transit);
    for (unsigned i = 0; i < 4; ++i)
      real(c.corners[i].x, c.corners[i].y, c.heights[i]);
  }
  for (auto &f : p.fabric) {
    auto &a = f.architecture;
    real(a.pitched, a.timber, a.lightness, a.shade, a.coastal, a.insulation,
         a.balcony, a.courtyard, f.core, f.historic, f.retail, f.high, f.low,
         f.fringe, f.skyline, f.waterfront, f.civic, f.hub, f.freight,
         f.heightFactor);
    for (unsigned i = 0; i < a.height.size(); ++i)
      real(a.height[i], a.footprint[i]);
  }
  for (auto &n : p.nodes) {
    add(n.id, n.cell, n.elevated);
    real(n.point.x, n.point.y, n.elevation);
  }
  for (auto &s : p.streets) {
    add(s.id, s.a, s.b, s.cell, s.kind, s.crossing, s.transit, s.railReserve,
        s.freight, s.farmTrack);
    real(s.width);
  }
  for (auto &b : p.blocks) {
    add(b.id, b.cell, b.use, b.space, b.axis, b.lots[0], b.lots[1],
        b.buildings);
    real(b.density, b.meanHeight, b.coverage);
    for (auto &r : b.rows)
      real(r.meanHeight, r.peakHeight, r.footprint, r.width, r.setback,
           r.facade.x, r.facade.y, r.facade.z);
    for (unsigned i = 0; i < 4; ++i) {
      add(b.nodes[i], b.frontage[i], b.otherFrontage[i]);
      real(b.halfWidth[i]);
    }
  }
  return derive(p.id, 954, hash);
}

void resolve(Plan &p, const LandUse &land) {
  auto &o = p.budget;
  for (double value : {o.target, o.development, o.jurisdiction})
    if (!(value >= 0. && std::isfinite(value)))
      throw std::invalid_argument("invalid metropolitan area");
  if (o.generator != version || o.extraCenters > 32)
    throw std::invalid_argument("unsupported metropolitan options");
  auto &reference = o.rural;
  for (double share : {reference.paddyShare, reference.teaShare})
    if (!(share >= 0. && share <= 1.))
      throw std::invalid_argument("invalid crop share");
  for (double area : {reference.cropland, reference.garden, reference.woodland})
    if (!(std::isfinite(area) && area >= 0. && area <= 12000.))
      throw std::invalid_argument("invalid rural area");
  if (reference.basis < RuralBasis::Model ||
      reference.basis > RuralBasis::ProtectionAndOrchards ||
      (reference.basis != RuralBasis::Model) != (reference.year != 0) ||
      (!reference.year &&
       (reference.cropland || reference.garden || reference.woodland ||
        reference.paddyShare || reference.teaShare)))
    throw std::invalid_argument("invalid rural reference");
  auto &s = p.place;
  auto &d = p.policy.demand;
  // A jobs-rich regional hub needs more non-residential floor space, but can
  // share infrastructure with a denser residential market.
  double people = double(s.residents);
  double effective = people + .55 * double(s.jobs);
  double compactness = .78 + .21 * d.urban + .15 * d.commerce +
                       .12 * p.region.features.accessibility;
  double pressure = effective / (100. * p.region.density * compactness);
  double available =
      (land.urban + (s.type >= SettlementType::Town ? land.rural : 0.)) * 1.e-6;
  if (!(available > 0.) || !s.residents || !(p.region.density > 0.))
    throw std::invalid_argument("no regional urban demand or land");
  bool small = s.type >= SettlementType::Town;
  bool specified = o.target > 0.;
  if (!specified) {
    if (s.type >= SettlementType::Village)
      pressure = people / 1800.;
    else if (small)
      pressure = people / 1850.;
    else if (s.type == SettlementType::SmallCity)
      pressure = people / 3200.;
    o.target = std::min(pressure, available);
  } else if (o.target > std::max(available, .04) || o.target > effective / 400.)
    throw std::invalid_argument("target exceeds regional land or market");
  p.scale =
      small ? (s.type >= SettlementType::Village ? Scale::Village : Scale::Town)
      : o.target >= 600. ? Scale::Metropolis
      : o.target >= 200. ? Scale::LargeCity
      : o.target >= 50.  ? Scale::MediumCity
      : o.target >= 30.  ? Scale::SmallCity
                         : Scale::Town;
  auto [low, high] = band(p.scale);
  if (specified && (o.target < low || o.target > high))
    throw std::invalid_argument("unsupported metropolitan scale");
  // The scale bands are design targets. A constrained site cannot borrow
  // land from a separate account just to reach the floor of a band.
  o.target = std::min(available, std::clamp(o.target, low, high));
  if (!o.development)
    o.development = o.target * (1.24 + .24 * d.urban);
  if (!o.jurisdiction)
    o.jurisdiction =
        std::max(o.target * (4.7 + 1.8 * d.agriculture), o.development * 2.5);
  if (o.development < o.target || o.jurisdiction < o.development ||
      o.jurisdiction > 12000. || o.development > 4500.)
    throw std::invalid_argument("invalid jurisdiction or development limit");
  // A farmstead fits a single group of houses and working sheds. A
  // village uses finer blocks shared by a larger number of households.
  p.pitch = s.type == SettlementType::Farmstead ? 216.
            : p.scale == Scale::Village         ? 168.
            : p.scale <= Scale::SmallCity
                ? 324.
                : 480. + 62. * (p.policy.blockSize[2] - p.policy.blockSize[0]);
}
} // namespace

Plan plan(const GlobalPlan &g, Id place, Options options) {
  auto it = std::ranges::find(g.places, place, &Place::id);
  if (it == g.places.end())
    throw std::invalid_argument("unknown metropolitan place");
  auto r = it->region;
  Plan brief;
  brief.source = g.id;
  brief.world = g.config.world;
  brief.world.validate();
  brief.frame =
      planet::Tangent::at(planet::unitDirection(it->up) * brief.world.radius);
  brief.place = *it;
  brief.policy = g.policies.at(r);
  brief.profile = brief.policy.levels.back().id;
  brief.agriculture = g.agriculture.at(r);
  brief.region = g.regions.at(r);
  brief.farmBudget = farmAllocation(g, *it);
  for (auto &other : g.places)
    if (other.id != it->id && other.region == r)
      brief.reserves.push_back(other);
  brief.budget = options;
  resolve(brief, g.land.at(r));
  brief.initialTarget = brief.budget.target;
  brief.id = identity(place, brief.profile);
  using Clock = std::chrono::steady_clock;
  auto mark = Clock::now();
  auto lap = [&] {
    auto now = Clock::now();
    auto elapsed =
        std::chrono::duration<double, std::milli>(now - mark).count();
    mark = now;
    return elapsed;
  };
  auto local = g.local(place);
  // Each attempt starts from a pristine planning brief. A failed fit may
  // already own blocks and routes, so no partial network can enter a retry.
  Times elapsed;
  for (unsigned attempt = 0;; ++attempt) {
    const bool canExpand = !options.jurisdiction && attempt < 7 &&
                           brief.budget.jurisdiction <= 6000.;
    Plan p = brief;
    bool surveyed = false;
    try {
      auto bridges = survey(p, local.region->corridor);
      elapsed.survey += lap();
      surveyed = true;
      grow(p, g, options, std::move(bridges));
      elapsed.growth += lap();
    } catch (const LandShortfall &) {
      // An explicit jurisdiction is never changed to force a fit.
      if (!canExpand)
        throw;
      (surveyed ? elapsed.growth : elapsed.survey) += lap();
      brief.budget.jurisdiction *= 2.;
      continue;
    }
    divide(p);
    transition(p, g);
    elapsed.districts += lap();
    connect(p);
    elapsed.roads += lap();
    program(p);
    lap();
    elapsed.parcels += p.ms.parcels;
    elapsed.buildings += p.ms.buildings;
    if (!options.target && p.scale == Scale::Town &&
        p.budget.target < p.initialTarget &&
        (p.totals.capacity.residents < p.place.residents ||
         p.totals.capacity.employment() < p.place.jobs)) {
      if (!canExpand)
        throw LandShortfall(
            "insufficient housing or employment on town terrace");
      brief.budget.jurisdiction *= 2.;
      continue;
    }
    p.ms = elapsed;
    p.continuity = analyze(p);
    p.revision = revision(p);
    p.ms.analysis = lap();
    return p;
  }
}
Plan plan(const Study &s) {
  auto g = planSettlements(s.config());
  auto it = std::ranges::find(g.centers, s.region, &city::Center::region);
  if (it == g.centers.end())
    throw std::runtime_error("no regional center at metropolitan study");
  return plan(g, it->id, s.options);
}
} // namespace omg::city::metro
