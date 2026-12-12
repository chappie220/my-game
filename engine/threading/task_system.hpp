#pragma once

#include <array>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <future>
#include <list>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

namespace omg {
enum class TaskState { created, queued, running, completed, failed, cancelled };
enum class TaskPriority { high, normal, low };

class Task {
    friend class TaskSystem;
    struct Domain {
        std::mutex mutex;
        std::condition_variable changed;
        std::condition_variable completed;
    };
    struct Result {
        TaskState state{TaskState::created};
        std::exception_ptr error;
        std::chrono::nanoseconds duration{};
    };
    Task(std::shared_ptr<Domain> owner, std::shared_ptr<Result> result)
        : owner_(std::move(owner)), result_(std::move(result)) {}
    std::shared_ptr<Domain> owner_;
    std::shared_ptr<Result> result_;

  public:
    void get() const;
    [[nodiscard]] TaskState state() const;
    [[nodiscard]] std::chrono::nanoseconds executionTime() const;
};

class TaskSystem {
  public:
    // Nested callers must execute inline instead of waiting on task handles.
    [[nodiscard]] static bool onWorker() noexcept;
    explicit TaskSystem(unsigned workers);
    ~TaskSystem();
    TaskSystem(const TaskSystem &) = delete;
    TaskSystem &operator=(const TaskSystem &) = delete;
    Task submit(std::function<void()> work, TaskPriority priority = TaskPriority::normal);
    Task submitAfter(const Task &dependency, std::function<void()> work,
                     TaskPriority priority = TaskPriority::normal);
    Task submitAfter(std::span<const Task> dependencies, std::function<void()> work,
                     TaskPriority priority = TaskPriority::normal);
    // Only queued work can be cancelled. Running actions finish normally.
    bool cancel(const Task &task);
    void shutdown();

  private:
    struct Job {
        std::shared_ptr<Task::Result> result;
        std::vector<std::shared_ptr<Task::Result>> dependencies;
        std::function<void()> action;
        bool ready() const;
    };
    void run();

    std::shared_ptr<Task::Domain> owner_{std::make_shared<Task::Domain>()};
    std::array<std::list<Job>, 3> queues_;
    std::vector<std::thread> workers_;
    std::once_flag joined_;
    bool stopping_{};
};
} // namespace omg
