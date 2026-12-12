#include "engine/planet/coordinates.hpp"
#include "engine/settlement/metro/detail.hpp"
#include "tools/metropolitan_export.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <set>
#include <sys/resource.h>

namespace {
using namespace omg::city;
namespace m = omg::city::metro;
namespace fs = std::filesystem;

void usage(std::ostream &out) {
  out << "omg_metropolitan <study> [NEW_OR_EMPTY_DIRECTORY]\n"
         "  studies:";
  for (const auto &s : m::studies)
    out << ' ' << s.key;
  out << "\nomg_metropolitan global [--center ID] [--seed N] [--population N]\n"
         "  [--region-level 1..6] [--target KM2] [--development KM2]\n"
         "  [--jurisdiction KM2] [--extra-centers N] "
         "[NEW_OR_EMPTY_DIRECTORY]\n"
         "omg_metropolitan global --census [--seed N] [--population N]\n"
         "  [--region-level 1..6]  Write a CSV row for every place to stdout.\n"
         "  For either input, replace the atlas directory with:\n"
         "  --city-edits PATH [--parcel ID (--paint RRGGBB | --demolish)]\n"
         "  With no parcel, verify the journal without writing.\n";
}

struct Input {
  std::string_view scenario;
  GlobalConfig config;
  m::Options options;
  std::optional<Id> center;
  fs::path output, journal;
  std::optional<Id> parcel;
  std::optional<Edit> edit;
  bool census{};
  void apply(const m::Plan &plan) const {
    auto changes = readChanges(journal, plan.id);
    if (edit) {
      auto next = changes;
      next.parcels[*parcel] = *edit;
      // Validate all existing targets and the requested change before
      // opening the file for writing. appendChange rejects stale revisions.
      m::affectedBlocks(plan, next);
      appendChange(journal, changes, *parcel, *edit);
    } else {
      if (!fs::exists(journal))
        throw std::invalid_argument("no journal to verify");
      m::affectedBlocks(plan, changes);
    }
    std::cout << "metro_id=" << plan.id << " revision=" << plan.revision
              << " journal_revision=" << changes.revision
              << " edited_parcels=" << changes.parcels.size() << '\n';
  }

