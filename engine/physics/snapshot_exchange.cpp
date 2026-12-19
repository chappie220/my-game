#include "engine/physics/snapshot_exchange.hpp"
#include <algorithm>
#include <cassert>
#include <stdexcept>
#include <utility>

namespace omg::physics::rigid {
SnapshotExchange::SnapshotExchange(std::size_t capacity, std::pmr::memory_resource &resource)
    : capacity_(capacity), pages_{Page(resource), Page(resource), Page(resource)} {
    if (!capacity)
        throw std::invalid_argument("empty snapshot capacity");
    for (auto &page : pages_)
        page.storage.reserve(capacity);
}

SnapshotExchange::~SnapshotExchange() {
    stop();
    drain();
}

SnapshotPublish SnapshotExchange::publish(Snapshot snapshot) {
    std::unique_lock lock(gate_);
    if (stopped_)
        return SnapshotPublish::stopped;
    if (snapshot.bodies.size() > capacity_)
        return SnapshotPublish::insufficientCapacity;
    auto it = std::ranges::find_if(pages_, [&](const Page &page) {
        return &page != latest_ && !page.readers;
    });
    if (it == pages_.end())
        return SnapshotPublish::busy;

    // Only the owner publishes and stops. Until publication, new leases
    // can reference only the previous page. Keep the copy outside the gate.
    lock.unlock();
    it->storage.assign(snapshot.bodies.begin(), snapshot.bodies.end());
    lock.lock();
    latest_ = &*it;
    return SnapshotPublish::published;
}

std::variant<SnapshotUnavailable, SnapshotExchange::Lease> SnapshotExchange::acquire() {
    std::lock_guard lock(gate_);
    if (stopped_)
        return SnapshotUnavailable::stopped;
    if (!latest_)
        return SnapshotUnavailable::unpublished;
    ++latest_->readers;
    return Lease(*this, *latest_);
}

void SnapshotExchange::stop() {
    std::lock_guard lock(gate_);
    stopped_ = true;
}

void SnapshotExchange::drain() {
    std::unique_lock lock(gate_);
    assert(stopped_);
    idle_.wait(lock, [&] {
        return std::ranges::all_of(pages_, [](const Page &page) { return page.readers == 0; });
    });
}

void SnapshotExchange::release(Page &page) {
    std::lock_guard lock(gate_);
    assert(page.readers);
    if (!--page.readers && stopped_)
        idle_.notify_all();
}

SnapshotExchange::Lease::Lease(Lease &&other) noexcept
    : owner_(std::exchange(other.owner_, nullptr)), page_(other.page_) {}

SnapshotExchange::Lease &SnapshotExchange::Lease::operator=(Lease &&other) noexcept {
    if (this != &other) {
        if (owner_)
            owner_->release(*page_);
        owner_ = std::exchange(other.owner_, nullptr);
        page_ = other.page_;
    }
    return *this;
}

SnapshotExchange::Lease::~Lease() {
    if (owner_)
        owner_->release(*page_);
}

Snapshot SnapshotExchange::Lease::snapshot() const & {
    assert(owner_);
    return {page_->storage};
}
} // namespace omg::physics::rigid
