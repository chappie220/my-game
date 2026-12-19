#include "engine/physics/dynamic_tree.hpp"
#include <algorithm>
#include <cassert>
#include <glm/common.hpp>
#include <stdexcept>

namespace omg::physics::rigid {

bool DynamicTree::Aabb::overlaps(const Aabb &b) const {
    return lo.x <= b.hi.x && hi.x >= b.lo.x && lo.y <= b.hi.y && hi.y >= b.lo.y &&
           lo.z <= b.hi.z && hi.z >= b.lo.z;
}

DynamicTree::Aabb DynamicTree::Aabb::joined(const Aabb &b) const {
    return {glm::min(lo, b.lo), glm::max(hi, b.hi)};
}

float DynamicTree::Aabb::area() const {
    const auto e = hi - lo;
    return e.x * e.y + e.x * e.z + e.y * e.z;
}

DynamicTree::DynamicTree(std::size_t capacity, std::pmr::memory_resource &resource)
    : nodes_(&resource), proxies_(&resource) {
    if (capacity == 0 || capacity > (std::size_t(none) / 2 + 1))
        throw std::invalid_argument("invalid dynamic tree capacity");
    nodes_.resize(2 * capacity - 1);
    proxies_.resize(capacity);
    clear();
}

void DynamicTree::clear() {
    root_ = none;
    reinsertions_ = 0;
    for (auto &proxy : proxies_)
        proxy.id = 0;
    // N leaves need at most N-1 branches. Thread free branches via parent.
    free_ = none;
    for (auto i = nodes_.size(); i > proxies_.size();) {
        nodes_[--i].parent = free_;
        free_ = static_cast<Index>(i);
    }
}

void DynamicTree::update(Index slot, std::uint64_t id, glm::vec3 lo, glm::vec3 hi, glm::vec3 margin) {
    assert(slot < proxies_.size() && id != 0);
    auto &proxy = proxies_[slot];
    auto &leaf = nodes_[slot];
    proxy.tight = {lo, hi};
    if (proxy.id != 0) {
        assert(proxy.id == id);
        const auto &f = leaf.fat;
        if (lo.x >= f.lo.x && hi.x <= f.hi.x && lo.y >= f.lo.y && hi.y <= f.hi.y &&
            lo.z >= f.lo.z && hi.z <= f.hi.z)
            return;
        detach(slot);
        ++reinsertions_;
    }
    proxy.id = id;
    leaf = {{lo - margin, hi + margin}, none, none, none, 0};
    attach(slot);
}

void DynamicTree::erase(Index slot) {
    assert(slot < proxies_.size() && proxies_[slot].id != 0);
    detach(slot);
    proxies_[slot].id = 0;
}

void DynamicTree::replace(Index old, Index next) {
    const Index parent = nodes_[old].parent;
    nodes_[next].parent = parent;
    if (parent == none) {
        root_ = next;
    } else {
        auto &branch = nodes_[parent];
        (branch.left == old ? branch.left : branch.right) = next;
    }
}

void DynamicTree::attach(Index leaf) {
    if (root_ == none) {
        root_ = leaf;
        return;
    }

    Index sibling = root_;
    const auto &box = nodes_[leaf].fat;
    while (nodes_[sibling].height) {
        const auto &branch = nodes_[sibling];
        const auto cost = [&](Index child) {
            const auto &n = nodes_[child];
            return n.fat.joined(box).area() - (n.height ? n.fat.area() : 0.f);
        };
        sibling = cost(branch.left) <= cost(branch.right) ? branch.left : branch.right;
    }
    const Index parent = free_;
    auto &branch = nodes_[parent];
    free_ = branch.parent;
    replace(sibling, parent);
    branch.left = sibling;
    branch.right = leaf;
    nodes_[sibling].parent = nodes_[leaf].parent = parent;
    refit(parent);
}

void DynamicTree::detach(Index leaf) {
    const Index parent = nodes_[leaf].parent;
    if (parent == none) {
        root_ = none;
        return;
    }
    auto &branch = nodes_[parent];
    replace(parent, branch.left == leaf ? branch.right : branch.left);
    const Index ancestor = branch.parent;
    branch.parent = free_;
    free_ = parent;
    refit(ancestor);
}

void DynamicTree::refresh(Index i) {
    auto &branch = nodes_[i];
    const auto &a = nodes_[branch.left];
    const auto &b = nodes_[branch.right];
    branch.fat = a.fat.joined(b.fat);
    branch.height = 1 + std::max(a.height, b.height);
}

void DynamicTree::refit(Index i) {
    while (i != none) {
        auto &node = nodes_[i];
        const auto left = nodes_[node.left].height;
        const auto right = nodes_[node.right].height;
        if (left > right + 1 || right > left + 1) {
            // Raise the taller child. Move its shorter subtree down to keep
            // the height bound even for monotonic proxy insertion.
            auto &tall = left > right ? node.left : node.right;
            const Index top = tall;
            auto &pivot = nodes_[top];
            auto &shorter = nodes_[pivot.left].height <= nodes_[pivot.right].height
                                ? pivot.left : pivot.right;
            replace(i, top);
            tall = shorter;
            nodes_[tall].parent = i;
            shorter = i;
            node.parent = top;
            refresh(i);
            i = top;
        }
        refresh(i);
        i = nodes_[i].parent;
    }
}

std::span<const std::uint32_t> DynamicTree::swept(glm::vec3 lo, glm::vec3 hi,
                                                   std::span<Index> slots) const {
    assert(slots.size() >= proxies_.size());
    const Aabb sweep{lo, hi};
    std::size_t count = 0;
    const auto visit = [&](auto &&self, Index i) -> void {
        const auto &node = nodes_[i];
        if (!node.fat.overlaps(sweep))
            return;
        if (node.height) {
            self(self, node.left);
            self(self, node.right);
        } else if (proxies_[i].tight.overlaps(sweep))
            slots[count++] = i;
    };
    if (root_ != none)
        visit(visit, root_);
    auto out = slots.first(count);
    std::ranges::sort(out, {}, [&](Index i) { return proxies_[i].id; });
    return out;
}

void DynamicTree::cross(Index a, Index b, std::span<Pair> output, std::size_t &count) const {
    const auto &x = nodes_[a];
    const auto &y = nodes_[b];
    if (!x.fat.overlaps(y.fat))
        return;
    if (x.height > y.height) {
        cross(x.left, b, output, count);
        cross(x.right, b, output, count);
    } else if (y.height) {
        cross(a, y.left, output, count);
        cross(a, y.right, output, count);
    } else if (proxies_[a].tight.overlaps(proxies_[b].tight)) {
        if (count < output.size())
            output[count] = proxies_[a].id < proxies_[b].id ? Pair{a, b} : Pair{b, a};
        ++count;
    }
}

void DynamicTree::collect(Index i, std::span<Pair> output, std::size_t &count) const {
    const auto &branch = nodes_[i];
    if (branch.height) {
        // Every pair belongs to exactly one lowest common ancestor.
        cross(branch.left, branch.right, output, count);
        collect(branch.left, output, count);
        collect(branch.right, output, count);
    }
}

std::size_t DynamicTree::pairs(std::span<Pair> output) const {
    std::size_t count = 0;
    if (root_ != none)
        collect(root_, output, count);
    if (count > 1 && count <= output.size()) {
        std::sort(output.begin(), output.begin() + count, [&](Pair x, Pair y) {
            return x.a == y.a ? proxies_[x.b].id < proxies_[y.b].id : proxies_[x.a].id < proxies_[y.a].id;
        });
    }
    return count;
}
} // namespace omg::physics::rigid
