#include "engine/planet/coordinates.hpp"
#include "engine/settlement/global.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <format>
#include <iostream>

namespace omg::city {
namespace {
struct Result {
  std::string row;
  bool valid{};
};

Result survey(const GlobalPlan &plan, const Center &center) {
  Request request{};
  request.config = plan.local(center.id);
  request.layers = Streets | Neighborhoods | Lots | Buildings;
  request.deferPavement = true;
  auto s = generate(request);
  if (!s.site.chosen)
    throw std::runtime_error("no viable site");
  auto &site = s.site.candidates.at(*s.site.chosen);
  auto &profile = plan.regions.at(center.region);
  bool inside = planet::locate(site.up, plan.config.level) == profile.tile;
  double distance =
      planet::arcDistance(profile.up, site.up, request.config.world.radius);
  double area = 0, water = 0;
  for (auto &f : s.fields) {
    area += f.area;
    water += f.irrigation;
  }
  bool valid = inside && !s.graph.edges.empty() && !s.blocks.blocks.empty() &&
               !s.buildings.empty();
  return {
      std::format("{},{},{},{},{},{},{},{},{},{},{},{},{},{},{}", center.id,
                  center.region, center.population, s.site.candidates.size(),
                  distance, site.up.x, site.up.y, site.up.z,
                  s.graph.edges.size(), s.blocks.blocks.size(),
                  s.buildings.size(), s.fields.size(), area, water,
                  std::ranges::count(s.site.candidates, "no developable block",
                                     &Candidate::rejected)),
      valid};
}
} // namespace

// Keep the output in population order, with at most four active surveys.
// Per-job snapshots die on the worker. Only one CSV line survives.
int auditCenters(const GlobalPlan &plan) {
  std::vector<Result> results(plan.centers.size());
  TaskSystem pool(std::clamp(std::thread::hardware_concurrency(), 1u, 4u));
  std::vector<Task> tasks;
  for (size_t i = 0; i < results.size(); ++i)
    tasks.push_back(
        pool.submit([&, i] { results[i] = survey(plan, plan.centers[i]); }));
  std::cout
      << "center,region,population,candidates,offset_m,x,y,z,roads,"
         "blocks,buildings,fields,planted_m2,irrigation_L_day,block_retries\n";
  size_t failures = 0;
  for (size_t i = 0; i < tasks.size(); ++i) {
    try {
      tasks[i].get();
      std::cout << results[i].row << '\n';
      if (!results[i].valid)
        throw std::runtime_error("empty or misplaced settlement");
    } catch (const std::exception &e) {
      ++failures;
      std::cerr << "center=" << plan.centers[i].id << " error=" << e.what()
                << '\n';
    }
  }
  std::cerr << "surveyed=" << tasks.size() << " failures=" << failures << '\n';
  std::cout.flush();
  return (!std::cout || failures) ? 1 : 0;
}
} // namespace omg::city
