#pragma once

#include <atomic>
#include <memory_resource>
#include <stdexcept>

namespace omg {
// Allocation follows std::pmr; the upstream resource must outlive this adapter.
// With a thread-safe upstream it can service concurrent allocations.
class CountingResource final : public std::pmr::memory_resource {
public:
    explicit CountingResource(std::pmr::memory_resource *upstream = std::pmr::new_delete_resource())
        : upstream_(upstream) {
        if (!upstream_)
            throw std::invalid_argument("missing upstream resource");
    }
    std::size_t liveBytes() const { return live_.load(std::memory_order_relaxed); }
    std::size_t peakBytes() const { return peak_.load(std::memory_order_relaxed); }
    std::size_t allocations() const { return count_.load(std::memory_order_relaxed); }

private:
    void *do_allocate(std::size_t bytes, std::size_t alignment) override {
        void *result = upstream_->allocate(bytes, alignment);
        const auto live = live_.fetch_add(bytes, std::memory_order_relaxed) + bytes;
        auto peak = peak_.load(std::memory_order_relaxed);
        while (peak < live && !peak_.compare_exchange_weak(peak, live, std::memory_order_relaxed)) {
        }
        count_.fetch_add(1, std::memory_order_relaxed);
        return result;
    }
    void do_deallocate(void *pointer, std::size_t bytes, std::size_t alignment) override {
        live_.fetch_sub(bytes, std::memory_order_relaxed);
        upstream_->deallocate(pointer, bytes, alignment);
    }
    bool do_is_equal(const std::pmr::memory_resource &other) const noexcept override {
        return this == &other;
    }
    std::pmr::memory_resource *upstream_;
    std::atomic_size_t live_{}, peak_{}, count_{};
};
} // namespace omg
