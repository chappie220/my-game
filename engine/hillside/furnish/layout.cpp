#include "layout.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <stdexcept>

namespace omg::layout {
namespace {
constexpr double eps = 1e-7, g = .10, rAgent = .26, guard = rAgent + .5 * g;
constexpr int slots = 24, stride = count + 9;
struct V {
    double x{}, y{};
    V operator+(V b) const { return {x + b.x, y + b.y}; }
    V operator-(V b) const { return {x - b.x, y - b.y}; }
    V operator-() const { return {-x, -y}; }
    V operator*(double t) const { return {x * t, y * t}; }
};
constexpr V X{1, 0}, Y{0, 1};
constexpr std::array<V, 4> axes{{X, Y, {-1, 0}, {0, -1}}};
double dot(V a, V b) {
    return a.x * b.x + a.y * b.y;
}
double sq(double a) {
    return a * a;
}
double len2(V a) {
    return dot(a, a);
}
double len(V a) {
    return std::sqrt(len2(a));
}
V right(V f) {
    return {f.y, -f.x};
}
V unit(V a) {
    auto m = len(a);
    return m < eps ? Y : a * (1 / m);
}
V pos(const auto &a) {
    return {a.x, a.y};
}
V front(const Item &a) {
    return {a.fx, a.fy};
}
bool finite(V p) {
    return std::isfinite(p.x) && std::isfinite(p.y);
}

struct Box {
    V p, f;
    double w, d; // half extents
    double ext(V a) const { return std::abs(dot(a, f)) * d + std::abs(dot(a, right(f))) * w; }
    bool contains(Box q) const {
        for (V a : {right(f), f})
            if (std::abs(dot(q.p - p, a)) + q.ext(a) > ext(a) + eps)
                return false;
        return true;
    }
    bool hits(Box q) const {
        for (V a : {right(f), f, right(q.f), q.f})
            if (std::abs(dot(q.p - p, a)) >= ext(a) + q.ext(a) - eps)
                return false;
        return true;
    }
    double dist2(V q) const {
        return sq(std::max(0., std::abs(dot(q - p, f)) - d)) +
               sq(std::max(0., std::abs(dot(q - p, right(f))) - w));
    }
};
Box body(const Item &i) {
    return {pos(i), front(i), i.w * .5, i.d * .5};
}
Box bounds(const Room &r) {
    return {pos(r), Y, r.w * .5, r.d * .5};
}
Box gate(const Door &d) {
    const V n{d.nx, d.ny};
    if (d.stairs && finite({d.reserve_x, d.reserve_y}))
        return {{d.reserve_x, d.reserve_y}, n, 1.2, .6};
    const double m = d.stairs ? .6 : .39;
    return {pos(d) + n * m, n, d.stairs ? std::max(.6, .5 * d.width) : d.width * .5 + .04, m};
}
bool allowed(const Room &r, const Item &i) {
    if (!bounds(r).contains(body(i)))
        return false;
    if (i.h >= r.tall_threshold) {
        const auto b = body(i);
        const auto q = b.p - pos(r);
        const std::array<double, 4> gaps{
            r.w * .5 + q.x - b.ext(X), r.w * .5 - q.x - b.ext(X),
            r.d * .5 + q.y - b.ext(Y), r.d * .5 - q.y - b.ext(Y)};
        for (std::size_t side = 0; side < gaps.size(); ++side)
            if (gaps[side] + eps < r.tall_clearance[side])
                return false;
        // A tall wall-mounted placement must not 'float' in front of a
        // prohibited edge after the model proposal was pushed away from it.
        const auto f = front(i);
        const std::array<V, 4> inward{X, -X, Y, -Y};
        for (std::size_t side = 0; side < gaps.size(); ++side)
            if (dot(f, inward[side]) > .999 && r.tall_clearance[side] > 0.)
                return false;
    }
    for (const auto &d : r.doors)
        if (body(i).hits(gate(d)))
            return false;
    return true;
}
bool blocks(const Item &a, const Item &b) {
    return !a.non_blocking && !b.non_blocking && body(a).hits(body(b));
}
bool good_room(const Room &r) {
    if (r.type < 0 || r.type >= 12 || !finite(pos(r)) || !std::isfinite(r.z) ||
        !(r.w >= .6 && r.d >= .6 && r.w <= 24 && r.d <= 24))
        return false;
    for (auto &d : r.doors)
        if (!finite(pos(d)) || !(d.width > 0 && d.width <= 24) || !(std::abs(sq(d.nx) + sq(d.ny) - 1) < eps))
            return false;
    return true;
}
Item make(const Room &r, int c, V p, V f) {
    auto &a = registry[c];
    return {c, -1, p.x, p.y, r.z, a.w, a.d, a.h, f.x, f.y, a.non_blocking};
}
struct Walk {
    const Room &r;
    int nx, ny;
    V lo;
    std::pmr::vector<unsigned char> mask;
    std::pmr::vector<int> queue;
    explicit Walk(const Room &a, std::pmr::memory_resource *memory = std::pmr::get_default_resource())
        : r(a), nx(int(std::ceil(r.w / g))), ny(int(std::ceil(r.d / g))),
          lo{r.x - .5 * nx * g, r.y - .5 * ny * g}, mask(nx * ny, memory), queue(nx * ny, memory) {}
    int ix(double x) const { return std::clamp(int((x - lo.x) / g), 0, nx - 1); }
    int iy(double y) const { return std::clamp(int((y - lo.y) / g), 0, ny - 1); }
    V point(int i) const { return lo + V{(i % nx + .5) * g, (i / nx + .5) * g}; }
    int threshold(const Door &d) const {
        V v = pos(d) + V{d.nx, d.ny} * .44;
        return iy(v.y) * nx + ix(v.x);
    }
    Validation check(std::span<const Item> items) {
        // Any point of one four-neighbour edge lies <=5 cm from an endpoint.
        // Inflate by that much beyond the body radius to cover the sweep.
        for (int i = 0; i < nx * ny; i++) {
            V d = point(i) - pos(r);
            mask[i] = (std::abs(d.x) + guard > r.w * .5 + eps || std::abs(d.y) + guard > r.d * .5 + eps);
        }
        for (auto &i : items) {
            if (i.non_blocking)
                continue;
            auto b = body(i);
            int x0 = ix(i.x - b.ext(X) - guard), x1 = ix(i.x + b.ext(X) + guard);
            int y0 = iy(i.y - b.ext(Y) - guard), y1 = iy(i.y + b.ext(Y) + guard);
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++) {
                    int k = y * nx + x;
                    if (b.dist2(point(k)) < guard * guard - eps)
                        mask[k] = 1;
                }
        }
        int n = int(std::count(mask.begin(), mask.end(), 0));
        if (!n)
            return {false, 0, 0, "no walkable floor"};
        int in = r.doors.empty() ? int(std::find(mask.begin(), mask.end(), 0) - mask.begin())
                                 : threshold(r.doors.front());
        int rd = 0, wr = 0;
        auto add = [&](int k) {
            if (!mask[k]) {
                mask[k] = 2;
                queue[wr++] = k;
            }
        };
        add(in);
        while (rd < wr) {
            int i = queue[rd++];
            if (i % nx)
                add(i - 1);
            if ((i + 1) % nx)
                add(i + 1);
            if (i >= nx)
                add(i - nx);
            if (i + nx < nx * ny)
                add(i + nx);
        }
        for (auto &door : r.doors)
            if (mask[threshold(door)] != 2)
                return {false, wr, n, "door path"};
        if (wr < std::min(24, n))
            return {false, wr, n, "isolated entry"};
        return {true, wr, n, {}};
    }
};

// Objects grouped into rigid assemblies are adjusted together. The separating
// axes of a door or another body define an open forbidden interval on the
// permitted translation axis. Take the shortest signed escape, never rotate a
// bedside pair or let the optimiser shear the sofa/TV relation.
struct Pack {
    std::array<Item, 16> a{};
    int n{}, moved{};
    double cost{};
    std::size_t ordinal{};
    std::span<const Item> span() const { return {a.data(), std::size_t(n)}; }
    void add(Item i) { a[n++] = i; }
    void append(const Pack &b) {
        for (auto &i : b.span())
            add(i);
        moved += b.moved;
        cost += b.cost;
    }
    void shift(V v) {
        for (int k = 0; k < n; k++) {
            a[k].x += v.x;
            a[k].y += v.y;
        }
    }
};
bool intersects(const Pack &a, const Pack &b) {
    for (auto &i : a.span())
        for (auto &j : b.span())
            if (blocks(i, j))
                return true;
    return false;
}
// Keep finished furniture clear of the actual jamb and baseboard relief.
// The archive teacher itself is tested against untrimmed room clear spans.
Box trimmed(const Room &r) {
    auto b = bounds(r);
    b.w -= .012;
    b.d -= .012;
    return b;
}
bool admissible(const Room &r, const Pack &p) {
    for (int i = 0; i < p.n; i++) {
        if (!allowed(r, p.a[i]) || !trimmed(r).contains(body(p.a[i])))
            return false;
        for (int j = 0; j < i; j++)
            if (blocks(p.a[i], p.a[j]))
                return false;
    }
    return true;
}
bool move_axis(const Room &r, Pack &p, V axis, const Pack &fixed = {}, double limit = .35) {
    if (admissible(r, p) && !intersects(p, fixed))
        return true;
    const Box room = trimmed(r);
    double lo = -limit, hi = limit;
    struct Interval {
        double a, b;
    };
    std::array<Interval, 384> forbidden{};
    std::size_t size = 0;
    for (auto &i : p.span()) {
        Box a = body(i);
        for (V v : {X, Y}) {
            double m = room.ext(v) - a.ext(v), at = dot(a.p - room.p, v), slope = dot(axis, v);
            if (std::abs(slope) < eps) {
                if (std::abs(at) > m + eps)
                    return false;
                continue;
            }
            double l = (-m - at) / slope, h = (m - at) / slope;
            if (l > h)
                std::swap(l, h);
            lo = std::max(lo, l);
            hi = std::min(hi, h);
            if (lo > hi + eps)
                return false;
        }
        auto cut = [&](Box b) {
            double l = -1e5, h = 1e5;
            for (V v : {a.f, right(a.f), b.f, right(b.f)}) {
                double rSum = a.ext(v) + b.ext(v), at = dot(a.p - b.p, v), slope = dot(axis, v);
                if (std::abs(slope) < eps) {
                    if (std::abs(at) >= rSum - eps)
                        return;
                    continue;
                }
                double u = (-rSum - at) / slope, w = (rSum - at) / slope;
                if (u > w)
                    std::swap(u, w);
                l = std::max(l, u);
                h = std::min(h, w);
                if (l >= h - eps)
                    return;
            }
            if (size < forbidden.size() && l <= hi + eps && h >= lo - eps)
                forbidden[size++] = {l, h};
        };
        for (auto &door : r.doors)
            cut(gate(door));
        if (!i.non_blocking)
            for (auto &j : fixed.span())
                if (!j.non_blocking)
                    cut(body(j));
    }
    double best = limit + 1;
    auto test = [&](double value) {
        if (value < lo - eps || value > hi + eps || std::abs(value) >= std::abs(best))
            return;
        for (std::size_t k = 0; k < size; k++)
            if (value > forbidden[k].a + eps && value < forbidden[k].b - eps)
                return;
        best = value;
    };
    test(lo);
    test(hi);
    test(0);
    for (std::size_t k = 0; k < size; k++) {
        test(forbidden[k].a);
        test(forbidden[k].b);
    }
    if (std::abs(best) > limit + eps)
        return false;
    p.shift(axis * best);
    p.moved += p.n;
    return admissible(r, p) && !intersects(p, fixed);
}

// Stable ordering by original insertion index; std::stable_sort can allocate.
void pack_sort(std::pmr::vector<Pack> &v) {
    for (std::size_t i = 0; i < v.size(); ++i)
        v[i].ordinal = i;
    std::sort(v.begin(), v.end(), [](const Pack &a, const Pack &b) {
        return std::tie(a.cost, a.ordinal) < std::tie(b.cost, b.ordinal);
    });
}
struct Bucket {
    std::array<Item, slots> items{};
    std::size_t n{};
    Item *begin() { return items.data(); }
    Item *end() { return begin() + n; }
    const Item *begin() const { return items.data(); }
    const Item *end() const { return begin() + n; }
    auto size() const { return n; }
    bool empty() const { return n == 0; }
    const Item &operator[](std::size_t i) const { return items[i]; }
    void push_back(Item i) { items[n++] = i; }
};
struct Solver {
    const Room &r;
    Box room;
    Walk flood;
    std::pmr::memory_resource *memory;
    std::pmr::vector<Item> proposals;
    std::array<Bucket, count> bycat;
    Pack best;
    double bestCost = 1e15;
    explicit Solver(const Room &input, std::span<const float> x, std::pmr::memory_resource *scratch)
        : r(input), room(bounds(r)), flood(r,scratch), memory(scratch), proposals(scratch) {
        proposals.reserve(slots);
        if (x.size() != slots * stride || !std::ranges::all_of(x, [](float v) { return std::isfinite(v); }))
            throw std::invalid_argument("expected finite [24,27] home slots");
        for (int k = 0; k < slots; k++) {
            auto row = x.subspan(k * stride, stride);
            if (row.back() < .5f)
                continue;
            int c = int(std::max_element(row.begin(), row.begin() + count) - row.begin());
            V p = room.p + V{row[count] * room.w, row[count + 1] * room.d};
            V f = unit({-row[count + 3], row[count + 4]});
            Item i = make(r, c, p, f);
            i.slot = k;
            proposals.push_back(i);
            bycat[c].push_back(i);
        }
        // Make geometric decisions independent of incoming slot order.
        for (auto &v : bycat)
            std::sort(v.begin(), v.end(), [](auto &a, auto &b) {
                return std::tie(a.x, a.y, a.fx, a.fy, a.slot) < std::tie(b.x, b.y, b.fx, b.fy, b.slot);
            });
    }
    static double distance(const Item &a, const Item &b) {
        return len2(pos(a) - pos(b)) + .8 * (1 - dot(front(a), front(b)));
    }
    // One raw proposal may account for only one output instance. A legal
    // completion without a matching label keeps slot=-1 and is explicitly counted.
    void score(Pack &p) const {
        unsigned used = 0;
        double total = 0;
        for (int k = 0; k < p.n; k++) {
            Item &i = p.a[k];
            double s = 1e90;
            i.slot = -1;
            for (auto &q : bycat[i.cat])
                if (!(used & (1u << q.slot))) {
                    double e = distance(i, q);
                    if (s > e) {
                        s = e;
                        i.slot = q.slot;
                    }
                }
            if (i.slot >= 0) {
                total += std::sqrt(s);
                used |= 1u << i.slot;
            }
        }
        p.cost = total / p.n;
    }
    bool choose(Pack p, double extra = 0.) {
        double cost = p.cost + extra;
        if (cost >= bestCost - eps)
            return false;
        auto coverage = flood.check(p.span());
        if (!coverage.ok || coverage.reached * 100 < coverage.walkable * 94)
            return false;
        if (coverage.reached != coverage.walkable)
            cost += .75 + 5. * (coverage.walkable - coverage.reached) / coverage.walkable;
        if (cost >= bestCost - eps)
            return false;
        best = p;
        bestCost = cost;
        return true;
    }
    V frame(V f, double t, double inward) const { return room.p + right(f) * t + f * (inward - room.ext(f)); }
    // Include exact projections of the network's centres, not just grid anchors.
    template <class F> void offsets(int c, V f, double min, double max, int samples, F apply) const {
        if (max < min - eps)
            return;
        for (auto &q : bycat[c])
            apply(std::clamp(dot(pos(q) - room.p, right(f)), min, std::max(min, max)));
        apply((min + max) * .5);
        for (int k = 0; k <= samples; k++)
            apply(min + (max - min) * k / samples);
    }
    std::pmr::vector<Pack> wall(int c, int steps = 12) const {
        std::pmr::vector<Pack> out(memory);
        auto a = registry[c];
        for (V f : axes) {
            double range = room.ext(right(f)) - a.w / 2 - .015;
            offsets(c, f, -range, range, steps, [&](double t) {
                Pack p;
                p.add(make(r, c, frame(f, t, a.d / 2 + .012), f));
                if (move_axis(r, p, right(f))) {
                    score(p);
                    p.cost += .025 * std::abs(t);
                    out.push_back(p);
                }
            });
        }
        pack_sort(out);
        return out;
    }
    void living();
    void bedroom();
    void fitted();
    void ancillary();
    Result solve();
};

void Solver::living() {
    std::pmr::vector<Pack> seats(memory), meals(memory);
    seats.reserve(8 * 6 * (14 + bycat[sofa].size()));
    meals.reserve(6 * (14 + bycat[dining_table].size()) * (12 + bycat[dining_table].size()));
    // A straight sight line across the same seating bay. Keep the three
    // essential centres collinear even when the table or TV needs repair.
    for (V f : axes) {
        V t = right(f);
        double half = room.ext(t), depth = 2 * room.ext(f);
        for (double sign : {1., -1.}) {
            double left = sign > 0 ? 1.425 : 1.77, other = sign > 0 ? 1.77 : 1.425;
            offsets(sofa, f, -half + left + .01, half - other - .01, 12, [&](double at) {
                double gap = .66;
                if (!bycat[coffee_table].empty() && !bycat[sofa].empty())
                    gap =
                        std::clamp(dot(pos(bycat[coffee_table][0]) - pos(bycat[sofa][0]), f) - .73, .56, .76);
                for (auto [so, tv] : std::array<std::pair<double, double>, 6>{
                         {{.025, .025}, {.84, .025}, {.025, .84}, {.84, .84}, {1.24, .025}, {.025, 1.24}}}) {
                    if (depth - so - tv < 3.24)
                        continue;
                    V back = frame(f, at, so);
                    V tea = back + f * (.90 + gap + .28);
                    V arm = tea + t * (sign * 1.23) + f * .38;
                    Pack p;
                    p.add(make(r, sofa, back + f * .45, f));
                    V tf =
                        (!bycat[coffee_table].empty() && dot(f, front(bycat[coffee_table][0])) < 0) ? -f : f;
                    p.add(make(r, coffee_table, tea, tf));
                    p.add(make(r, tv_console, frame(f, at, depth - tv - .195), -f));
                    p.add(make(r, accent_chair, arm, unit(tea - arm)));
                    p.add(make(r, rug, back + f * 1.56, f));
                    if (!move_axis(r, p, t))
                        continue;
                    score(p);
                    p.cost += .5 * so + 1.9 * tv + .18 * std::abs(depth - so - tv - 4.1);
                    seats.push_back(p);
                }
            });
        }
    }
    // Sample both dining axes. Chairs face their table, never the room wall.
    // Predicted table centres are first-class candidates along each dimension.
    for (V f : {X, Y}) {
        if (!bycat[dining_table].empty() && dot(f, front(bycat[dining_table][0])) < 0)
            f = -f;
        V t = right(f);
        double u = room.ext(t) - .69, v = room.ext(f) - .975;
        int preferred = std::clamp(int(bycat[dining_chair].size()), 2, 4);
        for (int number : {4, 3, 2}) {
            if (number == 3 && preferred != 3)
                continue;
            offsets(dining_table, f, -u, u, 12, [&](double along) {
                offsets(dining_table, t, -v, v, 10, [&](double across) {
                    auto centre = room.p + t * along - f * across;
                    Pack p;
                    p.add(make(r, dining_table, centre, f));
                    for (double side : {1., -1.}) {
                        int n = number == 4 || (number == 3 && side > 0) ? 2 : 1;
                        for (int j = 0; j < n; j++) {
                            V seat = centre + f * (.70 * side) + t * (n == 1 ? 0. : (2 * j - 1) * .31);
                            p.add(make(r, dining_chair, seat, f * (-side)));
                        }
                    }
                    if (!admissible(r, p))
                        return;
                    score(p);
                    // Prefer breathing room behind a dining chair over a
                    // wall-facing table blocking the sole circulation aisle.
                    p.cost +=
                        (number == preferred ? 0. : .13) + .5 * std::max(0., .32 - (v - std::abs(across)));
                    meals.push_back(p);
                });
            });
        }
    }
    pack_sort(seats);
    pack_sort(meals);
    for (auto &a : seats) {
        if (a.cost >= bestCost)
            break;
        for (auto &b : meals) {
            if (a.cost + b.cost >= bestCost)
                break;
            if (intersects(a, b))
                continue;
            V dir = front(a.a[0]), sofaPos = pos(a.a[0]);
            double toTV = dot(pos(a.a[2]) - sofaPos, dir);
            Box view{sofaPos + dir * (toTV * .5), dir, .82, toTV * .5};
            if (std::ranges::any_of(
                    b.span(), [&](auto &i) { return body(i).hits(view) || body(i).hits(body(a.a[4])); }))
                continue;
            Pack p = a;
            p.append(b);
            double shared = 0;
            for (auto &i : b.span())
                for (int j = 0; j < 4; j++)
                    shared += std::max(0., .68 - std::sqrt(body(a.a[j]).dist2(pos(i))));
            choose(p, .26 * shared);
        }
    }
    if (!best.n)
        for (auto &p : seats)
            if (choose(p))
                break;
    if (!best.n)
        for (auto &p : meals)
            if (choose(p))
                break;
}

Box clear(const Item &i, double d) {
    return {pos(i) + front(i) * ((i.d + d) * .5), front(i), i.w * .5, d * .5};
}
bool usable(const Pack &p, double clearance) {
    for (int i = 0; i < p.n; i++) {
        auto c = p.a[i].cat;
        if (c == nightstand || c == plant || c == rug)
            continue;
        for (int j = 0; j < p.n; j++)
            if (j != i && !p.a[j].non_blocking && clear(p.a[i], clearance).hits(body(p.a[j])))
                return false;
    }
    return true;
}
void Solver::bedroom() {
    const int bed = r.type == 5 ? double_bed : single_bed;
    const double w = registry[bed].w, d = registry[bed].d;
    auto closets = wall(wardrobe);
    std::pmr::vector<Pack> beds(memory);
    for (V f : axes) {
        V t = right(f);
        double half = room.ext(t), side = std::min(.12, (half - w * .5 - .44));
        if (side < .014)
            continue;
        double range = half - w * .5 - .44 - side;
        offsets(bed, f, -range, range, 8, [&](double at) {
            V centre = frame(f, at, .012);
            Pack p;
            p.add(make(r, bed, centre + f * (d * .5), f));
            for (double s : {-1., 1.})
                p.add(make(r, nightstand, centre + f * .2 + t * (s * (w * .5 + .215 + side)), f));
            if (!move_axis(r, p, t))
                return;
            score(p);
            p.cost += .25 * std::abs(at);
            beds.push_back(p);
        });
    }
    for (auto &bedroom : beds) {
        for (auto &cab : closets) {
            if (cab.cost + bedroom.cost > bestCost)
                break;
            Pack c = cab;
            if (intersects(bedroom, c) && !move_axis(r, c, right(front(c.a[0])), bedroom))
                continue;
            Pack p = bedroom;
            p.append(c);
            // Ensure wardrobe doors and the foot of the bed can still open.
            if (!usable(p, .42))
                continue;
            double access = std::abs(dot(front(p.a[0]), front(c.a[0])) + 1);
            choose(p, .17 * access);
        }
    }
    if (!best.n)
        for (auto &p : beds)
            choose(p);
}
void Solver::fitted() {
    bool food = r.type == 2, bath = r.type == 7;
    auto first = wall(food ? kitchen_counter : vanity_sink);
    auto second = wall(food ? fridge : toilet);
    auto third = bath ? wall(shower) : std::pmr::vector<Pack>({Pack{}},memory);
    for (auto &a : first)
        for (auto &b : second) {
            if (a.cost + b.cost >= bestCost)
                break;
            if (intersects(a, b))
                continue;
            Pack couple = a;
            couple.append(b);
            if (!usable(couple, .38))
                continue;
            for (auto &c : third) {
                if (a.cost + b.cost + c.cost >= bestCost)
                    break;
                if (intersects(couple, c))
                    continue;
                Pack p = couple;
                p.append(c);
                if (!usable(p, .38))
                    continue;
                double gap = 0;
                for (int i = 0; i < p.n; i++)
                    for (int j = 0; j < i; j++)
                        gap += std::max(0., .42 - std::sqrt(body(p.a[i]).dist2(pos(p.a[j]))));
                choose(p, gap * .3);
            }
        }
    if (!best.n)
        for (auto &a : first)
            for (auto &b : second) {
                if (intersects(a, b))
                    continue;
                Pack p = a;
                p.append(b);
                choose(p);
            }
    if (!best.n)
        for (auto &a : first)
            choose(a);
}
void Solver::ancillary() {
    // Never place anything in a stair shaft, on its landing or inside a door
    // reserve, even when the network predicts a chair in clear circulation.
    if (r.type == 0 || r.type == 8)
        return;
    if (r.type == 4) {
        if (!bycat[plant].empty())
            for (auto &p : wall(plant))
                if (choose(p))
                    break;
        return;
    }
    int main = r.type == 9 ? desk : r.type == 10 ? kitchen_counter : wardrobe;
    for (auto &p : wall(main)) {
        if (r.type == 9) {
            Pack q = p;
            q.add(make(r, dining_chair, pos(q.a[0]) + front(q.a[0]) * .59, -front(q.a[0])));
            if (admissible(r, q)) {
                score(q);
                choose(q);
            }
        } else
            choose(p);
    }
    if (!best.n)
        for (auto &p : wall(r.type == 9 ? desk : wardrobe))
            if (choose(p))
                break;
    if (!best.n)
        for (auto &p : wall(plant))
            if (choose(p))
                break;
}
Result Solver::solve() {
    switch (r.type) {
    case 1:
        living();
        break;
    case 5:
    case 6:
        bedroom();
        break;
    case 2:
    case 3:
    case 7:
        fitted();
        break;
    default:
        ancillary();
        break;
    }
    // Only furnish an extra bedroom desk if it was proposed and it does
    // not reduce access to the bed or wardrobe. Do not force decorative fills.
    if (r.type == 5 && best.n != 0 && !bycat[desk].empty()) {
        for (auto &p : wall(desk)) {
            if (intersects(best, p))
                continue;
            Pack q = best;
            q.append(p);
            if (!usable(q, .36))
                continue;
            if (!bycat[dining_chair].empty()) {
                Pack c;
                c.add(make(r, dining_chair, pos(p.a[0]) + front(p.a[0]) * .59, -front(p.a[0])));
                if (!admissible(r, c) || intersects(q, c))
                    continue;
                score(c);
                q.append(c);
            }
            auto v = flood.check(q.span());
            if (v.ok && v.reached == v.walkable) {
                best = q;
                break;
            }
        }
    }
    if (best.n && r.type != 8 && !bycat[plant].empty() && best.a[0].cat != plant) {
        for (auto &p : wall(plant, 8)) {
            if (intersects(best, p))
                continue;
            bool free = true;
            for (auto &i : best.span())
                if (body(p.a[0]).hits(clear(i, .3)) || body(p.a[0]).hits(body(i)))
                    free = false;
            if (!free)
                continue;
            Pack trial = best;
            trial.append(p);
            auto v = flood.check(trial.span());
            if (v.ok && v.reached == v.walkable) {
                best = trial;
                break;
            }
        }
    }
    // Project only when needed: put a raw proposal back whenever this keeps
    // the assembly coherent and preserves all safe circulation. Fitted joinery
    // keeps its cardinal wall normal. The whole seating/bed axis, both tabletop
    // alignments and the symmetric nightstands remain exact constraints.
    for (int k = 0; k < best.n; k++) {
        auto &i = best.a[k];
        if (i.slot < 0 || i.cat == sofa || i.cat == tv_console || i.cat == nightstand ||
            i.cat == single_bed || i.cat == double_bed || i.cat == dining_table || i.cat == desk)
            continue;
        auto &q = *std::ranges::find_if(proposals, [&](auto &j) { return i.slot == j.slot; });
        if (len2(pos(i) - pos(q)) > .33 * .33)
            continue;
        Pack trial = best;
        auto &t = trial.a[k];
        if (i.cat == plant || i.cat == accent_chair) {
            t = q;
            if (i.cat == accent_chair) {
                V direction = unit(pos(best.a[1]) - pos(t));
                if (dot(direction, front(q)) < .985) {
                    t.fx = direction.x;
                    t.fy = direction.y;
                }
            }
        } else if (i.cat == dining_chair && r.type == 1) {
            if (len2(pos(i) - pos(q)) > .11 * .11 || dot(front(q), front(i)) < .997)
                continue;
            t = q;
        } else if (i.cat == rug) {
            if (len2(pos(q) - pos(i)) > .15 * .15)
                continue;
            t.x = q.x;
            t.y = q.y;
        } else if (i.cat != dining_chair && i.cat != coffee_table) {
            V axis = right(front(i));
            V fitted = pos(i) + axis * dot(axis, pos(q) - pos(i));
            t.x = fitted.x;
            t.y = fitted.y;
        } else
            continue;
        if (!admissible(r, trial) || !core_group(r, trial.span()))
            continue;
        if ((r.type == 2 || r.type == 3 || r.type == 7) && !usable(trial, .38))
            continue;
        if (r.type == 1 && trial.n >= 8) {
            bool nearDining = false;
            for (int j = 0; j < trial.n; j++)
                if ((trial.a[j].cat == dining_chair || trial.a[j].cat == dining_table) &&
                    body(trial.a[4]).hits(body(trial.a[j])))
                    nearDining = true;
            if (nearDining)
                continue;
        }
        auto v = flood.check(trial.span());
        if (v.ok && v.reached == v.walkable)
            best = trial;
    }
    Result result{std::pmr::vector<Item>(memory)};
    result.raw = int(proposals.size());
    result.raw_core = core_group(r, proposals);
    auto has = [&](int c, int minimum = 1) { return int(bycat[c].size()) >= minimum; };
    switch (r.type) {
    case 1:
        result.raw_labels = has(sofa) && has(coffee_table) && has(tv_console) && has(accent_chair) &&
                            has(rug) && has(dining_table) && has(dining_chair, 2);
        break;
    case 2:
        result.raw_labels = has(kitchen_counter) && has(fridge);
        break;
    case 3:
    case 7:
        result.raw_labels = has(vanity_sink) && has(toilet) && (r.type == 3 || has(shower));
        break;
    case 5:
    case 6:
        result.raw_labels = has(r.type == 5 ? double_bed : single_bed) && has(nightstand, 2) && has(wardrobe);
        break;
    default:
        result.raw_labels = result.raw_core;
    }
    result.micro_moved = best.moved;
    for (auto &i : best.span()) {
        if (i.slot >= 0) {
            ++result.kept;
            for (auto &q : proposals)
                if (q.slot == i.slot) {
                    double delta = len(pos(i) - pos(q));
                    result.displacement += delta;
                    result.near_12cm += (delta <= .12);
                    result.raw_exact += (delta < 1e-6 && len2(front(i) - front(q)) < 1e-12);
                }
        } else
            ++result.inserted;
        result.items.push_back(i);
    }
    result.dropped = result.raw - result.kept;
    result.core = core_group(r, result.items);
    return result;
}
} // anonymous namespace

