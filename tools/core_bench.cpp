#include "engine/memory/counting_resource.hpp"
#include "engine/resources/resource_manager.hpp"
#include "engine/scene/scene.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <latch>
#include <map>
#include <numeric>
#include <string>
#include <string_view>

namespace {
using namespace omg;
using Clock = std::chrono::steady_clock;
constexpr std::size_t entities = 4096;
constexpr std::size_t tasks = 256;
constexpr int warmup = 5;
constexpr int samples = 100;
constexpr int workers = 2;
using Duration = std::chrono::duration<double, std::nano>;

class Report {
public:
  explicit Report(const char *path) : csv_(path) {
    csv_.exceptions(std::ios::badbit | std::ios::failbit);
    csv_ << "metric,sample,operations,total_ns,ns_per_operation\n"
         << std::setprecision(12);
  }

  void record(std::string_view name, int sample, std::size_t count,
              Duration elapsed) {
    if (sample < 0)
      return;
    const double perOperation = elapsed.count() / count;
    csv_ << name << ',' << sample << ',' << count << ',' << elapsed.count()
         << ',' << perOperation << '\n';
    metrics_[std::string(name)].push_back(perOperation);
  }

  void finish() {
    csv_.close();
    std::cout << "metric,samples,mean_ns,p50_ns,p95_ns,p99_ns,max_ns\n"
              << std::fixed << std::setprecision(2);
    for (auto &[name, values] : metrics_) {
      std::sort(values.begin(), values.end());
      auto percentile = [&](double fraction) {
        return values[static_cast<std::size_t>(
                          std::ceil(values.size() * fraction)) -
                      1];
      };
      std::cout << name << ',' << values.size() << ','
                << std::accumulate(values.begin(), values.end(), 0.) /
                       values.size()
                << ',' << percentile(.5) << ',' << percentile(.95) << ','
                << percentile(.99) << ',' << values.back() << '\n';
    }
  }

private:
  std::ofstream csv_;
  std::map<std::string, std::vector<double>> metrics_;
};

void check(bool valid) {
  if (!valid)
    throw std::runtime_error("benchmark workload failed validation");
}

void measureEcs(Report &report, int sample) {
  Registry<Transform, Velocity> registry;
  std::vector<Entity> handles(entities);
  auto start = Clock::now();
  for (auto &handle : handles)
    handle = registry.create();
  report.record("entity_create", sample, entities, Clock::now() - start);

  for (std::size_t i = 0; i < entities; ++i) {
    registry.add<Transform>(handles[i]).position.x = static_cast<double>(i);
    if (i % 2 == 0)
      registry.add<Velocity>(handles[i]);
  }
  double sum = 0.;
  start = Clock::now();
  for (auto handle : handles)
    sum += registry.get<Transform>(handle)->position.x;
  report.record("component_get", sample, entities, Clock::now() - start);
  check(sum == entities * (entities - 1) / 2);
  sum = 0.;
  start = Clock::now();
  registry.each<Transform, Velocity>(
      [&](Entity, const Transform &t, const Velocity &) {
        sum += t.position.x;
      });
  report.record("ecs_query_per_slot", sample, entities, Clock::now() - start);
  check(sum == entities / 2 * (entities / 2 - 1));
}

void measureTransforms(Report &report) {
  Scene scene;
  Entity root = scene.create();
  std::vector<Entity> children;
  for (std::size_t i = 0; i < entities; ++i) {
    auto child = scene.create();
    scene.setParent(child, root);
    children.push_back(child);
  }
  for (int sample = -warmup; sample < samples; ++sample) {
    double sum = 0.;
    auto start = Clock::now();
    scene.transform(root).position.x += 1.;
    for (auto child : children)
      sum += scene.worldMatrix(child)[3].x;
    report.record("transform_propagate", sample, entities,
                  Clock::now() - start);
    check(sum == (sample + warmup + 1) * static_cast<double>(entities));
  }
}

void measureTasks(Report &report, TaskSystem &pool, int sample) {
  // Occupy both workers until every measured job is enqueued. The guard also
  // releases workers if submission throws while constructing this fixture.
  std::latch entered(workers);
  std::promise<void> startSignal;
  const auto ready = startSignal.get_future().share();
  struct Release {
    std::promise<void> &signal;
    bool signalled{};
    ~Release() {
      if (!signalled)
        signal.set_value();
    }
  };
  std::array<std::uint64_t, tasks> results{};
  std::vector<Task> jobs;
  jobs.reserve(tasks);
  // These stack captures outlive all submitted work, including on failure.
  try {
    Release release{startSignal};
    for (int i = 0; i < workers; ++i)
      pool.submit([&entered, ready] {
        entered.count_down();
        ready.wait();
      });
    entered.wait();

    const auto start = Clock::now();
    for (std::size_t i = 0; i < tasks; ++i) {
      jobs.push_back(pool.submit([i, &results] {
        std::uint64_t value = i + 1;
        for (int j = 0; j < 64; ++j) {
          value ^= value >> 12;
          value ^= value << 25;
          value ^= value >> 27;
        }
        results[i] = value;
      }));
    }
    auto submitted = Clock::now();
    startSignal.set_value();
    release.signalled = true;
    for (const auto &job : jobs)
      job.get();
    auto done = Clock::now();
    report.record("task_submit", sample, tasks, submitted - start);
    report.record("task_drain", sample, tasks, done - submitted);
    Duration bodyTime{};
    for (const auto &job : jobs)
      bodyTime += job.executionTime();
    report.record("task_body_wall", sample, tasks, bodyTime);
    check(std::ranges::all_of(results, [](auto v) { return v != 0; }));
  } catch (...) {
    pool.shutdown();
    throw;
  }
}

void measureMemory(Report &report, int sample) {
  CountingResource counted;
  std::array<void *, 64> blocks{};
  auto start = Clock::now();
  for (int batch = 0; batch < 64; ++batch) {
    for (auto &ptr : blocks)
      ptr = counted.allocate(128, 64);
    for (auto ptr : blocks)
      counted.deallocate(ptr, 128, 64);
  }
  report.record("allocate_free_pair", sample, 64 * blocks.size(),
                Clock::now() - start);
  check(counted.liveBytes() == 0 &&
        counted.allocations() == 64 * blocks.size());
}

void measureResources(Report &report, TaskSystem &pool) {
  ResourceManager manager(pool);
  std::vector<ResourceHandle<int>> handles;
  for (int i = 0; i < static_cast<int>(entities); ++i)
    handles.push_back(manager.request<int>(
        ResourceType::material, std::to_string(i), [i] { return i; }));
  for (auto handle : handles)
    manager.wait(handle);
  for (int sample = -warmup; sample < samples; ++sample) {
    int sum = 0;
    auto start = Clock::now();
    for (auto handle : handles)
      sum += *manager.get(handle);
    report.record("resource_lookup", sample, handles.size(),
                  Clock::now() - start);
    check(sum == entities * (entities - 1) / 2);
  }
}
} // namespace

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "usage: omg_core_bench raw-samples.csv\n";
    return 2;
  }
  try {
    Report report(argv[1]);
    omg::TaskSystem pool(workers);
    for (int sample = -warmup; sample < samples; ++sample) {
      measureEcs(report, sample);
      measureMemory(report, sample);
      measureTasks(report, pool, sample);
    }
    measureTransforms(report);
    measureResources(report, pool);
    report.finish();
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
