#include "housing_plan.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace omg::home {
namespace {
constexpr double I = .15, E = .20, eps = 1e-7, inf = std::numeric_limits<double>::infinity();
constexpr bool eq(double a, double b) {
    return std::abs(a - b) <= eps;
}
constexpr bool in(double x, double l, double h) {
    return x >= l - eps && x <= h + eps;
}
constexpr double sq(double x) {
    return x * x;
}
constexpr double x0(Rect r) {
    return r.x - r.w * .5;
}
constexpr double x1(Rect r) {
    return r.x + r.w * .5;
}
constexpr double y0(Rect r) {
    return r.y - r.d * .5;
}
constexpr double y1(Rect r) {
    return r.y + r.d * .5;
}
bool contains(Rect a, Rect b) {
    return x0(a) <= x0(b) + eps && x1(a) >= x1(b) - eps && y0(a) <= y0(b) + eps && y1(a) >= y1(b) - eps;
}
bool legal(Program p) {
    return in(p.w, 10.95, 11.45) && in(p.d, 9.25, 9.5) && in(p.upper_d, 7.15, 7.25) &&
           in(1 - p.upper_d / p.d, .2, .25) && in(std::abs(p.entry_x), 0, p.w * .5 - 1.1);
}
void require(bool test, const char *what) {
    if (!test)
        throw std::invalid_argument(what);
}
constexpr auto F = [](double n) { return static_cast<float>(n); };
struct Hint {
    int slot{-1};
    Rect r{};
    double error(Rect b) const {
        return sq(r.x - b.x) + sq(r.y - b.y) + .36 * (sq(r.w - b.w) + sq(r.d - b.d));
    }
};
using Hints = std::array<Hint, 9>;

// Solve the injective semantic assignment on the unordered slots. Slots with
// weak existence do not disappear silently: per-floor diagnostics count them.
Hints assign(Floor &f, std::span<const float> a, bool upper) {
    require(a.size() == 8 * 14, "Stage A needs exactly 8x14 floats");
    for (auto z : a)
        require(std::isfinite(z), "non-finite Stage A proposal");
    std::array<int, 8> order{};
    f.raw_active = f.activated = f.retyped = 0;
    for (int i = 0; i < 8; i++) {
        order[i] = i;
        f.raw_active += a[14 * i + 13] >= .5f;
    }
    std::sort(order.begin(), order.end(), [&](int i, int j) {
        return std::lexicographical_compare(a.begin() + 14 * i, a.begin() + 14 * i + 14, a.begin() + 14 * j,
                                            a.begin() + 14 * j + 14);
    });
    constexpr int wanted0[] = {0, 1, 2, 3}, wanted1[] = {0, 5, 6, 7, 8};
    const int n = upper ? 5 : 4;
    const int *wanted = upper ? wanted1 : wanted0;
    Hints best{}, work{};
    double high = -inf;
    auto visit = [&](auto &&self, int i, unsigned mask, double total) -> void {
        if (i == n) {
            if (total > high) {
                best = work;
                high = total;
            }
            return;
        }
        int kind = wanted[i];
        for (int k : order) {
            if ((mask & (1u << k)) || (upper && ((i == 0) != (k == 0))))
                continue;
            const float *q = a.data() + k * 14;
            auto x = [&](int j) { return double(std::clamp(q[j], -1.f, 1.f)); };
            auto s = [&](int j) { return double(std::clamp(q[j], .05f, 1.f)); };
            work[kind] = {k,
                          {f.outer.x + x(9) * f.outer.w / 2, f.outer.y + x(10) * f.outer.d / 2,
                           s(11) * f.outer.w, s(12) * f.outer.d}};
            self(self, i + 1, mask | (1u << k),
                 total + std::clamp(q[kind], -3.f, 4.f) + 1.8 * std::clamp(q[13], -.5f, 1.5f));
        }
    };
    visit(visit, 0, 0, 0);
    for (int i = 0; i < n; i++) {
        int kind = wanted[i];
        auto q = a.data() + 14 * best[kind].slot;
        f.activated += q[13] < .5f;
        f.retyped += std::max_element(q, q + 9) != q + kind;
    }
    return best;
}
void add(Floor &f, int k, Rect b, int slot = -1) {
    require(b.w > .01 && b.d > .01, "invalid rectangular split");
    f.rooms.push_back({k, b.x, b.y, b.w, b.d, slot});
}
void diagnostics(Floor &f, const Hints &q) {
    double err = 0;
    int n = 0;
    for (auto &r : f.rooms)
        if (r.slot != -1) {
            auto v = q[r.type].r;
            err += sq(r.x - v.x) + sq(r.y - v.y) + .25 * (sq(r.w - v.w) + sq(r.d - v.d));
            n += 2;
        }
    f.rms_m = std::sqrt(err / n);
}

struct Shared {
    double nx{}, ny{}, pos{}, lo{}, hi{};
    double span() const { return hi - lo; }
};
Shared wall(Rect a, Rect b) {
    double nx = eq(x1(a) + I, x0(b)) ? 1 : eq(x1(b) + I, x0(a)) ? -1 : 0;
    double ny = eq(y1(a) + I, y0(b)) ? 1 : eq(y1(b) + I, y0(a)) ? -1 : 0;
    if (nx)
        return {nx, 0, a.x + nx * (a.w + I) * .5, std::max(y0(a), y0(b)), std::min(y1(a), y1(b))};
    if (ny)
        return {0, ny, a.y + ny * (a.d + I) * .5, std::max(x0(a), x0(b)), std::min(x1(a), x1(b))};
    return {};
}
int preference(const Room &a, const Room &b, bool upper) {
    int i = std::min(a.type, b.type), j = std::max(a.type, b.type);
    if (i == STAIRWELL)
        return j == (upper ? UPPER_HALL : LIVING_DINING) ? 0 : 1000;
    if (upper) {
        if (j == UPPER_HALL && i <= UPPER_HALL)
            return 1;
        if (i == BATHROOM || i == UPPER_HALL)
            return 1000;
        if (i == MASTER_BEDROOM && j == BEDROOM_2)
            return 1000;
        if (i >= FLEX && j >= FLEX)
            return 2;
        return 6;
    }
    if (i == LIVING_DINING && j == KITCHEN)
        return 1;
    if (i == LIVING_DINING && j == FLEX)
        return 2;
    if (i == POWDER_BATH)
        return j == FLEX ? 3 : 1000;
    if (i == FLEX && j == UTILITY)
        return 4;
    if (i == KITCHEN && j == UTILITY)
        return 5;
    if (i >= FLEX && j >= FLEX)
        return 7;
    return 1000;
}

// Exact Prim MST of every physically usable, program-legal shared partition.
// Two disjoint wings must never use a bathroom or a stair side as a shortcut.
void mst(Floor &f, bool upper, double entryX) {
    const int n = static_cast<int>(f.rooms.size());
    std::array<bool, 9> reached{};
    require(n <= int(reached.size()), "too many MST rooms");
    int start = upper ? 0 : 1;
    reached[start] = true;
    f.tree_cost = 0;
    f.doors.clear();
    f.doors.push_back({-1, upper ? 6 : 1, entryX, y0(f.outer) + .1, 0, 1, upper ? 1.02 : 1.13});
    for (int t = 1; t < n; ++t) {
        int best = 1000, a = -1, b = -1;
        Shared edge;
        for (int i = 0; i < n; i++)
            if (reached[i])
                for (int j = 0; j < n; j++)
                    if (!reached[j]) {
                        const auto &s = f.rooms[i];
                        const auto &d = f.rooms[j];
                        Shared e = wall(s.rect(), d.rect());
                        if (e.span() < 1.05 - eps)
                            continue;
                        int cost = preference(s, d, upper);
                        if (cost >= 1000)
                            continue;
                        if ((i == 0 || j == 0) && (!e.ny || e.span() < 2.4 - eps))
                            continue;
                        if (!upper && (s.type == KITCHEN || d.type == KITCHEN) &&
                            (s.type == UTILITY || d.type == UTILITY) && !e.nx)
                            continue;
                        // The landing must open onto the terrace passage, not via a study.
                        if (upper && ((i == 6 && j != 1) || (j == 6 && i != 1)))
                            continue;
                        if (cost < best || (cost == best && e.span() > edge.span() + eps)) {
                            best = cost;
                            a = i;
                            b = j;
                            edge = e;
                        }
                    }
        require(b >= 0, "disconnected legal wall graph");
        reached[b] = true;
        f.tree_cost += best;
        const auto &u = f.rooms[a];
        const auto &v = f.rooms[b];
        double c = .5 * (edge.lo + edge.hi), span = .90;
        if (a == 0 || b == 0) {
            c = f.rooms[0].x + (upper ? .65 : -.65);
            span = 1.00;
        } else if (!upper && edge.nx && (u.type == LIVING_DINING || v.type == LIVING_DINING))
            c = edge.hi - .85;
        else if (!upper && edge.nx && (u.type == KITCHEN || v.type == KITCHEN))
            c = edge.lo + .7;
        else if (upper && edge.nx && (u.type == CLOSET || v.type == CLOSET))
            c = edge.lo + .85;
        else if (upper && edge.ny &&
                 (u.type == BEDROOM_2 || v.type == BEDROOM_2 || u.type == MASTER_BEDROOM ||
                  v.type == MASTER_BEDROOM))
            c = edge.lo + .68;
        if (a && b)
            c = std::clamp(c, edge.lo + span * .5 + .07, edge.hi - span * .5 - .07);
        f.doors.push_back({a, b, edge.nx ? edge.pos : c, edge.ny ? edge.pos : c, edge.nx, edge.ny, span});
    }
}

struct Split {
    int flip{};
    bool master_flush{};
    double wingA{}, wingB{}, ldk{}, powder{}, kitchen{}, loss{inf};
};

// Metres are measured from the left finished face in a canonical frame
// (kitchen right). Reflection, wing packing, stair position and subdivision
// are chosen by fitting the sampled room rectangles, not by a random seed.
struct Frame {
    int sign;
    Rect envelope;
    Rect box(double l, double b, double w, double d) const {
        return {envelope.x + sign * (l + w / 2 - envelope.w / 2 + E), y0(envelope) + E + b + d / 2, w, d};
    }
};
Split project_base(Program p, const Hints &q) {
    const double W = p.w - 2 * E, Dp = p.d - 2 * E, S = Dp - 3.35;
    Split best;
    for (int sign : {-1, 1})
        for (bool left : {false, true}) {
            Frame basis{sign, {0, 0, p.w, p.d}};
            for (int cm = left ? 345 : 265; cm <= (left ? 360 : 285); cm++) {
                double a = left ? cm * .01 : W - 2.7 - cm * .01, b = W - 2.7 - a;
                double sx = a + I, ex = .5 * W + sign * p.entry_x - sx;
                double loss = q[STAIRWELL].error(basis.box(sx, S + I, 2.4, 3.2));
                if (ex < .83 - eps)
                    continue;
                double l = 0, k = 0, h = 0, lc = inf, kc = inf, hc = inf;
                auto fit = [&](double span) {
                    if (!in(ex, .83, span - .83) || !in(span * S, 26, 36))
                        return;
                    double from_edge = std::min(ex, span - ex);
                    double score = q[LIVING_DINING].error(basis.box(sx, 0, span, S)) +
                                   .6 * sq(std::max(0., from_edge - 1.8));
                    if (score < lc) {
                        lc = score;
                        l = span;
                    }
                };
                if (left) {
                    for (int i = 515; i <= 604; i++)
                        if (b + 2.4 - i * .01 >= 1.2 - eps)
                            fit(i * .01);
                } else
                    fit(b + 2.55);
                if (!l)
                    continue;
                for (int i = 260; i <= 305; i++) {
                    double w = i * .01;
                    if (left ? b - w - I < 1.2 - eps : !eq(w, b))
                        continue;
                    double score = q[KITCHEN].error(basis.box(sx + 2.55, S + I, w, 3.2));
                    if (score < kc) {
                        kc = score;
                        k = w;
                    }
                }
                for (int i = 160; i <= 184; i++) {
                    double w = i * .01;
                    if (a - w - I < 1.2 - eps)
                        continue;
                    double score = q[POWDER_BATH].error(basis.box(a - w, S + I, w, 3.2));
                    if (score < hc) {
                        hc = score;
                        h = w;
                    }
                }
                loss += lc + kc + hc;
                if (loss < best.loss)
                    best = {sign, left, a, b, l, h, k, loss};
            }
        }
    require(best.loss < inf, "unsatisfiable entrance/program geometry");
    return best;
}

struct PrivateSplit {
    double m{}, b{}, depth{}, bathx{}, passx{}, loss{inf};
};
PrivateSplit project_private(Frame v, double a, double b, const Hints &q) {
    const double W = v.envelope.w - .4, Dp = v.envelope.d - .4, sx = a + I;
    const bool left = a < 4.0;
    PrivateSplit best;
    for (int dep = 480; dep <= 489; dep++) {
        double d = dep * .01, y = Dp - d, band = y - I;
        double m = 0, b2 = 0, mc = inf, bc = inf;
        for (int i = 345; i <= 360; ++i) {
            double w = i * .01;
            if (left ? !eq(w, a) : a - I - w < 1.2 - eps)
                continue;
            double score = q[MASTER_BEDROOM].error(v.box(a - w, y, w, d));
            if (score < mc) {
                mc = score;
                m = w;
            }
        }
        for (int i = 265; i <= 285; i++) {
            double w = i * .01;
            if (!left ? !eq(w, b) : b - I - w < 1.2 - eps)
                continue;
            double score = q[BEDROOM_2].error(v.box(sx + 2.55, y, w, d));
            if (score < bc) {
                bc = score;
                b2 = w;
            }
        }
        if (!m || !b2)
            continue;
        for (bool bath_left : {false, true}) {
            double tx = sx + 1.2 - (bath_left ? 3.1 : 0.), px = tx + (bath_left ? 3.25 : -1.35);
            double lo = std::min(tx, px) - I, hi = std::max(tx + 3.1, px + 1.2) + I;
            if (lo < 1.2 - eps || W - hi < 1.2 - eps)
                continue;
            double loss = mc + bc + q[UPPER_HALL].error(v.box(sx, y, 2.4, d - 3.35)) +
                          q[BATHROOM].error(v.box(tx, 0, 3.1, band));
            if (loss < best.loss)
                best = {m, b2, d, tx, px, loss};
        }
    }
    require(best.loss < inf, "unusable upper floor");
    return best;
}
} // namespace

