#include "engine/planet/types.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <queue>
#include <set>
#include <stdexcept>

namespace omg::planet {
namespace {
constexpr Edge edges[]{Left, Right, Bottom, Top};
Tile parent(Tile t) { return {t.face, t.level - 1, t.x / 2, t.y / 2}; }
struct Order {
    bool operator()(const Request &a, const Request &b) const {
        if (a.priority == b.priority)
            return a.patch.tile > b.patch.tile;
        return a.priority < b.priority;
    }
};

// With an already balanced cover only immediate coarser neighbors need splitting.
// Discover the closure before changing the cover so a full budget never tears edges.
void closure(const std::set<Tile> &leaves, Tile tile, std::set<Tile> &splits) {
    if (!splits.insert(tile).second || !tile.level)
        return;
    for (auto e : edges) {
        const auto coarse = parent(neighbor(tile, e));
        if (leaves.contains(coarse))
            closure(leaves, coarse, splits);
    }
}
} // namespace
std::vector<Request> select(const Definition &def, const View &v) {
    def.validate();
    const double distance = glm::length(v.eye), length = glm::length(v.forward);
    if (v.maxLevel > 24 || v.budget < 6 ||
        !(distance > 0 && length > 0 && v.fov > 0 && v.fov < std::numbers::pi && v.pixels > 0 &&
          std::isfinite(v.leadSeconds) && v.leadSeconds >= 0 && v.speed >= 0 && v.tolerance > 0 &&
          def.radius + v.surfaceHeight > 0 &&
          std::isfinite(distance + length + v.pixels + v.speed + std::abs(v.surfaceHeight) + v.tolerance +
                        def.radius)))
        throw std::invalid_argument("invalid planet view");
    const auto forward = v.forward / length, radial = v.eye / distance;
    const double height = std::abs(distance - (def.radius + v.surfaceHeight));
    const double focal = v.pixels / (2. * std::tan(.5 * v.fov));
    const auto foot = locate(radial, v.maxLevel);
    auto request = [&](Tile t) {
        const auto axis = direction(t);
        const double span = def.radius * std::numbers::pi * .5 / (1u << t.level);
        const double step = span / cells;
        const auto delta = axis - radial;
        const double surface = std::max(0., glm::length(delta) * def.radius - .77 * span);
        const double range = std::max(.05, std::hypot(surface, height));
        // Spherical sagitta and estimated terrain residual at this grid spacing.
        const double residual = step * step / (4. * def.radius) + std::min(4500., .055 * step);
        // At continental scales the silhouette alone undersamples material boundaries.
        // Limit the projected spacing on the near hemisphere as well.
        const double horizon = def.radius / distance;
        const double angular = glm::dot(axis, radial) + .77 * span / def.radius;
        const double colorError = height > 100000 && angular > horizon ? .84 * step : 0.;
        const double error = focal * std::max(residual, colorError) / range;
        const auto sight = axis * (def.radius + v.surfaceHeight) - v.eye;
        const double alignment = glm::dot(forward, sight) / std::max(.001, glm::length(sight));
        const double visibility =
            glm::clamp((alignment - std::cos(.8 * v.fov)) * 4. + span / std::max(1., range), 0., 1.);
        const unsigned shift = v.maxLevel - t.level;
        const bool underfoot = foot.face == t.face && t.x == (foot.x >> shift) && t.y == (foot.y >> shift);
        const double lead = std::clamp(v.speed * v.leadSeconds / range, 0., 1.) * std::max(0., alignment);
        double priority = error * (.23 + .77 * visibility + lead);
        if (underfoot && (height < 10. || error > v.tolerance))
            priority = std::max(priority, 1.e12);
        return Request{{t, 0}, priority, error};
    };
    std::set<Tile> leaves;
    std::priority_queue<Request, std::vector<Request>, Order> pending;
    auto insert = [&](Tile t) {
        leaves.insert(t);
        if (t.level < v.maxLevel) {
            auto r = request(t);
            if (r.priority > v.tolerance)
                pending.push(r);
        }
    };
    for (unsigned face = 0; face < 6; ++face)
        insert({face, 0, 0, 0});
    while (!pending.empty() && leaves.size() + 3 <= v.budget) {
        const Tile tile = pending.top().patch.tile;
        pending.pop();
        if (!leaves.contains(tile))
            continue;
        std::set<Tile> splits;
        closure(leaves, tile, splits);
        if (leaves.size() + 3 * splits.size() > v.budget)
            continue;
        for (auto t : splits) {
            leaves.erase(t);
            for (unsigned i = 0; i < 4; ++i)
                insert({t.face, t.level + 1, 2 * t.x + i % 2, 2 * t.y + i / 2});
        }
    }
    std::vector<Request> result;
    result.reserve(leaves.size());
    for (auto t : leaves) {
        auto r = request(t);
        if (t.level)
            for (auto e : edges)
                if (leaves.contains(parent(neighbor(t, e))))
                    r.patch.stitch |= e;
        result.push_back(r);
    }
    return result;
}
} // namespace omg::planet
