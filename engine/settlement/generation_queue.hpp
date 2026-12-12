#pragma once
#include "engine/settlement/progress.hpp"
#include "engine/threading/task_system.hpp"
#include <map>
#include <stop_token>

namespace omg::city {
// Scheduling knobs never participate in the world ID. Stop requests are
// observed at item boundaries. Work writes only its own uncommitted slot.
struct Scheduling {
  unsigned workers{4}, retryLimit{1};
  std::map<unsigned, int> priorities;
  std::map<unsigned, std::stop_token> cancellation;
};
constexpr unsigned dependency(Stage stage) { return 1u << unsigned(stage); }

// One owner advances global barriers. Workers take independent regions in
// priority order, and never wait on the pool or publish to the scene.
class GenerationQueue {
public:
  GenerationQueue(std::span<RegionProgress>, const Scheduling &);
  using Work = std::function<void(unsigned)>;
  void run(Stage, unsigned dependencies, const Work &);
  // Explicitly re-enable an unsuccessful region before repeating a barrier.
  void resume(unsigned index, std::stop_token = {});
  size_t size() const { return progress_.size(); }
  unsigned peakActive() const { return peak_; }

private:
  std::span<RegionProgress> progress_;
  std::vector<unsigned> done_, order_;
  std::vector<std::stop_token> cancellation_;
  unsigned retryLimit_, workers_, peak_{};
  std::unique_ptr<TaskSystem> pool_;
};
} // namespace omg::city