Cond condition(Program p) {
    require(legal(p), "invalid two-level residential envelope or entry");
    return {
        F(p.w / 20), F(p.d / 20), F(2 * p.entry_x / p.w), F(-1 + .2 / p.d), 0, 1, .6f, 0, 0, 0, 0, 0, 0, 0,
        0,           -1};
}
House project_ground(Program p, std::span<const float> raw) {
    House h{};
    project_ground(p, raw, h);
    return h;
}
void project_ground(Program p, std::span<const float> raw, House &h) {
    require(legal(p), "invalid two-level residential envelope or entry");
    auto &f = h.floor[0];
    f.rooms.clear();
    f.doors.clear();
    f.outer = {0, 0, p.w, p.d};
    h.floor[1].outer = {0, (p.d - p.upper_d) / 2, p.w, p.upper_d};
    h.terrace = {0, -p.upper_d / 2, p.w, p.d - p.upper_d};
    const auto q = assign(f, raw, false);
    auto [sign, left, a, b, l, pw, k, loss] = project_base(p, q);
    const double sx = a + I, s = p.d - 3.75, W = p.w - .4;
    Frame v{sign, f.outer};
    add(f, STAIRWELL, v.box(sx, s + I, 2.4, 3.2), q[STAIRWELL].slot);
    add(f, LIVING_DINING, v.box(sx, 0, l, s), q[LIVING_DINING].slot);
    add(f, KITCHEN, v.box(sx + 2.55, s + I, k, 3.2), q[KITCHEN].slot);
    add(f, POWDER_BATH, v.box(a - pw, s + I, pw, 3.2), q[POWDER_BATH].slot);
    add(f, UTILITY, v.box(0, s + I, a - pw - I, 3.2));
    if (left) {
        add(f, FLEX, v.box(0, 0, a, s));
        add(f, CLOSET, v.box(sx + l + I, 0, W - sx - l - I, s));
        add(f, UTILITY, v.box(sx + 2.55 + k + I, s + I, b - k - I, 3.2));
    } else {
        // Split the wider service-side study into a home office and reading nook.
        double split = std::round(50 * (a - I)) * .01;
        add(f, FLEX, v.box(split + I, 0, a - split - I, s));
        add(f, FLEX, v.box(0, 0, split, s));
    }
    h.core = {f.rooms[0].x, f.rooms[0].y, 0, -1};
    f.landing = {h.core.x, h.core.y - 1.6 - I - .6, 2.4, 1.2};
    mst(f, false, p.entry_x);
    diagnostics(f, q);
}

