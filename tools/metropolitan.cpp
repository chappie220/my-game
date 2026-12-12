#include "engine/settlement/metro/detail.hpp"
#include "tools/metropolitan_export.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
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
