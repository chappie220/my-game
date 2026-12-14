#pragma once
#include "building.hpp"
#include "housing_plan.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::home {
// Close only the joints of the rectangular slicing tree. Input MUST be the
// clear-face shared wall segments before any endpoint extension. Door and
// window openings are intentional cuts made after the plan footprint is sealed.
// Every unoccupied T/cross joint lies in an internal horizontal .15 m divider.
// Sweep each y slab and fill these bounded cells exactly once. Triple tests:
// no coverage outside the envelope, no overdraw, no unbounded residual gaps.
inline void close_junctions(const Floor &f, std::vector<geo::Wall> &walls, int level) {
    using Box = geo::Rect;
    constexpr double tol = 1e-7;
    auto bounds = [](Rect r) { return Box{r.x - r.w * .5, r.y - r.d * .5, r.x + r.w * .5, r.y + r.d * .5}; };
    const auto shell = bounds(f.outer);
    std::vector<Box> boxes;
    std::vector<double> cuts{shell.y0, shell.y1};
    auto include = [&](Box a) {
        if (!(a.x0 >= shell.x0 - tol && a.x1 <= shell.x1 + tol && a.y0 >= shell.y0 - tol &&
              a.y1 <= shell.y1 + tol && a.x1 > a.x0 + tol && a.y1 > a.y0 + tol))
            throw std::invalid_argument("wall/room outside footprint or empty");
        boxes.push_back(a);
        cuts.push_back(a.y0);
        cuts.push_back(a.y1);
    };
    for (const auto &r : f.rooms)
        include(bounds(r.rect()));
    for (const auto &w : walls) {
        if (w.level != level)
            throw std::invalid_argument("mixed floors in junction sweep");
        double a = w.pos - w.thickness * .5, b = w.pos + w.thickness * .5;
        include(w.axis_x ? Box{w.lo, a, w.hi, b} : Box{a, w.lo, b, w.hi});
    }
    std::ranges::sort(cuts);
    std::vector<std::pair<double, double>> spans;
    std::vector<Box> missing;
    for (std::size_t i = 1; i < cuts.size(); i++) {
        const double low = cuts[i - 1], high = cuts[i], y = (low + high) * .5;
        if (high - low < tol)
            continue;
        spans.clear();
        for (auto r : boxes)
            if (y > r.y0 && y < r.y1)
                spans.emplace_back(r.x0, r.x1);
        std::ranges::sort(spans);
        double x = shell.x0;
        for (auto [a, b] : spans) {
            if (a < x - tol)
                throw std::invalid_argument("double-covered junction");
            if (a > x + tol) {
                auto it = std::ranges::find_if(missing, [&](auto r) {
                    return std::abs(r.x0 - x) < tol && std::abs(r.x1 - a) < tol && std::abs(r.y1 - low) < tol;
                });
                if (it != missing.end())
                    it->y1 = high;
                else
                    missing.push_back({x, low, a, high});
            }
            x = b;
        }
        if (std::abs(x - shell.x1) > tol)
            throw std::invalid_argument("broken exterior envelope");
    }
    for (const auto &b : missing)
        if (std::abs(b.depth() - geo::inner) > tol || b.width() > 2 * geo::inner + tol ||
            b.width() < geo::inner - tol || !shell.has(b.center(), geo::outer - tol))
            throw std::invalid_argument("not a bounded .15 m T/cross joint");
    for (const auto &b : missing)
        walls.push_back({true, b.center().y, b.x0, b.x1, geo::inner, level, {}});
}
} // namespace omg::home
