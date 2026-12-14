#include "building.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>
#include <stdexcept>
namespace omg::home::geo {
namespace {
using sdf::Vec;
constexpr double eps = 1e-8, tread = .25, clear_w = 1.10;

void req(bool pass, const char *reason) {
    if (!pass)
        throw std::runtime_error(reason);
}
bool good(Rect b) {
    return b.width() > eps && b.depth() > eps;
}
} // namespace
Rect transform(Stair a, double u0, double v0, double u1, double v1) {
    auto p = [&](double u, double v) -> P {
        return {a.center.x - a.n.y * u + a.n.x * v, a.center.y + a.n.x * u + a.n.y * v};
    };
    P x = p(u0, v0), y = p(u1, v1);
    return {std::min(x.x, y.x), std::min(x.y, y.y), std::max(x.x, y.x), std::max(x.y, y.y)};
}
static bool inside(Rect b, Rect a) {
    return b.has({a.x0, a.y0}, -eps) && b.has({a.x1, a.y1}, -eps);
}
Rect bar(bool x, double pos, double a, double b, double t) {
    return x ? Rect{a, pos - t * .5, b, pos + t * .5} : Rect{pos - t * .5, a, pos + t * .5, b};
}

Rect stair_rect(Stair a) {
    return transform(a, -1.2, -1.6, 1.2, 1.6);
}
std::array<Rect, 2> approaches(Stair a) {
    // Each floor has a full 1.20 m clear landing immediately outside the core.
    // 1.20 m along stair, 2.40 m across both mouths, shared approach specification.
    const auto r = transform(a, -1.2, 1.6, 1.2, 2.8);
    return {r, r};
}
std::array<Step, 19> treads(Stair a) {
    std::array<Step, 19> out;
    for (int i = 0; i < 8; ++i) {
        out[std::size_t(i)] = {transform(a, -1.2, 1.6 - (i + 1) * tread, -1.2 + clear_w, 1.6 - i * tread),
                               story * (i + 1) / 18.};
        out[std::size_t(i + 9)] = {transform(a, 1.2 - clear_w, -.4 + i * tread, 1.2, -.4 + (i + 1) * tread),
                                   story * (i + 10) / 18.};
    }
    out[8] = {transform(a, -1.2, -1.6, 1.2, -.4), story / 2.};
    // Riser 18 terminates directly on the separate upper landing slab.
    out[17] = {transform(a, 1.2 - clear_w, 1.6, 1.2, 1.6 + tread), story};
    out[18] = {transform(a, -1.2, 1.6, -1.2 + clear_w, 1.6 + tread), 0.};
    return out;
}
std::vector<Rect> slab_pieces(Rect e, Rect h) {
    req(good(e) && good(h) && inside(e, h), "shaft misses upper plate");
    std::vector<Rect> out;
    for (auto b : {Rect{e.x0, e.y0, h.x0, e.y1}, Rect{h.x1, e.y0, e.x1, e.y1}, Rect{h.x0, e.y0, h.x1, h.y0},
                   Rect{h.x0, h.y1, h.x1, e.y1}})
        if (good(b))
            out.push_back(b);
    return out;
}
std::vector<Rect> partition_pieces(const Wall &w, double zl, double zh) {
    std::vector<double> k{w.lo, w.hi};
    for (const auto &o : w.holes)
        if (o.bottom < zh - eps && o.top > zl + eps) {
            k.push_back(std::clamp(o.center - o.w * .5, w.lo, w.hi));
            k.push_back(std::clamp(o.center + o.w * .5, w.lo, w.hi));
        }
    std::ranges::sort(k);
    std::vector<Rect> out;
    for (unsigned i = 1; i < k.size(); ++i) {
        const double m = .5 * (k[i - 1] + k[i]);
        if (k[i] - k[i - 1] < eps)
            continue;
        if (std::ranges::none_of(w.holes, [&](const auto &o) {
                return o.bottom < zh - eps && o.top > zl + eps && std::abs(m - o.center) < o.w * .5;
            }))
            out.push_back(bar(w.axis_x, w.pos, k[i - 1], k[i], w.thickness));
    }
    return out;
}
sdf::Field site(Rect g, P n, P entry) {
    const double uphill_edge = (std::abs(n.x) * g.width() + std::abs(n.y) * g.depth()) * .5;
    auto height = [=](Vec p) {
        const double u = p.x * n.x + p.y * n.y;
        const double v = -p.x * n.y + p.y * n.x;
        const double h =
            -.93 + .24 * u + .11 * std::sin(.8 * u + .33 * v) + .105 * std::sin(1.4 * v - .7 * u);
        const double excess = std::max({0., g.x0 - p.x, p.x - g.x1, g.y0 - p.y, p.y - g.y1});
        const auto ease = [](double x) {
            x = std::clamp(x, 0., 1.);
            return x * x * (3. - 2. * x);
        };
        // Roll the graded shoulder back into the natural grade instead of
        // leaving a pedestal perched on a cliff at the edge of the house.
        const double shoulder = -.58 - .235 * excess;
        auto res = std::lerp(shoulder, h, ease(excess / 5.2));
        const double dx = p.x - entry.x, dy = p.y - entry.y;
        const double at = -(dx * n.x + dy * n.y), side = std::abs(dx * n.y - dy * n.x);
        if (at > -.08 && at < 12.0 && side < 5.5) {
            const double taper = ease((5.5 - side) / 4.55) * ease((12. - at) / 5.);
            const auto along = std::max(0., at);
            const double path = -.318 - .058 * along - .0105 * along * along;
            res = std::lerp(res, path, taper);
        }
        return res + .018 * (1 + std::tanh((u - uphill_edge) * .35)) * std::sin(v * .7);
    };
    auto ctr = g.center();
    return sdf::Field::architecture([=](Vec p) { return (p.z - height(p)) * .97; },
                                    {{{ctr.x, ctr.y, -1.08},
                                      {},
                                      {g.width() * .5 + .27, g.depth() * .5 + .27, .77},
                                      sdf::Operation::SMOOTH_UNION,
                                      .24}});
}
void verify_stair(Stair a, Rect u) {
    req((std::abs(a.n.x) == 1 && a.n.y == 0) || (std::abs(a.n.y) == 1 && a.n.x == 0), "nonaxial stair");
    auto r = stair_rect(a);
    req(inside(u, r) && inside(u, approaches(a)[1]), "stairs opening/landing not in upper floor");
    const auto all = treads(a);
    for (unsigned i = 0; i < 17; ++i) {
        req(inside(r, all[i].tread), "stair tread escapes opening");
        const double last = i ? all[i - 1].z : 0.;
        req(all[i].z - last > .15 && all[i].z - last < .19, "unsafe riser");
    }
    req(std::abs(all[17].z - story) < eps, "top stair misses floor");
    req(std::abs(all[17].z - all[16].z - story / 18) < eps, "top riser height");
    double sum = r.width() * r.depth();
    for (auto b : slab_pieces(u, r))
        sum += b.width() * b.depth();
    req(std::abs(sum - u.width() * u.depth()) < 1e-7, "opening duplicates slab");
}
} // namespace omg::home::geo
