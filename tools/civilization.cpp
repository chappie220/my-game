#include "tools/civilization.hpp"
#include "engine/settlement/access.hpp"
#include "engine/planet/macro_cli.hpp"
#include "engine/settlement/global.hpp"
#include "engine/settlement/replay.hpp"
#include "engine/settlement/scenarios.hpp"
#include "engine/settlement/traversal.hpp"
#include "tools/inspector.hpp"
#include "tools/world_atlas.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <iostream>
#include <set>
#include <sys/resource.h>

namespace {
using namespace omg::city;
constexpr const char *tiers[] = {"Village",    "Town",      "SmallCity",
                                 "MediumCity", "LargeCity", "Megacity"};

void regions(const GlobalPlan &plan) {
  std::cout
      << "index,id,version,tile,latitude_rad,longitude_rad,elevation_m,slope,"
         "curvature,geology,"
         "temperature_K,rain_mm_day,humidity,seasonality,receiver,flow_m3_s,"
         "river,water,soil,"
         "moisture,nutrients,vegetation,cover,resources,protection,flood,coast,"
         "area_m2,"
         "terrain_term,water_term,climate_term,resources_term,access_term,"
         "ecology_term,"
         "excluded,suitability,capacity,agriculture,density_per_ha,"
         "cold,temperate,hot,arid,plain,highland,valley,coastal,"
         "pasture,rainfed,irrigated,marginal,farming,trade,industry,sparse,"
         "compact,linear,dispersed,terraced,timber,masonry,courtyard,raised,"
         "trunk,arterial,collector,local,wheat,rice,maize,barley,"
         "low,mid,high,small,medium,large,pitched,lightness,water_L_per_day_"
         "per_person,"
         "power_W_per_person,drainage_mm_h,urban_m2,rural_m2,farmland_m2,"
         "transport_m2,"
         "reserve_m2,center,tier,population,bedrock,sediment,sand,glacial,"
         "manufacturing,logistics,processing,constrained,vegetated,wet,dry,"
         "protected,"
         "identity,confidence,source_year,policy_version,province,prefecture,"
         "county,functional_zone\n";
  std::vector<const Center *> byRegion(plan.regions.size());
  for (auto &c : plan.centers)
    byRegion[c.region] = &c;
  for (unsigned i = 0; i < plan.regions.size(); ++i) {
    auto &r = plan.regions[i];
    auto &f = r.features;
    auto &a = r.architecture;
    auto &l = plan.land[i];
    auto values = [](const auto &...v) { ((std::cout << ',' << v), ...); };
    auto array = [&](auto &group) {
      for (auto x : group)
        values(x);
    };
    std::cout << i;
    values(r.id, r.version, r.tile.key(), f.latitude, f.longitude, f.elevation,
           f.slope, f.curvature, unsigned(f.geology), f.temperature,
           f.precipitation, f.humidity, f.seasonality, f.receiver, f.flow,
           f.river, f.water, unsigned(f.soil), f.moisture, f.nutrients,
           f.vegetation, unsigned(f.cover), f.resources, f.protection, f.flood,
           f.coast, f.area);
    array(r.terms);
    values(r.excluded, r.suitability, r.capacity, r.agriculture, r.density);
    for (auto *blend : {&r.climate, &r.geography, &r.agroEcology, &r.settlement,
                        &r.morphology, &r.culture, &r.roads, &r.crops})
      array(*blend);
    array(a.height);
    array(a.footprint);
    values(a.pitched, a.lightness, r.waterPerCapita, r.powerPerCapita,
           r.drainage, l.urban, l.rural, l.farmland, l.transport, l.reserve);
    if (auto *c = byRegion[i])
      values(c->id, tiers[unsigned(c->tier)], c->population);
    else
      values("", "", 0);
    array(r.geological);
    array(r.industrial);
    array(r.ecological);
    auto &policy = plan.policies[i];
    values(name(policy.identity), policy.confidence, policy.year,
           policy.version);
    for (auto &level : policy.levels)
      values(level.id);
    std::cout << '\n';
  }
}
void corridors(const GlobalPlan &plan) {
  std::cout << "id,region_a,region_b,road,meters,cost,bridge\n";
  constexpr const char *roads[] = {"highway", "arterial", "collector",
                                   "local",   "service",  "path"};
  for (auto &e : plan.transport.corridors)
    std::cout << e.id << ',' << plan.regions[e.a].id << ','
              << plan.regions[e.b].id << ',' << roads[unsigned(e.road)] << ','
              << e.meters << ',' << e.cost << ',' << e.bridge << '\n';
}
void summary(const GlobalPlan &plan, double ms) {
  std::array<unsigned, std::size(tiers)> counts{};
  for (auto &c : plan.centers)
    ++counts[unsigned(c.tier)];
  unsigned seams = 0, bridges = 0;
  double km = 0, crops = 0;
  for (auto &l : plan.land)
    crops += l.farmland * 1e-6;
  for (auto &e : plan.transport.corridors) {
    seams += plan.regions[e.a].tile.face != plan.regions[e.b].tile.face;
    bridges += e.bridge;
    km += e.meters * .001;
  }
  unsigned samples = 0, dry = 0, recovered = 0, completed = 0, failed = 0,
           active = 0, cancelled = 0;
  std::set<Id> masses, occupied;
  for (auto &r : plan.survey) {
    samples += r.samples;
    dry += r.dry > 0;
    recovered += r.recovered;
    for (auto &c : r.components)
      masses.insert(c.id);
  }
  for (auto &p : plan.centers)
    occupied.insert(plan.survey[p.region].landmass);
  for (auto &r : plan.progress) {
    completed += r.state == Progress::Complete;
    active += r.state == Progress::Running;
    failed += r.state == Progress::Failed;
    cancelled += r.state == Progress::Cancelled;
  }
  auto &m = plan.ms;
  std::cout << "samples=" << samples << " dry_regions=" << dry
            << " recovered=" << recovered << " landmasses=" << masses.size()
            << " inhabited_landmasses=" << occupied.size()
            << " places=" << plan.places.size() << " active=" << active
            << " peak_active=" << plan.peakActive << " completed=" << completed
            << " failed=" << failed << " cancelled=" << cancelled << '\n'
            << "climate_ms=" << m.climate << " scan_ms=" << m.scan
            << " classification_ms=" << m.classification
            << " candidate_ms=" << m.candidates
            << " population_ms=" << m.population
            << " placement_ms=" << m.placement << " road_ms=" << m.routing
            << " agriculture_ms=" << m.agronomy << " land_ms=" << m.land
            << '\n';
  rusage usage{};
  getrusage(RUSAGE_SELF, &usage);
  std::cout << "plan=" << plan.id << " seed=" << plan.config.world.seed
            << " level=" << plan.config.level
            << " regions=" << plan.regions.size()
            << " centers=" << plan.centers.size()
            << " residents=" << plan.config.population - plan.unallocated
            << " unallocated=" << plan.unallocated << '\n';
  for (unsigned i = 0; i < counts.size(); ++i)
    std::cout << tiers[i] << '=' << counts[i] << ' ';
  if (!plan.centers.empty())
    std::cout << "largest_id=" << plan.centers.front().id
              << " largest_population=" << plan.centers.front().population;
  std::cout << "\ncorridors=" << plan.transport.corridors.size()
            << " components=" << plan.transport.components
            << " expanded=" << plan.transport.expanded
            << " cross_face=" << seams << " bridge_candidates=" << bridges
            << " length_km=" << km << " farmland_km2=" << crops << '\n'
            << "planning_ms=" << ms << " peak_rss_KiB=" << usage.ru_maxrss
            << '\n';
}
} // namespace

