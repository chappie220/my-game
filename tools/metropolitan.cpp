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
         "[NEW_OR_EMPTY_DIRECTORY]\n";
}

struct Input {
  std::string_view scenario;
  GlobalConfig config;
  m::Options options;
  std::optional<Id> center;
  fs::path output;

  m::Plan generate() const {
    if (scenario != "global")
      return m::plan(m::study(scenario));
    auto world = planSettlements(config);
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
  if (input.scenario != "global")
    m::study(input.scenario);
  std::set<std::string_view> seen;
  for (int i = 2; i < argc; ++i) {
    std::string_view arg(argv[i]);
    if (!arg.starts_with('-')) {
      if (arg.empty() || !input.output.empty())
        throw std::invalid_argument("expected one nonempty output path");
      input.output = argv[i];
      continue;
    }
    if (input.scenario != "global")
      throw std::invalid_argument("fixed study cannot be overridden");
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
    if (arg == "--seed")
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
    auto plan = input.generate();
    double ms =
        std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    rusage usageStats{};
    if (getrusage(RUSAGE_SELF, &usageStats))
      throw std::runtime_error("failed to read process memory statistics");
    const m::Report report{input.scenario, plan, ms, usageStats.ru_maxrss};
    if (!input.output.empty())
      m::writeAtlas(input.output, report);
    m::printSummary(std::cout, report);
    return std::cout.flush() ? 0 : 1;
  } catch (const std::exception &e) {
    std::cerr << "omg_metropolitan: " << e.what() << '\n';
    return 1;
  }
}
