#include "engine/threading/task_system.hpp"

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace omg {
TaskSystem::TaskSystem(unsigned workers) {
    if (workers == 0)
        throw std::invalid_argument("task system requires a worker");
    workers_.reserve(workers);
    try {
        for (unsigned i = 0; i < workers; ++i)
            workers_.emplace_back([this] { run(); });
    } catch (...) {
        shutdown();
        throw;
    }
}

TaskSystem::~TaskSystem() { shutdown(); }

void TaskSystem::shutdown() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_all();
    for (auto &worker : workers_)
        worker.join();
}

Task TaskSystem::submit(std::function<void()> work) { return enqueue({}, std::move(work)); }

Task TaskSystem::submitAfter(const Task &dependency, std::function<void()> work) {
    if (dependency.owner_ != owner_)
        throw std::invalid_argument("foreign prerequisite");
    return enqueue(dependency.done_, std::move(work));
}

bool TaskSystem::Job::ready() const {
    return !prerequisite.valid() ||
           prerequisite.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

Task TaskSystem::enqueue(std::shared_future<void> prerequisite, std::function<void()> work) {
    if (!work)
        throw std::invalid_argument("empty task");
    std::packaged_task<void()> action([prerequisite, work = std::move(work)] {
        if (prerequisite.valid())
            prerequisite.get();
        work();
    });
    Task handle(action.get_future().share(), owner_);
    {
        std::lock_guard lock(mutex_);
        if (stopping_)
            throw std::logic_error("task system shutting down");
        pending_.push_back({std::move(prerequisite), std::move(action)});
    }
    changed_.notify_one();
    return handle;
}

void TaskSystem::run() {
    for (;;) {
        std::unique_lock lock(mutex_);
        auto job = pending_.end();
        changed_.wait(lock, [&] {
            job = std::find_if(pending_.begin(), pending_.end(), [](const Job &j) { return j.ready(); });
            return job != pending_.end() || (stopping_ && pending_.empty());
        });
        if (job == pending_.end())
            return;
        auto action = std::move(job->work);
        pending_.erase(job);
        lock.unlock();
        action();
        // Synchronize the ready transition with workers entering the wait.
        lock.lock();
        lock.unlock();
        changed_.notify_all();
    }
}
} // namespace omg