Cond upper_condition(const House &h) {
    auto v = h.floor[1].outer;
    auto r = h.core;
    require(v.w > 0 && v.d > 0, "missing ground plan");
    return {F(v.w / 20),
            F(v.d / 20),
            F((r.x - v.x) * 2 / v.w),
            F((r.y - 1.6 - v.y) * 2 / v.d),
            0,
            -1,
            1.2f,
            1,
            F((r.x - v.x) * 2 / v.w),
            F((r.y - v.y) * 2 / v.d),
            F(2.4 / v.w),
            F(3.2 / v.d),
            0,
            -1,
            0,
            -1};
}
Token locked_slot(const House &h) {
    auto c = upper_condition(h);
    return {3, 0, 0, 0, 0, 0, 0, 0, 0, c[8], c[9], c[10], c[11], 1};
}
void project_upper(House &h, std::span<const float> raw) {
    require(raw.size() == 112, "expected 8×14 Stage A tensor");
    const auto lock = locked_slot(h);
    require(std::equal(lock.begin(), lock.end(), raw.begin()), "missing or modified inpainting token");
    const auto &g = h.floor[0];
    require(g.rooms.size() >= 4 && g.rooms[0].type == STAIRWELL, "project ground first");
    auto &f = h.floor[1];
    f.rooms.clear();
    f.doors.clear();
    const auto q = assign(f, raw, true);
    const int sign = g.rooms[2].x > g.rooms[0].x ? 1 : -1;
    Frame v{sign, f.outer};
    const double W = f.outer.w - .4, Dp = f.outer.d - .4, sx = sign * h.core.x + W * .5 - 1.2;
    double a = sx - I, b = W - sx - 2.55;
    const auto [m, b2, d, tx, px, loss] = project_private(v, a, b, q);
    double y = Dp - d, band = y - I;
    add(f, STAIRWELL, g.rooms[0].rect(), 0); // copy exact inpainted world core, no lossy round trip
    add(f, UPPER_HALL, v.box(sx, y, 2.4, d - 3.35), q[UPPER_HALL].slot);
    add(f, MASTER_BEDROOM, v.box(a - m, y, m, d), q[MASTER_BEDROOM].slot);
    add(f, BEDROOM_2, v.box(sx + 2.55, y, b2, d), q[BEDROOM_2].slot);
    add(f, CLOSET, a < 4. ? v.box(sx + 2.55 + b2 + I, y, b - b2 - I, d) : v.box(0, y, a - m - I, d));
    add(f, BATHROOM, v.box(tx, 0, 3.1, band), q[BATHROOM].slot);
    add(f, UPPER_HALL, v.box(px, 0, 1.2, band)); // short, unfurnished terrace passage
    double lo = std::min(tx, px) - I, hi = std::max(tx + 3.1, px + 1.2) + I;
    add(f, FLEX, v.box(0, 0, lo, band));
    add(f, FLEX, v.box(hi, 0, W - hi, band));
    f.landing = g.landing;
    mst(f, true, f.rooms[6].x);
    diagnostics(f, q);
}