int main(int argc, char **argv) {
  try {
    if (argc == 4 && std::string_view(argv[1]) == "study") {
      studyReport(study(argv[2]), argv[3]);
      return 0;
    }
    GlobalConfig config;
    omg::planet::MacroRequest macro;
    Scheduling scheduling;
    std::stop_source deferred;
    deferred.request_stop();
    std::filesystem::path recipe, save, atlas;
    bool customized = false, fixed = false;
    std::string_view mode = "summary";
    for (int i = 1; i < argc; ++i) {
      std::string_view arg(argv[i]);
      auto parse = [&](auto &value) {
        if (fixed)
          throw std::invalid_argument("study selects the whole plan");
        customized = true;
        if (++i == argc)
          throw std::invalid_argument("missing option value");
        std::string_view s(argv[i]);
        auto [end, err] = std::from_chars(s.begin(), s.end(), value);
        if (err != std::errc{} || end != s.end())
          throw std::invalid_argument("invalid numeric option");
      };
      if (arg == "atlas") {
        if (++i == argc || !argv[i][0])
          throw std::invalid_argument("missing atlas directory");
        atlas = argv[i];
      } else if (arg == "--save" || arg == "--replay" || arg == "--study") {
        if (++i == argc || !argv[i][0])
          throw std::invalid_argument("missing plan argument");
        if (arg == "--study") {
          if (customized)
            throw std::invalid_argument("study selects the whole plan");
          config = study(argv[i]).config();
          fixed = true;
          customized = true;
        } else
          (arg == "--save" ? save : recipe) = argv[i];
      } else if (arg == "--planet-ai" || arg == "--ai-effort") {
        if (++i==argc) throw std::invalid_argument("missing planetary inference option value");
        if (arg=="--planet-ai") {
          if (macro.enabled) throw std::invalid_argument("duplicate --planet-ai");
          macro.enabled=omg::planet::parsePlanetAi(argv[i]);
        } else {
          if (macro.effort) throw std::invalid_argument("duplicate --ai-effort");
          macro.effort=omg::planet::parsePlanetTier(argv[i]);
        }
      } else if (arg == "--seed")
        parse(config.world.seed);
      else if (arg == "--region-level")
        parse(config.level);
      else if (arg == "--population")
        parse(config.population);
      else if (arg == "--defer-region") {
        unsigned index{};
        parse(index);
        scheduling.cancellation[index] = deferred.get_token();
      } else if (arg == "audit" || arg == "regions" || arg == "corridors" ||
                 arg == "inspect" || arg == "roads" || arg == "map" ||
                 arg == "summary")
        mode = arg;
      else
        throw std::invalid_argument(
            "usage: omg_civilization study KEY DIRECTORY or omg_civilization "
            "[summary|regions|corridors|map|atlas "
            "DIRECTORY|audit|inspect|roads] "
            "[--seed "
            "N] "
            "[--region-level 1..6] [--population N] [--study KEY|--replay "
            "FILE] [--save FILE] [--defer-region INDEX] [--planet-ai on|off] "
            "[--ai-effort low|medium|high|very_high|ultra]");
    }
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    if (!recipe.empty() && customized)
      throw std::invalid_argument("a saved plan cannot be overridden");
    if (!scheduling.cancellation.empty() && !save.empty())
      throw std::invalid_argument("cannot save an incomplete plan");
    if (fixed && macro) throw std::invalid_argument("study selects the whole plan");
    if (recipe.empty()) config.world.macro=macro.options();
    auto plan =
        recipe.empty() ? planSettlements(config, scheduling) : replay(recipe,macro.expected());
    if (!recipe.empty()) macro.requireCompatible(plan.config.world.macro);
    if (plan.config.world.macro.tier || macro)
      omg::planet::reportMacro(std::cerr,plan.config.world);
    if (!save.empty())
      saveRecipe(save, plan);
    auto ms =
        std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    if (!atlas.empty())
      worldAtlas(plan, atlas);
    std::cout.precision(17);
    if (mode == "inspect" || mode == "roads") {
      auto sections = refineTransport(plan, 64);
      if (mode == "inspect")
        inspect(std::cout, plan);
      else {
        std::cout << "corridor,region,alignment,structure,class,kind,meters,"
                     "grade,clearance,cover,span,spans,exits,fans,drains,cost,"
                     "surface_cost\n";
        for (auto &s : sections)
          for (auto &x : s.path.structures)
            std::cout << s.corridor << ',' << s.region << ',' << s.path.id
                      << ',' << x.id << ',' << int(s.path.road) << ','
                      << int(x.kind) << ',' << x.meters << ',' << x.grade << ','
                      << x.clearance << ',' << x.cover << ',' << x.span << ','
                      << x.spans << ',' << x.exits.size() << ',' << x.fans
                      << ',' << x.drains << ',' << s.path.cost << ','
                      << s.path.surfaceCost << '\n';
      }
    } else if (mode == "audit")
      return auditCenters(plan);
    else if (mode == "regions")
      regions(plan);
    else if (mode == "map")
      writeMap(std::cout, plan);
    else if (mode == "corridors")
      corridors(plan);
    else
      summary(plan, ms);
    std::cout.flush();
    return std::cout ? 0 : 1;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