  m::Plan generate(const GlobalPlan &world) const {
    if (scenario != "global") {
      const auto &s = m::study(scenario);
      auto it = std::ranges::find(world.centers, s.region, &Center::region);
      if (it == world.centers.end())
        throw std::runtime_error("no regional center at metropolitan study");
      return m::plan(world, it->id, s.options);
    }
    if (center)
      return m::plan(world, *center, options);
    auto best = std::ranges::max_element(world.places, {}, [](const Place &p) {
      return std::pair{!p.parent, p.residents};
    });
    if (best == world.places.end())
      throw std::invalid_argument("no populated settlement in this world");
    return m::plan(world, best->id, options);
  }
};

Input parse(int argc, char **argv) {
  Input input{};
  input.scenario = argv[1];
  if (input.scenario != "global") {
    const auto &s = m::study(input.scenario);
    input.config = s.config();
    input.options = s.options;
  }
  std::set<std::string_view> seen;
  for (int i = 2; i < argc; ++i) {
    std::string_view arg(argv[i]);
    if (!arg.starts_with('-')) {
      if (arg.empty() || !input.output.empty())
        throw std::invalid_argument("expected one nonempty output path");
      input.output = argv[i];
      continue;
    }
    if (!seen.insert(arg).second)
      throw std::invalid_argument("duplicate option: " + std::string(arg));
    auto number = [&](auto &value) {
      if (++i == argc)
        throw std::invalid_argument("missing value for " + std::string(arg));
      std::string_view s(argv[i]);
      auto [end, error] = std::from_chars(s.begin(), s.end(), value);
      if (error != std::errc{} || end != s.end() || !std::isfinite(value))
        throw std::invalid_argument("invalid number for " + std::string(arg));
    };
    auto area = [&](double &value) {
      number(value);
      if (!(value > 0))
        throw std::invalid_argument("area must be positive");
    };
    if (arg == "--city-edits") {
      if (++i == argc || !*argv[i])
        throw std::invalid_argument("expected a settlement journal path");
      input.journal = argv[i];
    } else if (arg == "--parcel")
      number(input.parcel.emplace());
    else if (arg == "--demolish" || arg == "--paint") {
      if (input.edit)
        throw std::invalid_argument("choose one edit action");
      auto &edit = input.edit.emplace();
      edit.demolished = arg == "--demolish";
      if (!edit.demolished) {
        if (++i == argc)
          throw std::invalid_argument("expected RRGGBB");
        std::string_view rgb(argv[i]);
        auto [end, error] =
            std::from_chars(rgb.begin(), rgb.end(), edit.rgb, 16);
        if (rgb.size() != 6 || end != rgb.end() || error != std::errc{})
          throw std::invalid_argument("expected six hexadecimal digits");
      }
    } else if (input.scenario != "global")
      throw std::invalid_argument("fixed study cannot be overridden");
    else if (arg == "--census")
      input.census = true;
    else if (arg == "--seed")
      number(input.config.world.seed);
    else if (arg == "--center")
      number(input.center.emplace());
    else if (arg == "--population")
      number(input.config.population);
    else if (arg == "--region-level")
      number(input.config.level);
    else if (arg == "--target")
      area(input.options.target);
    else if (arg == "--development")
      area(input.options.development);
    else if (arg == "--jurisdiction")
      area(input.options.jurisdiction);
    else if (arg == "--extra-centers")
      number(input.options.extraCenters);
    else
      throw std::invalid_argument("unknown option: " + std::string(arg));
  }
  if (input.census &&
      (!input.output.empty() || std::ranges::any_of(seen, [](auto key) {
        return key != "--census" && key != "--seed" && key != "--population" &&
               key != "--region-level";
      })))
    throw std::invalid_argument("census accepts only global world options");
  if (input.parcel.has_value() != input.edit.has_value() ||
      (input.edit && input.journal.empty()) ||
      (!input.output.empty() && !input.journal.empty()))
    throw std::invalid_argument("journal edits need --city-edits PATH, "
                                "--parcel ID, one action and no atlas output");
  if (!input.output.empty() && fs::exists(input.output) &&
      (!fs::is_directory(input.output) || !fs::is_empty(input.output)))
    throw std::invalid_argument("atlas requires a new or empty directory");
  return input;
}

// Keep one immutable regional plan. Release each local survey before the
// next one, so a whole-world audit never requires whole-world geometry.
int census(const GlobalPlan &g) {
  if (g.places.empty())
    throw std::invalid_argument("no populated settlement in this world");
  constexpr std::array types{"Megacity",  "LargeCity", "MediumCity",
                             "SmallCity", "Town",      "SmallTown",
                             "Village",   "Hamlet",    "Farmstead"};
  auto &out = std::cout;
  constexpr std::string_view columns =
      "metro_id,revision,scale,initial_target_km2,target_km2,built_km2,"
      "main_km2,development_km2,jurisdiction_km2,farmland_km2,"
      "public_space_km2,buildings,resident_capacity,job_capacity,"
      "assigned_residents,assigned_jobs,road_components,main_components,"
      "unreachable_centers,disconnected_blocks,incomplete_frontages,tiles,"
      "cross_tile_edges,unreachable_fields,farm_track_km,farm_haul_p95_m,"
      "core_offset_m,planning_ms";
  out << "seed,region,place_id,parent_id,place_type,residents,jobs,status,"
      << columns << '\n'
      << std::setprecision(15);
  unsigned failed = 0;
  for (auto &site : g.places) {
    out << g.config.world.seed << ',' << site.region << ',' << site.id << ','
        << site.parent << ',' << types.at(unsigned(site.type)) << ','
        << site.residents << ',' << site.jobs << ',';
    try {
      auto p = m::plan(g, site.id);
      auto &a = p.continuity;
      auto &t = p.totals;
      bool connected = a.roadComponents == 1 && a.mainComponents == 1 &&
                       !a.unreachableCenters && !a.disconnectedBlocks &&
                       !a.incompleteFrontages && !a.unreachableFields;
      bool supplied = t.assigned.residents == site.residents &&
                      t.assigned.employment() == site.jobs;
      failed += !connected || !supplied;
      out << (!connected  ? "disconnected"
              : !supplied ? "shortfall"
                          : "ok")
          << ',' << p.id << ',' << p.revision << ',' << m::name(p.scale) << ','
          << p.initialTarget << ',' << p.budget.target << ',' << a.built / 1.e6
          << ',' << a.main / 1.e6 << ',' << a.development / 1.e6 << ','
          << a.jurisdiction / 1.e6 << ',' << a.farmland / 1.e6 << ','
          << a.publicSpace / 1.e6 << ',' << t.buildings << ','
          << t.capacity.residents << ',' << t.capacity.employment() << ','
          << t.assigned.residents << ',' << t.assigned.employment() << ','
          << a.roadComponents << ',' << a.mainComponents << ','
          << a.unreachableCenters << ',' << a.disconnectedBlocks << ','
          << a.incompleteFrontages << ',' << a.planetTiles << ','
          << a.crossTileEdges << ',' << a.unreachableFields << ','
          << a.farmTrackLength / 1000. << ',' << a.farmHaul.p95 << ','
          << omg::planet::arcDistance(site.up, p.up(p.cells[p.core].center),
                                      p.world.radius)
          << ',' << p.ms.total();
    } catch (const std::exception &e) {
      ++failed;
      std::cerr << "place " << site.id << ": " << e.what() << '\n';
      out << "failed" << std::string(1 + std::ranges::count(columns, ','), ',');
    }
    if (!(out << '\n'))
      return 1;
  }
  return !out.flush() ? 1 : failed ? 2 : 0;
}
} // namespace

int main(int argc, char **argv) {
  try {
    if (argc < 2 || (argc == 2 && std::string_view(argv[1]) == "--help")) {
      usage(argc < 2 ? std::cerr : std::cout);
      return argc < 2 ? 1 : 0;
    }
    auto input = parse(argc, argv);
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    auto world = planSettlements(input.config);
    if (input.census)
      return census(world);
    auto plan = input.generate(world);
    if (!input.journal.empty()) {
      input.apply(plan);
      return std::cout.flush() ? 0 : 1;
    }
    double ms =
        std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    rusage usageStats{};
    if (getrusage(RUSAGE_SELF, &usageStats))
      throw std::runtime_error("failed to read process memory statistics");
    m::Report report{input.scenario,       plan,          ms,
                     usageStats.ru_maxrss, input.options, {}};
    if (!input.output.empty()) {
      report.journey = m::externalRoute(world, plan);
      m::writeAtlas(input.output, report);
    }
    m::printSummary(std::cout, report);
    return std::cout.flush() ? 0 : 1;
  } catch (const std::exception &e) {
    std::cerr << "omg_metropolitan: " << e.what() << '\n';
    return 1;
  }
}
