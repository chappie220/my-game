#pragma once

#include <cstddef>
#include <cstdint>
#include <glm/vec3.hpp>
#include <memory_resource>
#include <span>
#include <vector>

namespace omg::physics::rigid {
struct Pair {
    std::uint32_t a, b;
    bool operator==(const Pair &) const = default;
};

// Owner-thread index of local, already validated body proxies. Leaves use the
// body's slot number; erase before recycling a slot. The PMR outlives the tree.
class DynamicTree {
  public:
    DynamicTree(std::size_t capacity, std::pmr::memory_resource &);
    DynamicTree(const DynamicTree &) = delete;
    DynamicTree &operator=(const DynamicTree &) = delete;

    void clear();
    void erase(std::uint32_t slot);
    void update(std::uint32_t slot, std::uint64_t id, glm::vec3 lo, glm::vec3 hi, glm::vec3 margin);
    // Returns exact required size. Only consume output when it fits.
    // Both within each pair and across pairs, order is by stable ID.
    [[nodiscard]] std::size_t pairs(std::span<Pair> output) const;
    // Sorted by stable id. Storage is supplied by the owner, one entry per slot.
    [[nodiscard]] std::span<const std::uint32_t> swept(glm::vec3 lo, glm::vec3 hi,
                                                     std::span<std::uint32_t> slots) const;
    [[nodiscard]] auto overlaps(std::uint32_t i, std::span<std::uint32_t> slots) const {
        const auto &box = proxies_[i].tight;
        return swept(box.lo, box.hi, slots);
    }
    std::size_t reinsertions() const { return reinsertions_; }

  private:
    using Index = std::uint32_t;
    static constexpr Index none = UINT32_MAX;
    struct Aabb {
        glm::vec3 lo, hi;
        bool overlaps(const Aabb &) const;
        Aabb joined(const Aabb &) const;
        float area() const;
    };
    struct Node {
        Aabb fat;
        Index parent, left, right, height;
    };
    struct Proxy {
        Aabb tight;
        std::uint64_t id{};
    };

    void replace(Index old, Index next);
    void attach(Index leaf);
    void detach(Index leaf);
    void refit(Index node);
    void refresh(Index branch);
    void cross(Index a, Index b, std::span<Pair>, std::size_t &count) const;
    void collect(Index root, std::span<Pair>, std::size_t &count) const;

    std::pmr::vector<Node> nodes_;
    std::pmr::vector<Proxy> proxies_;
    Index root_, free_;
    std::size_t reinsertions_{};
};
} // namespace omg::physics::rigid
