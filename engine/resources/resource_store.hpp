#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

namespace omg {
template <class Tag> struct Handle {
    std::uint32_t slot{};
    std::uint32_t generation{};
    std::uint64_t owner{};
    bool operator==(const Handle &) const = default;
};

namespace detail {
template <class Tag> inline std::atomic<std::uint64_t> nextOwner{1};
template <class Tag> std::uint64_t claimOwner() {
    auto &counter = nextOwner<Tag>;
    auto id = counter.load(std::memory_order_relaxed);
    for (;;) {
        if (id == std::numeric_limits<std::uint64_t>::max())
            throw std::length_error("handle domains exhausted");
        if (counter.compare_exchange_weak(id, id + 1, std::memory_order_relaxed))
            return id;
    }
}
} // namespace detail

// Owner-thread storage. References survive insertion but expire on erasure.
template <class T, class Tag = T> class ResourceStore {
    static constexpr auto end = std::numeric_limits<std::uint32_t>::max();
    struct Slot {
        std::optional<T> value;
        std::uint32_t generation{1};
        std::uint32_t next{end};
    };

public:
    using Id = Handle<Tag>;
    ResourceStore() = default;
    ResourceStore(const ResourceStore &) = delete;
    ResourceStore &operator=(const ResourceStore &) = delete;

    template <class... Args> Id emplace(Args &&...args) {
        if (free_ != end) {
            auto index = free_;
            auto &slot = slots_[index];
            slot.value.emplace(std::forward<Args>(args)...);
            free_ = slot.next;
            return {index, slot.generation, owner_};
        }
        if (slots_.size() >= end)
            throw std::length_error("resource store full");
        slots_.emplace_back();
        try {
            slots_.back().value.emplace(std::forward<Args>(args)...);
        } catch (...) {
            slots_.pop_back();
            throw;
        }
        return {static_cast<std::uint32_t>(slots_.size() - 1), 1, owner_};
    }

    [[nodiscard]] const T *get(Id id) const {
        if (id.owner != owner_ || id.slot >= slots_.size())
            return nullptr;
        const auto &slot = slots_[id.slot];
        if (id.generation != slot.generation || !slot.value)
            return nullptr;
        return &*slot.value;
    }

    [[nodiscard]] T *get(Id id) { return const_cast<T *>(std::as_const(*this).get(id)); }

    bool erase(Id id) {
        if (!get(id))
            return false;
        auto &slot = slots_[id.slot];
        slot.value.reset();
        // Retire exhausted slots permanently to prevent stale-handle aliasing.
        if (slot.generation != end) {
            ++slot.generation;
            slot.next = free_;
            free_ = id.slot;
        }
        return true;
    }

    template <class F> void each(F &&visit) {
        for (std::uint32_t i = 0; i < slots_.size(); ++i) {
            auto &slot = slots_[i];
            if (slot.value)
                visit(Id{i, slot.generation, owner_}, *slot.value);
        }
    }

private:
    const std::uint64_t owner_{detail::claimOwner<Tag>()};
    std::deque<Slot> slots_;
    std::uint32_t free_{end};
};
} // namespace omg
