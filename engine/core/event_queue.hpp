#pragma once

#include <utility>
#include <vector>

namespace omg {
// Main-thread FIFO. Events posted by handlers belong to the next batch.
template <class Event> class EventQueue {
public:
    void push(Event event) { pending_.push_back(std::move(event)); }
    [[nodiscard]] bool empty() const noexcept { return pending_.empty(); }
    [[nodiscard]] std::vector<Event> drain() { return std::exchange(pending_, {}); }

private:
    std::vector<Event> pending_;
};
} // namespace omg
