#include "engine/threading/task_system.hpp"

#include <algorithm>
#include <stdexcept>

namespace omg {
namespace {
thread_local const TaskSystem *workerPool{};
bool terminal(TaskState state) {
    return state == TaskState::completed || state == TaskState::failed || state == TaskState::cancelled;
}
} // namespace

TaskState Task::state() const {
    if (!owner_)
        throw std::logic_error("empty task handle");
    std::lock_guard lock(owner_->mutex);
    return result_->state;
}
std::chrono::nanoseconds Task::executionTime() const {
    if (!owner_)
        throw std::logic_error("empty task handle");
    std::lock_guard lock(owner_->mutex);
    return result_->duration;
}
void Task::get() const {
    if (!owner_)
        throw std::logic_error("empty task handle");
    std::unique_lock lock(owner_->mutex);
    if (workerPool && !terminal(result_->state))
        throw std::logic_error("worker cannot wait for unfinished task");
    owner_->completed.wait(lock, [&] { return terminal(result_->state); });
    if (result_->error)
        std::rethrow_exception(result_->error);
}

bool TaskSystem::onWorker() noexcept { return workerPool != nullptr; }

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
    if (workerPool == this)
        throw std::logic_error("shutdown requires an external owner");
    std::call_once(joined_, [&] {
        {
            std::lock_guard lock(owner_->mutex);
            stopping_ = true;
        }
        owner_->changed.notify_all();
        for (auto &worker : workers_)
            worker.join();
    });
}
Task TaskSystem::submit(std::function<void()> work, TaskPriority priority) {
    return submitAfter(std::span<const Task>{}, std::move(work), priority);
}
Task TaskSystem::submitAfter(const Task &dependency, std::function<void()> work, TaskPriority priority) {
    return submitAfter(std::span(&dependency, 1), std::move(work), priority);
}
Task TaskSystem::submitAfter(std::span<const Task> dependencies, std::function<void()> work,
                             TaskPriority priority) {
    if (!work)
        throw std::invalid_argument("empty task");
    auto &queue = queues_.at(static_cast<std::size_t>(priority));
    Task handle(owner_, std::make_shared<Task::Result>());
    Job job{handle.result_, {}, std::move(work)};
    job.dependencies.reserve(dependencies.size());
    for (const auto &dependency : dependencies) {
        if (dependency.owner_ != owner_)
            throw std::invalid_argument("foreign prerequisite");
        job.dependencies.push_back(dependency.result_);
    }
    {
        std::lock_guard lock(owner_->mutex);
        if (stopping_)
            throw std::logic_error("task system shutting down");
        queue.push_back(std::move(job));
        handle.result_->state = TaskState::queued;
    }
    owner_->changed.notify_one();
    return handle;
}
bool TaskSystem::cancel(const Task &task) {
    if (task.owner_ != owner_)
        throw std::invalid_argument("foreign task");
    std::list<Job> removed;
    {
        std::lock_guard lock(owner_->mutex);
        if (task.result_->state != TaskState::queued)
            return false;
        for (auto &queue : queues_) {
            const auto it = std::ranges::find(queue, task.result_, &Job::result);
            if (it != queue.end()) {
                auto error = std::make_exception_ptr(std::runtime_error("task cancelled"));
                removed.splice(removed.end(), queue, it);
                task.result_->state = TaskState::cancelled;
                task.result_->error = error;
                break;
            }
        }
    }
    owner_->changed.notify_all();
    owner_->completed.notify_all();
    return true;
}
bool TaskSystem::Job::ready() const {
    return std::ranges::all_of(dependencies, [](const auto &dep) { return terminal(dep->state); });
}
void TaskSystem::run() {
    workerPool = this;
    for (;;) {
        std::list<Job> selected;
        std::unique_lock lock(owner_->mutex);
        owner_->changed.wait(lock, [&] {
            bool idle = true;
            for (auto &queue : queues_) {
                idle &= queue.empty();
                auto it = std::ranges::find_if(queue, &Job::ready);
                if (it != queue.end()) {
                    selected.splice(selected.end(), queue, it);
                    return true;
                }
            }
            return stopping_ && idle;
        });
        if (selected.empty())
            return;
        auto &job = selected.front();
        auto result = job.result;
        std::exception_ptr error;
        auto state = TaskState::completed;
        for (auto &dep : job.dependencies) {
            if (dep->error) {
                error = dep->error;
                state = dep->state;
                break;
            }
        }
        result->state = TaskState::running;
        lock.unlock();
        std::chrono::nanoseconds duration{};
        if (!error) {
            auto start = std::chrono::steady_clock::now();
            try {
                job.action();
            } catch (...) {
                error = std::current_exception();
                state = TaskState::failed;
            }
            duration = std::chrono::steady_clock::now() - start;
        }
        selected.clear();
        lock.lock();
        result->state = state;
        result->duration = duration;
        result->error = error;
        lock.unlock();
        owner_->completed.notify_all();
        owner_->changed.notify_all();
    }
}
} // namespace omg
