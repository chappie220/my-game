#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

namespace omg::scene_detail {
// Offsets are relative to a single vertex/index buffer, not VkDeviceMemory.
// All vertex attributes, indices and copy regions use 4-byte alignment.
class MeshRanges {
    struct Range {
        std::uint32_t start, end;
    };
    std::vector<Range> live_;
    std::uint32_t used_{};

  public:
    static constexpr std::uint32_t capacity = 512 * 1024;

    [[nodiscard]] bool empty() const { return live_.empty(); }

    // Track occupied spans in order. Removing one merges its adjacent gaps
    // without allocating metadata or relocating any published geometry.
    [[nodiscard]] std::optional<std::uint32_t> reserve(std::uint64_t bytes) {
        if (!bytes || bytes % 4)
            throw std::invalid_argument("invalid mesh range size");
        if (bytes > capacity - used_)
            return std::nullopt;
        std::uint32_t start = 0;
        auto next = live_.begin();
        for (; next != live_.end(); ++next) {
            if (bytes <= next->start - start)
                break;
            start = next->end;
        }
        if (bytes > capacity - start)
            return std::nullopt;
        live_.insert(next, Range{start, start + static_cast<std::uint32_t>(bytes)});
        used_ += static_cast<std::uint32_t>(bytes);
        return start;
    }

    void release(std::uint32_t start) {
        auto found = std::ranges::lower_bound(live_, start, {}, &Range::start);
        if (found == live_.end() || found->start != start)
            throw std::logic_error("unknown mesh range");
        used_ -= found->end - found->start;
        live_.erase(found);
    }
};
} // namespace omg::scene_detail