std::array<float, 35> condition(const Room &r) {
    if (!good_room(r))
        throw std::invalid_argument("bad room");
    std::array<float, 35> out{};
    out[0] = float(r.w * .1);
    out[1] = float(r.d * .1);
    out[2] = .285f;
    std::array<Door,4> nearest{};
    std::size_t size=0;
    const auto key=[](const Door &d) { return std::tie(d.x,d.y,d.nx,d.ny); };
    for (auto d : r.doors) {
        if (d.stairs && finite({d.reserve_x, d.reserve_y})) {
            if (d.nx == 0)
                d.x = d.reserve_x;
            else
                d.y = d.reserve_y;
        }
        auto end=nearest.begin()+size;
        auto at=std::upper_bound(nearest.begin(),end,d,[&](const Door &a,const Door &b) {
            return key(a)<key(b);
        });
        if (at==nearest.end()) continue;
        if (size==nearest.size()) --end;
        else ++size;
        std::move_backward(at,end,end+1);
        *at=d;
    }
    int n = 3;
    for (const auto &d : std::span(nearest).first(size)) {
        out[n++] = float((d.x - r.x) / (r.w * .5));
        out[n++] = float((d.y - r.y) / (r.d * .5));
        out[n++] = float(d.nx);
        out[n++] = float(d.ny);
        out[n++] = 1;
    }
    out[23 + r.type] = 1;
    return out;
}
Result decode(const Room &r, std::span<const float> x, std::pmr::memory_resource *memory) {
    if (!good_room(r))
        throw std::invalid_argument("bad room geometry");
    return Solver(r, x, memory).solve();
}
LayoutScore score_projected(const Room &r, const Result &projected, std::pmr::memory_resource *memory) {
    const auto path = Walk(r, memory).check(projected.items);
    double walls = 0., light = 0., access = 0.;
    int solid = 0;
    for (const auto &item : projected.items) {
        if (item.non_blocking) continue;
        ++solid;
        const auto b = body(item);
        const auto c = b.p - pos(r);
        const std::array<double, 4> gaps{r.w*.5+c.x-b.ext(X), r.w*.5-c.x-b.ext(X),
                                        r.d*.5+c.y-b.ext(Y), r.d*.5-c.y-b.ext(Y)};
        const std::array<V,4> inward{X,-X,Y,-Y};
        if (item.cat == wardrobe || item.cat == sofa || item.cat == kitchen_counter ||
            item.cat == fridge || item.cat == double_bed || item.cat == single_bed ||
            item.cat == vanity_sink || item.cat == tv_console) {
            double fit = 0.;
            for (std::size_t k=0; k<gaps.size(); ++k)
                if (r.tall_clearance[k] == 0.)
                    fit = std::max(fit, std::abs(dot(inward[k],b.f)) *
                                             std::max(0., 1. - gaps[k]/.55));
            walls += fit;
        }
        for (std::size_t k=0; k<gaps.size(); ++k)
            if (r.tall_clearance[k] > 0.)
                light += std::clamp((r.tall_clearance[k]+.25-gaps[k])/.85,0.,1.) *
                         std::min(1.,item.h / 1.8);
        for (const auto &door : r.doors) {
            auto hold = gate(door);
            hold.d += .2;
            hold.w += .15;
            access += b.hits(hold) ? 1. : 0.;
        }
    }
    const auto connectivity = path.walkable ? double(path.reached)/path.walkable : 0.;
    const auto circulation = connectivity + (path.ok ? 0. : -2.);
    const auto cohesion = walls + (projected.core ? 3. : 0.);
    const auto clearances = (light + access) / std::max(1,solid);
    const double loss = projected.displacement + .65 * projected.inserted + .22 * projected.dropped;
    return {100. + 8.*cohesion + 22.*circulation - 16.*clearances - 5.*loss, projected.displacement,
            cohesion, clearances, circulation};
}
Validation clearance(const Room &r, std::span<const Item> items) {
    if (!good_room(r))
        return {false, 0, 0, "invalid room"};
    for (const auto &item : items)
        if (!finite(pos(item)) || !(std::abs(len2(front(item)) - 1) < eps) ||
            !(item.w > 0 && item.d > 0 && item.w <= 24 && item.d <= 24 && std::abs(r.x - item.x) <= 24 &&
              std::abs(r.y - item.y) <= 24))
            return {false, 0, 0, "invalid footprint"};
    return Walk(r).check(items);
}
Validation validate(const Room &r, std::span<const Item> items) {
    if (!good_room(r))
        return {false, 0, 0, "invalid room"};
    if (r.type == 0 && !items.empty())
        return {false, 0, 0, "stairway intrusion"};
    for (std::size_t i = 0; i < items.size(); i++) {
        auto &a = items[i];
        if (a.cat < 0 || a.cat >= count || !finite(pos(a)) || !(std::abs(a.z - r.z) < eps) ||
            !(std::abs(len2(front(a)) - 1) < eps))
            return {false, 0, 0, "invalid pose"};
        auto &m = registry[a.cat];
        if (a.non_blocking != m.non_blocking ||
            !(std::abs(a.w - m.w) < eps && std::abs(a.h - m.h) < eps && std::abs(a.d - m.d) < eps))
            return {false, 0, 0, "registry mismatch"};
        if (!allowed(r, a))
            return {false, 0, 0, "door/room bounds"};
        for (std::size_t j = 0; j < i; j++)
            if (blocks(a, items[j]))
                return {false, 0, 0, "solid OBB overlap"};
    }
    return Walk(r).check(items);
}

