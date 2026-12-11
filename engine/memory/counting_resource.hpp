#pragma once

#include <algorithm>
#include <bit>
#include <memory_resource>
#include <mutex>
#include <source_location>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace omg {
struct AllocationRecord {
    void *address;
    std::size_t bytes, alignment, sequence;
    std::source_location location;
};

class CountingResource final : public std::pmr::memory_resource {
  public:
    explicit CountingResource(std::pmr::memory_resource *upstream = std::pmr::new_delete_resource())
        : upstream_(upstream) {
        if (!upstream_)
            throw std::invalid_argument("missing upstream resource");
    }

    [[nodiscard]] std::size_t liveBytes() const {
        std::lock_guard lock(mutex_);
        return live_;
    }
    [[nodiscard]] std::size_t peakBytes() const {
        std::lock_guard lock(mutex_);
        return peak_;
    }
    [[nodiscard]] std::size_t allocations() const {
        std::lock_guard lock(mutex_);
        return count_;
    }
    [[nodiscard]] std::size_t deallocations() const {
        std::lock_guard lock(mutex_);
        return released_;
    }

    [[nodiscard]] std::vector<AllocationRecord> outstanding() const {
        std::lock_guard lock(mutex_);
        std::vector<AllocationRecord> records;
        records.reserve(active_.size());
        for (const auto &[_, allocation] : active_)
            records.push_back(allocation);
        return records;
    }

    [[nodiscard]] void *allocateTracked(std::size_t bytes, std::size_t alignment,
                                        std::source_location site = std::source_location::current()) {
        if (!std::has_single_bit(alignment))
            throw std::invalid_argument("alignment must be a power of two");
        // Some arenas leave the cursor unchanged for a zero-byte request.
        const auto upstreamBytes = std::max(bytes, std::size_t{1});
        void *address = upstream_->allocate(upstreamBytes, alignment);
        try {
            std::lock_guard lock(mutex_);
            active_.emplace(address, AllocationRecord{address, bytes, alignment, count_ + 1, site});
            ++count_;
            live_ += bytes;
            peak_ = std::max(peak_, live_);
        } catch (...) {
            upstream_->deallocate(address, std::max(bytes, std::size_t{1}), alignment);
            throw;
        }
        return address;
    }

  private:
    void *do_allocate(std::size_t bytes, std::size_t alignment) override {
        return allocateTracked(bytes, alignment);
    }
    void do_deallocate(void *address, std::size_t bytes, std::size_t alignment) override {
        {
            std::lock_guard lock(mutex_);
            auto it = active_.find(address);
            if (it == active_.end() || it->second.bytes != bytes || it->second.alignment != alignment)
                throw std::invalid_argument("allocation lifetime or layout mismatch");
            active_.erase(it);
            live_ -= bytes;
            ++released_;
        }
        upstream_->deallocate(address, std::max(bytes, std::size_t{1}), alignment);
    }
    bool do_is_equal(const std::pmr::memory_resource &other) const noexcept override {
        return this == &other;
    }
    std::pmr::memory_resource *upstream_;
    mutable std::mutex mutex_;
    std::unordered_map<void *, AllocationRecord> active_;
    std::size_t live_{}, peak_{}, count_{}, released_{};
};
} // namespace omg