bool valid(const House &h) {
    auto outer = h.floor[0].outer, top = h.floor[1].outer;
    const auto &g = h.floor[0];
    const auto &u = h.floor[1];
    if (g.rooms.empty() || u.rooms.empty() || g.doors.empty() || u.doors.empty() ||
        !legal({outer.w, outer.d, top.d, g.doors[0].x}) || !eq(top.w, outer.w) || !eq(y1(top), y1(outer)) ||
        !eq(y0(h.terrace), y0(outer)) || !eq(y1(h.terrace), y0(top)) || !eq(h.terrace.w, outer.w) ||
        g.rooms[0].rect() != u.rooms[0].rect() || h.core.x != g.rooms[0].x || h.core.y != g.rooms[0].y ||
        h.core.nx != 0 || h.core.ny != -1 || g.landing != u.landing)
        return false;
    for (int level = 0; level < 2; level++) {
        const auto &f = h.floor[level];
        auto n = static_cast<int>(f.rooms.size());
        if ((level ? n != 9 : (n != 7 && n != 8)) || static_cast<int>(f.doors.size()) != n ||
            f.rooms[0].type != STAIRWELL || !eq(f.rooms[0].w, 2.4) || !eq(f.rooms[0].d, 3.2) ||
            !eq(f.landing.x, h.core.x) || !eq(f.landing.y, h.core.y - 2.35) || !eq(f.landing.w, 2.4) ||
            !eq(f.landing.d, 1.2) || !contains(f.rooms[1].rect(), f.landing))
            return false;
        std::array<int, 12> kinds{}, degree{};
        double net = 0, hall = 0;
        Rect inside{f.outer.x, f.outer.y, f.outer.w - .4, f.outer.d - .4};
        for (int i = 0; i < n; ++i) {
            auto r = f.rooms[i];
            auto a = r.rect();
            if (r.type < 0 || r.type > 11 || !contains(inside, a) || !(r.w >= 1.2 - eps && r.d >= 1.2 - eps))
                return false;
            double area = r.w * r.d;
            net += area;
            ++kinds[r.type];
            switch (r.type) {
            case LIVING_DINING:
                if (!in(area, 26, 36) || std::max(a.w / a.d, a.d / a.w) > 1.8 + eps)
                    return false;
                break;
            case KITCHEN:
                if (!in(area, 7, 10))
                    return false;
                break;
            case POWDER_BATH:
                if (!in(area, 4.5, 6))
                    return false;
                break;
            case FOYER:
                if (area > 4.5 + eps)
                    return false;
                break;
            case MASTER_BEDROOM:
                if (!in(area, 14, 18))
                    return false;
                break;
            case BEDROOM_2:
                if (!in(area, 10, 14))
                    return false;
                break;
            case BATHROOM:
                if (!in(area, 5, 7))
                    return false;
                break;
            case UPPER_HALL:
                hall += area;
                if (std::max(a.w, a.d) > 3.5 + eps)
                    return false;
                break;
            default:
                break;
            }
            for (int j = 0; j < i; j++) {
                auto b = f.rooms[j].rect();
                if (std::min(x1(a), x1(b)) - std::max(x0(a), x0(b)) > -I + eps &&
                    std::min(y1(a), y1(b)) - std::max(y0(a), y0(b)) > -I + eps)
                    return false;
            }
        }
        if (!in(net, level ? 65 : 85, level ? 80 : 105) || kinds[STAIRWELL] != 1)
            return false;
        if (level) {
            if (f.rooms[1].type != UPPER_HALL || f.rooms[6].type != UPPER_HALL ||
                kinds[MASTER_BEDROOM] != 1 || kinds[BEDROOM_2] != 1 || kinds[BATHROOM] != 1 ||
                kinds[UPPER_HALL] != 2 || hall > 6 + eps ||
                y1(f.rooms[1].rect()) - y0(f.rooms[6].rect()) > 3.5 + eps)
                return false;
        } else if (f.rooms[1].type != LIVING_DINING || kinds[LIVING_DINING] != 1 || kinds[KITCHEN] != 1 ||
                   kinds[POWDER_BATH] != 1)
            return false;
        const auto &front = f.doors[0];
        if (front.a != -1 || front.b != (level ? 6 : 1) || front.b >= n || front.nx != 0 || front.ny != 1 ||
            !eq(front.y, y0(f.outer) + .1) || !(front.width >= .9))
            return false;
        auto v = f.rooms[front.b].rect();
        if (!eq(y0(v), front.y + .1) ||
            !in(front.x, x0(v) + front.width * .5 + .06, x1(v) - front.width * .5 - .06))
            return false;
        ++degree[front.b];
        unsigned reached = 1u << (level ? 0 : 1);
        for (int i = 1; i < n; ++i) {
            const auto &d = f.doors[i];
            if (d.a < 0 || d.b < 0 || d.a >= n || d.b >= n || !(reached & (1u << d.a)) ||
                (reached & (1u << d.b)))
                return false;
            reached |= 1u << d.b;
            ++degree[d.a];
            ++degree[d.b];
            auto e = wall(f.rooms[d.a].rect(), f.rooms[d.b].rect());
            if (preference(f.rooms[d.a], f.rooms[d.b], level != 0) >= 1000 || e.span() < 1.05 - eps ||
                !eq(d.nx, e.nx) || !eq(d.ny, e.ny) || !eq(e.pos, e.nx ? d.x : d.y) || !(d.width >= .89) ||
                !in(e.nx ? d.y : d.x, e.lo + .5 * d.width + .045, e.hi - .5 * d.width - .045))
                return false;
            if ((d.a == 0 || d.b == 0) &&
                (!eq(d.x, h.core.x + (level ? .65 : -.65)) || !eq(d.y, h.core.y - 1.675)))
                return false;
        }
        if (degree[0] != 1)
            return false;
        for (int i = 0; i < n; ++i)
            if (degree[i] > 4 && f.rooms[i].type != UPPER_HALL)
                return false;
    }
    return true;
}
} // namespace omg::home