bool core_group(const Room &r, std::span<const Item> items) {
    auto first = [&](int c) -> const Item * {
        for (auto &i : items)
            if (i.cat == c)
                return &i;
        return nullptr;
    };
    auto num = [&](int c) { return std::ranges::count_if(items, [&](auto &i) { return i.cat == c; }); };
    if (r.type == 1) {
        auto s = first(sofa), t = first(coffee_table), v = first(tv_console), c = first(accent_chair),
             m = first(rug), d = first(dining_table);
        if (!s || !t || !v || !c || !m || !d || num(dining_chair) < 2 || num(dining_chair) > 4)
            return false;
        V f = front(*s), side = right(f), diff = pos(*t) - pos(*s);
        double gap = dot(diff, f) - (s->d + t->d) * .5;
        if (gap < .55 - eps || gap > .85 + eps || std::abs(dot(diff, side)) > .18 ||
            std::abs(dot(f, front(*t))) < .97 || dot(f, front(*v)) > -.97 ||
            std::abs(dot(pos(*v) - pos(*s), side)) > .25 || dot(pos(*v) - pos(*t), f) < .7 ||
            dot(front(*c), unit(pos(*t) - pos(*c))) < .92 || !body(*m).contains(body(*t)) ||
            !body(*m).hits(body(*s)) || !body(*m).hits(body(*c)))
            return false;
        for (auto &i : items)
            if (i.cat == dining_chair &&
                (dot(front(i), unit(pos(*d) - pos(i))) < .8 || len(pos(*d) - pos(i)) > 1.05))
                return false;
        return true;
    }
    if (r.type == 5 || r.type == 6) {
        int id = r.type == 5 ? double_bed : single_bed;
        auto bed = first(id), ward = first(wardrobe);
        if (!bed || !ward || num(double_bed) + num(single_bed) != 1 || num(nightstand) != 2)
            return false;
        V f = front(*bed), t = right(f);
        double offset = 0;
        for (auto &i : items)
            if (i.cat == nightstand) {
                const V v = pos(i) - pos(*bed);
                if (std::abs(dot(v, t)) < bed->w * .5 + .20 || std::abs(dot(v, t)) > bed->w * .5 + .50 ||
                    std::abs(dot(v, f) + bed->d * .5 - .20) > .12 || dot(f, front(i)) < .95)
                    return false;
                offset += dot(v, t);
            }
        double depth = bounds(r).ext(f) + dot(pos(*bed) - pos(r), f) - bed->d * .5;
        V wf = front(*ward);
        double closet = bounds(r).ext(wf) + dot(pos(*ward) - pos(r), wf) - ward->d * .5;
        return std::abs(offset) < .10 && std::abs(depth) < .10 && std::abs(closet) < .10;
    }
    if (r.type == 2)
        return first(kitchen_counter) && first(fridge);
    if (r.type == 3 || r.type == 7)
        return first(vanity_sink) && first(toilet) && (r.type == 3 || first(shower));
    return r.type != 0 || items.empty();
}
} // namespace omg::layout
