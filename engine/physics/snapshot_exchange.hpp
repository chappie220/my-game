#pragma once

#include "engine/physics/rigid_world.hpp"
#include <array>
#include <condition_variable>
#include <mutex>
#include <variant>

namespace omg::physics::rigid {
enum class SnapshotPublish { published, busy, insufficientCapacity, stopped };
enum class SnapshotUnavailable { unpublished, stopped };

// Single simulation owner, multiple render readers. Publish between steps.
// The owner stops admission, drains workers and leases, then joins clients
// before destruction. Borrowed snapshots are valid only under their lease.
class SnapshotExchange {
    struct Page {
        std::pmr::vector<State> storage;
        std::size_t readers{};
        explicit Page(std::pmr::memory_resource &r) : storage(&r) {}
    };

  public:
    class Lease {
      public:
        Lease(const Lease &) = delete;
        Lease &operator=(const Lease &) = delete;
        Lease(Lease &&) noexcept;
        Lease &operator=(Lease &&) noexcept;
        ~Lease();
        [[nodiscard]] Snapshot snapshot() const &;
        Snapshot snapshot() const && = delete;

      private:
        friend class SnapshotExchange;
        Lease(SnapshotExchange &owner, Page &page) : owner_(&owner), page_(&page) {}
        SnapshotExchange *owner_;
        Page *page_;
    };

    explicit SnapshotExchange(std::size_t capacity,
                              std::pmr::memory_resource & = *std::pmr::get_default_resource());
    ~SnapshotExchange();
    [[nodiscard]] SnapshotPublish publish(Snapshot);
    [[nodiscard]] std::variant<SnapshotUnavailable, Lease> acquire();
    void stop();
    void drain();

  private:
    void release(Page &);
    const std::size_t capacity_;
    std::array<Page, 3> pages_;
    std::mutex gate_;
    std::condition_variable idle_;
    Page *latest_{};
    bool stopped_{};
};
} // namespace omg::physics::rigid
