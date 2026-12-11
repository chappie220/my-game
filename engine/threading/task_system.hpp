#pragma once

#include <condition_variable>
#include <functional>
#include <future>
#include <list>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace omg {
class TaskSystem;

class Task {
    friend class TaskSystem;
    Task(std::shared_future<void> done, std::shared_ptr<const int> owner)
        : done_(std::move(done)), owner_(std::move(owner)) {}
    std::shared_future<void> done_;
    std::shared_ptr<const int> owner_;

public:
    void get() const { done_.get(); }
};

class TaskSystem {
public:
    explicit TaskSystem(unsigned workers);
    ~TaskSystem();
    TaskSystem(const TaskSystem &) = delete;
    TaskSystem &operator=(const TaskSystem &) = delete;
    Task submit(std::function<void()> work);
    Task submitAfter(const Task &dependency, std::function<void()> work);

private:
    struct Job {
        std::shared_future<void> prerequisite;
        std::packaged_task<void()> work;
        bool ready() const;
    };
    Task enqueue(std::shared_future<void> prerequisite, std::function<void()> work);
    void run();
    void shutdown();

    std::shared_ptr<const int> owner_{std::make_shared<int>(0)};
    std::mutex mutex_;
    std::condition_variable changed_;
    std::list<Job> pending_;
    std::vector<std::thread> workers_;
    bool stopping_{};
};
} // namespace omg
