#include "engine/settlement/generation_queue.hpp"
#include <algorithm>
#include <atomic>
#include <numeric>
#include <stdexcept>

namespace omg::city {
GenerationQueue::GenerationQueue(std::span<RegionProgress> progress,
                                 const Scheduling &options)
    : progress_(progress), done_(progress.size()), order_(progress.size()),
      cancellation_(progress.size()), retryLimit_(options.retryLimit),
      workers_(options.workers) {
  if (retryLimit_ > 16 || !workers_ || workers_ > 32)
    throw std::invalid_argument("invalid regional scheduling budget");
  if (workers_ > 1 && !TaskSystem::onWorker())
    pool_ = std::make_unique<TaskSystem>(workers_);
  for (auto [index, token] : options.cancellation)
    cancellation_.at(index) = token;
  for (auto [index, priority] : options.priorities) {
    if (index >= progress.size())
      throw std::out_of_range("invalid priority region");
    progress[index].priority = priority;
  }
  std::iota(order_.begin(), order_.end(), 0u);
  std::ranges::stable_sort(order_, std::greater{},
                           [&](auto i) { return progress[i].priority; });
}
void GenerationQueue::resume(unsigned i, std::stop_token token) {
  cancellation_.at(i) = token;
  auto &r = progress_[i];
  if (r.state == Progress::Failed || r.state == Progress::Cancelled) {
    r.state = Progress::Waiting;
    r.error.clear();
    ++r.retries;
  }
}
void GenerationQueue::run(Stage stage, unsigned dependencies,
                          const Work &work) {
  std::atomic<unsigned> next{}, active{}, peak{};
  auto drain = [&] {
    for (;;) {
      auto pos = next.fetch_add(1, std::memory_order_relaxed);
      if (pos >= order_.size())
        break;
      unsigned i = order_[pos];
      auto &r = progress_[i];
      if ((done_[i] & dependency(stage)) || r.state == Progress::Failed ||
          r.state == Progress::Cancelled)
        continue;
      r.stage = stage;
      r.dependencies = dependencies;
      if ((done_[i] & dependencies) != dependencies) {
        r.state = Progress::Waiting;
        continue;
      }
      auto n = ++active;
      auto old = peak.load();
      while (old < n && !peak.compare_exchange_weak(old, n)) {
      }
      for (unsigned attempt = 0;; ++attempt) {
        if (cancellation_[i].stop_requested()) {
          r.state = Progress::Cancelled;
          break;
        }
        r.state = Progress::Running;
        ++r.attempts;
        try {
          work(i);
          done_[i] |= dependency(stage);
          r.state = Progress::Complete;
          r.error.clear();
          break;
        } catch (const std::exception &e) {
          r.error = e.what();
        } catch (...) {
          r.error = "unknown regional error";
        }
        if (attempt >= retryLimit_) {
          r.state = Progress::Failed;
          break;
        }
        ++r.retries;
      }
      --active;
    }
  };
  // Task::get forbids workers waiting even on a different pool. Decide
  // before submitting anything so no drain can outlive this stack frame.
  if (!pool_ || TaskSystem::onWorker()) {
    drain();
    peak_ = std::max(peak_, peak.load());
    return;
  }
  // All references remain live even if submission or another worker fails.
  std::vector<Task> tasks;
  tasks.reserve(workers_);
  std::exception_ptr failure;
  try {
    for (unsigned j = 0; j < workers_; ++j)
      tasks.push_back(pool_->submit(drain));
  } catch (...) {
    failure = std::current_exception();
  }
  for (auto &task : tasks)
    try {
      task.get();
    } catch (...) {
      failure = std::current_exception();
    }
  if (failure)
    std::rethrow_exception(failure);
  peak_ = std::max(peak_, peak.load());
}
} // namespace omg::city
