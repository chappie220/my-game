#pragma once

#include "engine/physics/rigid_world.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <condition_variable>
#include <mutex>
#include <utility>
#include <variant>

namespace omg::physics::rigid {
enum class SnapshotPublish { published, busy, insufficientCapacity, stopped };
enum class SnapshotUnavailable { unpublished, stopped };

// Single simulation owner, multiple render readers. Pages can be reused
// only after the last reader leaves. Stop, drain and join clients before
// destruction. Borrowed references and spans are valid only under a lease.
template<class Storage> class SnapshotPages {
    struct Page {
        Storage storage;
        std::size_t readers{};
    };

  public:
    class Lease {
      public:
        Lease(const Lease &) = delete;
        Lease &operator=(const Lease &) = delete;
        Lease(Lease &&other) noexcept : owner_(std::exchange(other.owner_, nullptr)), page_(other.page_) {}
        Lease &operator=(Lease &&other) noexcept {
            if (this != &other) {
                if (owner_)
                    owner_->release(*page_);
                owner_ = std::exchange(other.owner_, nullptr);
                page_ = other.page_;
            }
            return *this;
        }
        ~Lease() {
            if (owner_)
                owner_->release(*page_);
        }
        [[nodiscard]] decltype(auto) snapshot() const & {
            assert(owner_);
            return page_->storage.read();
        }
        void snapshot() const && = delete;

      private:
        friend class SnapshotPages;
        Lease(SnapshotPages &owner, Page &page) : owner_(&owner), page_(&page) {}
        SnapshotPages *owner_;
        Page *page_;
    };

    [[nodiscard]] std::variant<SnapshotUnavailable, Lease> acquire() {
        std::lock_guard lock(gate_);
        if (stopped_)
            return SnapshotUnavailable::stopped;
        if (!latest_)
            return SnapshotUnavailable::unpublished;
        ++latest_->readers;
        return Lease(*this, *latest_);
    }
    void stop() {
        std::lock_guard lock(gate_);
        stopped_ = true;
    }
    void drain() {
        std::unique_lock lock(gate_);
        assert(stopped_);
        idle_.wait(lock, [&] {
            return !writing_ && std::ranges::all_of(pages_, [](const Page &p) { return p.readers == 0; });
        });
    }

  protected:
    template<class... Args> explicit SnapshotPages(Args &...args)
        : pages_{Page{Storage(args...)}, Page{Storage(args...)}, Page{Storage(args...)}} {}
    ~SnapshotPages() {
        stop();
        drain();
    }

    template<class T> SnapshotPublish store(const T &snapshot) {
        std::unique_lock lock(gate_);
        if (stopped_)
            return SnapshotPublish::stopped;
        assert(!writing_);
        if (!pages_.front().storage.fits(snapshot))
            return SnapshotPublish::insufficientCapacity;
        auto it = std::ranges::find_if(pages_, [&](const Page &p) { return &p != latest_ && !p.readers; });
        if (it == pages_.end())
            return SnapshotPublish::busy;

        // Only the reserved writer sees this page during the non-throwing copy.
        writing_ = true;
        lock.unlock();
        it->storage.copy(snapshot);
        lock.lock();
        writing_ = false;
        if (stopped_) {
            idle_.notify_all();
            return SnapshotPublish::stopped;
        }
        latest_ = &*it;
        return SnapshotPublish::published;
    }

  private:
    void release(Page &page) {
        std::lock_guard lock(gate_);
        assert(page.readers);
        if (!--page.readers && stopped_)
            idle_.notify_all();
    }
    std::array<Page, 3> pages_;
    std::mutex gate_;
    std::condition_variable idle_;
    Page *latest_{};
    bool stopped_{}, writing_{};
};

struct BodyPage {
    BodyPage(std::size_t, std::pmr::memory_resource &);
    bool fits(Snapshot s) const { return s.bodies.size() <= capacity; }
    void copy(Snapshot s) noexcept { storage.assign(s.bodies.begin(), s.bodies.end()); }
    Snapshot read() const { return {storage}; }
    std::size_t capacity;
    std::pmr::vector<State> storage;
};
class SnapshotExchange final : public SnapshotPages<BodyPage> {
  public:
    explicit SnapshotExchange(std::size_t capacity,
                              std::pmr::memory_resource &resource = *std::pmr::get_default_resource())
        : SnapshotPages(capacity, resource) {}
    [[nodiscard]] SnapshotPublish publish(Snapshot s) { return store(s); }
};
} // namespace omg::physics::rigid
