// Independent C++23 implementation. Z is up. Negative is solid.
#include "sdf_dc.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>
#include <utility>

namespace omg::sdf {
Vec operator+(Vec a, Vec b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
Vec operator-(Vec a, Vec b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
Vec operator*(Vec a, double s) {
    return {a.x * s, a.y * s, a.z * s};
}
Vec operator/(Vec a, double s) {
    return {a.x / s, a.y / s, a.z / s};
}
double dot(Vec a, Vec b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
Vec cross(Vec a, Vec b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
namespace {
double length(Vec a) {
    return std::hypot(a.x, a.y, a.z);
}
bool finite(Vec a) {
    return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}
void require(bool ok, const char *what) {
    if (!ok)
        throw std::invalid_argument(what);
}
} // namespace
Vec unit(Vec a) {
    const double m = length(a);
    require(std::isfinite(m) && m > 0, "zero or nonfinite normal");
    return a / m;
}
Rotation Rotation::around_z(double t) {
    const double c = std::cos(t), s = std::sin(t);
    return {{{{c, s, 0}, {-s, c, 0}, {0, 0, 1}}}};
}
Vec Rotation::to_local(Vec p) const {
    return {dot(column[0], p), dot(column[1], p), dot(column[2], p)};
}
Vec Rotation::to_world(Vec p) const {
    return column[0] * p.x + column[1] * p.y + column[2] * p.z;
}
Vec Grid::world(Key p) const {
    return origin + Vec{double(p.x), double(p.y), double(p.z)} * voxel;
}

Field::Field(std::function<double(Vec)> terrain, std::vector<Obb> operations)
    : terrain_(std::move(terrain)), ops_(std::move(operations)) {
    require(bool(terrain_) && ops_.size() <= UINT32_MAX, "invalid terrain or source count");
    sequence_.resize(ops_.size());
    std::iota(sequence_.begin(), sequence_.end(), 0u);
    for (const Obb &b : ops_) {
        require(finite(b.center) && finite(b.half_extents) &&
                    std::min({b.half_extents.x, b.half_extents.y, b.half_extents.z}) > 0,
                "OBB requires finite center and positive half extents");
        require(b.k >= 0 && std::isfinite(b.k), "invalid smoothing radius");
        require(b.operation == Operation::SHARP_SUBTRACT || b.operation == Operation::SMOOTH_UNION,
                "invalid CSG operation");
        const auto &a = b.rotation.column;
        for (Vec v : a)
            require(std::abs(dot(v, v) - 1) < 1e-8, "rotation column not unit");
        require(length(cross(a[0], a[1]) - a[2]) < 1e-8 && std::abs(dot(a[0], a[1])) < 1e-8,
                "invalid rotation basis");
    }
}
Field Field::architecture(std::function<double(Vec)> terrain, std::vector<Obb> operations) {
    Field result(std::move(terrain), std::move(operations));
    std::stable_partition(result.sequence_.begin(), result.sequence_.end(),
                          [&](auto i) { return result.ops_[i].operation == Operation::SMOOTH_UNION; });
    return result;
}
namespace {
struct BoxDistance {
    Vec local, q, outside;
    int face = 0;
    double distance;
    BoxDistance(const Obb &box, Vec p) : local(box.rotation.to_local(p - box.center)) {
        for (int a = 0; a < 3; ++a) {
            q[a] = std::abs(local[a]) - box.half_extents[a];
            outside[a] = std::copysign(std::max(0., q[a]), local[a]);
            if (q[a] > q[face])
                face = a;
        }
        distance = length(outside) + std::min(0., q[face]);
    }
    Vec normal(const Obb &box, bool sharp) const {
        if (!sharp && q[face] > 0)
            return box.rotation.to_world(unit(outside));
        // At an exact tie select the first nearest face, never average wall normals.
        return box.rotation.column[face] * std::copysign(1., local[face]);
    }
};
} // namespace
Field::Evaluation Field::evaluate(Vec p, double h, bool derivative) const {
    require(finite(p), "invalid sample coordinate");
    Sample s{terrain_(p), 0, false};
    require(std::isfinite(s.distance), "nonfinite terrain sample");
    // Delay the six terrain probes. An OBB cut discards all earlier derivatives.
    double terrain_weight = 1;
    Vec g{};
    for (const auto i : sequence_) {
        const auto &b = ops_[i];
        const BoxDistance box(b, p);
        const auto id = static_cast<std::uint32_t>(i + 1);
        const double a = s.distance, d = box.distance;
        if (b.operation == Operation::SHARP_SUBTRACT) {
            if (-d >= a) {
                s = {-d, id, false};
                terrain_weight = 0;
                if (derivative)
                    g = box.normal(b, true) * -1;
            }
            continue;
        }
        // Polynomial smin; w is the exact partial derivative with respect to d.
        if (d - a >= b.k)
            continue;
        if (a - d >= b.k) {
            s = {d, id, false};
            terrain_weight = 0;
            if (derivative)
                g = box.normal(b, false);
            continue;
        }
        const double w = 0.5 + 0.5 * ((a - d) / b.k); // k=0 handled by branches above
        s = {std::lerp(a, d, w) - b.k * w * (1 - w), w >= 0.5 ? id : s.source_id, true};
        terrain_weight *= 1 - w;
        if (derivative)
            g = g * (1 - w) + box.normal(b, false) * w;
    }
    if (derivative && terrain_weight > 0) {
        for (int a = 0; a < 3; ++a) {
            Vec l = p, r = p;
            l[a] -= h;
            r[a] += h;
            require(r[a] > l[a], "gradient step is below coordinate precision");
            g[a] += terrain_weight * ((terrain_(r) - terrain_(l)) / (r[a] - l[a]));
        }
    }
    return {s, g};
}
Sample Field::sample(Vec p) const {
    return evaluate(p, 0, false).s;
}
Vec Field::gradient(Vec p, double step) const {
    require(step > 0 && std::isfinite(step), "invalid gradient step");
    return unit(evaluate(p, step, true).g);
}

bool Field::sharp_hit(Vec candidate, Vec a, Vec b, Hermite &out) const {
    // A secant spanning the crease of max(terrain,-box) is not the root
    // of either branch. Snap only to a *validated* analytic zero inside
    // the bracket. A buried OBB or an intersecting box must not win.
    if (ops_.empty())
        return false;
    for (Vec hint : {candidate, a, b}) {
        const Sample s = sample(hint);
        if (s.source_id == 0 || s.mixed)
            continue;
        const Obb &box = ops_[s.source_id - 1];
        if (box.operation != Operation::SHARP_SUBTRACT)
            continue;
        const BoxDistance d(box, hint);
        const Vec n = d.normal(box, true);
        const double h = box.half_extents[d.face];
        const double denom = dot(b - a, n);
        Vec p = candidate;
        if (denom != 0) {
            const double t = (h - dot(a - box.center, n)) / denom;
            if (t < 0 || t > 1)
                continue;
            p = a + (b - a) * t;
        } else if (a.x != b.x || a.y != b.y || a.z != b.z)
            continue;
        const Sample resolved = sample(p);
        const double tol = 64 * std::numeric_limits<double>::epsilon() *
                           std::max({1., h, std::abs(p.x), std::abs(p.y), std::abs(p.z)});
        if (!resolved.mixed && resolved.source_id == s.source_id && std::abs(resolved.distance) <= tol &&
            std::abs(dot(p - box.center, n) - h) <= tol) {
            out = {p, n * -1, true};
            return true;
        }
    }
    return false;
}

namespace {
// Incrementally triangularize the augmented system with Givens rotations.
// No A^T A: in particular, the condition number isn't squared on gentle slopes.
struct Triangular {
    double r[3][4]{};
    void append(std::array<double, 4> row, int dim) {
        for (int j = 0; j < dim; ++j) {
            if (row[j] == 0)
                continue;
            double hyp = std::hypot(r[j][j], row[j]);
            double c = r[j][j] / hyp, s = row[j] / hyp;
            for (int k = j; k <= dim; ++k) {
                double x = r[j][k], y = row[k];
                r[j][k] = c * x + s * y;
                row[k] = c * y - s * x;
            }
        }
    }
    Vec back_sub(int dim) const {
        Vec ret;
        for (int j = dim - 1; j >= 0; --j) {
            double y = r[j][dim];
            for (int k = j + 1; k < dim; ++k)
                y -= r[j][k] * ret[k];
            ret[j] = y / r[j][j];
        }
        return ret;
    }
};
} // namespace
Vec solve_qef(std::span<const Hermite> hs, Vec lo, Vec hi) {
    require(!hs.empty() && finite(lo) && finite(hi), "invalid QEF input");
    for (int a = 0; a < 3; ++a)
        require(lo[a] <= hi[a], "invalid cell bounds");
    Vec sum{};
    bool curved = false;
    for (auto &h : hs) {
        require(finite(h.p) && finite(h.n) && dot(h.n, h.n) > 0, "invalid Hermite plane");
        sum = sum + (h.p - lo);
        if (std::abs(dot(h.n, hs[0].n)) < 0.8)
            curved = true;
    }
    const Vec ref = lo + sum / double(hs.size());
    // Coplanar patches need a stronger tangential prior than sharp corners.
    // Mixed fits retain a small mass-point prior along the feature line.
    // This suppresses sliver flips without softening a pure OBB corner.
    const auto nsharp = std::count_if(hs.begin(), hs.end(), [](auto &h) { return h.sharp; });
    const bool mixed = nsharp > 0 && std::size_t(nsharp) < hs.size();
    const double penalty = double(hs.size()) * (curved ? (mixed ? .01 : 1e-8) : 6e-4);
    const double regularizer = std::sqrt(penalty);
    // A mixed cell can see two disjoint surface patches whose supporting
    // planes intersect just outside the cell. Weight verified cuts above
    // tangents; never turn a terrain plane into a hard constraint by angle.
    const auto priority = [](const Hermite &h) { return h.sharp ? 128. : 1.; };
    Vec low = lo - ref, high = hi - ref;
    // A single analytic plane may sit beside a soft tangent whose solution
    // is outside the cell. Two neighboring fits collapsing to their shared
    // bound can invert the adjacent thin quad. Keep a small interior margin
    // toward the centroid of the *coplanar hard hits*, a feasible point
    // on that plane. Do not move multi-plane corners or pure terrain.
    Vec hard_center{}, nh{};
    std::size_t nhits = 0;
    bool coplanar = true;
    for (auto &hit : hs)
        if (hit.sharp) {
            if (nhits && dot(hit.n, nh) < 1 - 1e-10)
                coplanar = false;
            hard_center = hard_center + (hit.p - ref);
            nh = hit.n;
            ++nhits;
        }
    if (coplanar && nhits > 0 && nhits < hs.size()) {
        hard_center = hard_center / double(nhits);
        constexpr double guard = .025;
        low = low + (hard_center - low) * guard;
        high = high + (hard_center - high) * guard;
    }
    double best = std::numeric_limits<double>::infinity();
    Vec answer{};
    // Box-constrained minimum: free, fixed low, fixed high for each coordinate.
    // If the unconstrained minimum is feasible, no boundary can improve it.
    for (int mask = 0; mask < 27; ++mask) {
        Vec p;
        int index[3]{}, n = 0;
        for (int a = 0, m = mask; a < 3; ++a, m /= 3) {
            if (m % 3 == 0)
                index[n++] = a;
            else
                p[a] = (m % 3 == 1 ? low : high)[a];
        }
        Triangular qr;
        if (n > 0) {
            for (auto &h : hs) {
                std::array<double, 4> row{};
                for (int k = 0; k < n; ++k)
                    row[k] = h.n[index[k]];
                row[n] = dot(h.n, (h.p - ref) - p);
                for (int k = 0; k <= n; ++k)
                    row[k] *= priority(h);
                qr.append(row, n);
            }
            for (int k = 0; k < n; ++k) {
                std::array<double, 4> row{};
                row[k] = regularizer;
                qr.append(row, n);
            }
            auto free = qr.back_sub(n);
            for (int k = 0; k < n; ++k)
                p[index[k]] = free[k];
        }
        if (p.x < low.x || p.x > high.x || p.y < low.y || p.y > high.y || p.z < low.z || p.z > high.z)
            continue;
        double e = penalty * dot(p, p);
        for (auto &h : hs) {
            const double d = priority(h) * dot(h.n, p - (h.p - ref));
            e += d * d;
        }
        if (e < best) {
            best = e;
            answer = ref + p;
            if (mask == 0)
                break;
        }
    }
    require(std::isfinite(best), "no finite QEF solution");
    for (int a = 0; a < 3; ++a)
        answer[a] = std::clamp(answer[a], lo[a], hi[a]);
    return answer;
}

namespace {
using Id = std::uint32_t;
constexpr Id absent = UINT32_MAX;
constexpr int bit(int axis) {
    return 1 << axis;
}
Key offset(Key p, int a, int s = 1) {
    p[a] += s;
    return p;
}
Key corner(Key p, int mask) {
    for (int a = 0; a < 3; ++a)
        if (mask & bit(a))
            ++p[a];
    return p;
}
int edge_no(int axis, int mask) {
    return 4 * axis + int(bool(mask & bit((axis + 1) % 3))) + 2 * int(bool(mask & bit((axis + 2) % 3)));
}
bool changes(Sample a, Sample b) {
    return (a.distance < 0) != (b.distance < 0);
}
struct Tile {
    const Field &field;
    Grid grid;
    Key base;
    std::vector<Sample> data;
    // Core cache is exactly 33^3. Only negative halo cells needed by owned
    // crossing edges are evaluated outside it; no duplicate faces are emitted.
    Tile(const Field &f, Grid g, Key k) : field(f), grid(g), base(), data(points * points * points) {
        for (int a = 0; a < 3; ++a) {
            require(k[a] > INT64_MIN / cells && k[a] < INT64_MAX / cells, "chunk key too large");
            base[a] = k[a] * cells;
        }
        std::size_t i = 0;
        for (int z = 0; z < points; ++z)
            for (int y = 0; y < points; ++y)
                for (int x = 0; x < points; ++x)
                    data[i++] = field.sample(grid.world({base.x + x, base.y + y, base.z + z}));
    }
    Sample at(Key p) const {
        auto x = p.x - base.x, y = p.y - base.y, z = p.z - base.z;
        if (x < 0 || x >= points || y < 0 || y >= points || z < 0 || z >= points)
            return field.sample(grid.world(p));
        return data[std::size_t((z * points + y) * points + x)];
    }
};
Hermite intersect(const Tile &t, Vec a, Vec b, double fa, double fb) {
    auto secant = [&] {
        const double f = std::clamp(fa / (fa - fb), 0., 1.);
        return a + (b - a) * f;
    };
    auto refine = [&](Vec m) {
        double fm = t.field.sample(m).distance;
        if ((fm < 0) == (fa < 0)) {
            a = m;
            fa = fm;
        } else {
            b = m;
            fb = fm;
        }
    };
    refine(secant());
    for (int i = 0; i < 4; ++i)
        refine(a + (b - a) * .5);
    const Vec x = secant();
    Hermite plane;
    if (t.field.sharp_hit(x, a, b, plane))
        return plane;
    // The final point, not either endpoint, decides the derivative's source.
    return {x, t.field.gradient(x, t.grid.voxel / 64)};
}

struct Builder {
    Grid grid;
    Mesh m;
    using Ports = std::array<Id, 24>;
    struct Crossings {
        std::array<Hermite, 2> points{};
        int count = 0;
    };
    std::map<Key, Ports> mapping;
    std::map<std::pair<Key, int>, Crossings> hits;

    const Crossings &edge(const Tile &t, Key p, int axis) {
        static const Crossings empty{};
        const Key q = offset(p, axis);
        const Sample s = t.at(p), u = t.at(q);
        if (!changes(s, u) &&
            (s.distance < 0 || s.source_id == u.source_id || s.distance + u.distance >= grid.voxel))
            return empty;
        auto [it, created] = hits.try_emplace({p, axis});
        auto &e = it->second;
        if (!created)
            return e;
        const Vec a = grid.world(p), b = grid.world(q);
        if (changes(s, u)) {
            e.points[0] = intersect(t, a, b, s.distance, u.distance);
            e.count = 1;
            return e;
        }
        // Two air corners can straddle an underlying solid sliver near
        // max(terrain,-box). Require a solid witness on an incident face
        // for each transverse axis; otherwise no stable patch can continue
        // the sliver. This targets cut/substrate transitions, not general
        // sub-voxel recovery or an arbitrary number of edge roots.
        int supported = 0, face = 0;
        for (int j = 0; j < 3; ++j)
            if (j != axis)
                for (int side : {-1, 1}) {
                    if (t.at(offset(p, j, side)).distance < 0 || t.at(offset(q, j, side)).distance < 0) {
                        ++supported;
                        face |= bit(j);
                    }
                }
        if (supported < 2 || (face & (face - 1)) == 0)
            return e;
        double l = 0, r = 1;
        for (int k = 0; k < 12; ++k) {
            const double f = (l + r) * .5;
            const Vec x = a + (b - a) * f;
            const auto middle = t.field.sample(x);
            if (middle.distance < -grid.voxel * 1e-8) {
                auto h0 = intersect(t, a, x, s.distance, middle.distance);
                auto h1 = intersect(t, x, b, middle.distance, u.distance);
                if (h0.sharp != h1.sharp) {
                    e.points = {h0, h1};
                    e.count = 2;
                }
                break;
            }
            if (middle.source_id == s.source_id)
                l = f;
            else
                r = f;
        }
        return e;
    }
    const Ports &cell(const Tile &t, Key p) {
        auto [it, fresh] = mapping.try_emplace(p);
        Ports &result = it->second;
        if (!fresh)
            return result;
        result.fill(absent);
        std::array<Sample, 8> s;
        std::array<const Hermite *, 24> h{};
        for (int i = 0; i < 8; ++i)
            s[i] = t.at(corner(p, i));
        for (int a = 0; a < 3; ++a)
            for (int i = 0; i < 8; ++i) {
                if (i & bit(a))
                    continue;
                const auto &e = edge(t, corner(p, i), a);
                for (int k = 0; k < e.count; ++k)
                    h[edge_no(a, i) + 12 * k] = &e.points[k];
            }
        // A cell can contain disconnected sheets. Pair intersections on each
        // face using its *world* center so both owners resolve a saddle alike.
        std::array<int, 24> label{};
        std::iota(label.begin(), label.end(), 0);
        auto join = [&](int u, int v) {
            const int from = label[v], to = label[u];
            for (int &l : label)
                if (l == from)
                    l = to;
        };
        for (int a = 0; a < 3; ++a)
            for (int side = 0; side < 2; ++side) {
                int u = (a + 1) % 3, v = (a + 2) % 3, base = side * bit(a);
                int ring[]{edge_no(u, base), edge_no(v, base | bit(u)), edge_no(u, base | bit(v)),
                           edge_no(v, base)};
                int active[8]{}, n = 0;
                bool doubled = false;
                for (int k = 0; k < 4; ++k) {
                    const int e = ring[k];
                    if (h[e + 12]) {
                        doubled = true;
                        active[n++] = e + (k < 2 ? 0 : 12);
                        active[n++] = e + (k < 2 ? 12 : 0);
                    } else if (h[e])
                        active[n++] = e;
                }
                if (n == 2)
                    join(active[0], active[1]);
                if (n >= 4) {
                    int phase = 0;
                    if (doubled) {
                        // Follow the two surfaces through a face instead of
                        // joining the two crossings on the same primal edge.
                        auto score = [&](int first) {
                            double err = 0;
                            for (int k = first; k < n; k += 2) {
                                int lhs = active[k], rhs = active[(k + 1) % n];
                                err += (lhs % 12 == rhs % 12 ? 10. : 0.) +
                                       (h[lhs]->sharp != h[rhs]->sharp ? 2. : 0.) + 1 -
                                       dot(h[lhs]->n, h[rhs]->n);
                            }
                            return err;
                        };
                        phase = score(0) <= score(1) ? 0 : 1;
                    } else {
                        const Vec l = grid.world(corner(p, base));
                        const Vec r = grid.world(corner(p, base | bit(u) | bit(v)));
                        phase = ((t.field.sample(l + (r - l) * .5).distance < 0) == (s[base].distance < 0))
                                    ? 0
                                    : 1;
                    }
                    for (int k = phase; k < n; k += 2)
                        join(active[k], active[(k + 1) % n]);
                }
            }
        std::uint8_t sheet = 0;
        const Vec lo = grid.world(p), hi = grid.world(corner(p, 7));
        for (int i = 0; i < 24; ++i)
            if (h[i] && result[i] == absent) {
                std::array<Hermite, 24> planes{};
                int n = 0;
                require(m.vertices.size() < absent, "too many mesh vertices");
                for (int j = i; j < 24; ++j)
                    if (h[j] && label[j] == label[i]) {
                        result[j] = static_cast<Id>(m.vertices.size());
                        planes[n++] = *h[j];
                    }
                const auto pos = solve_qef(std::span{planes}.first(n), lo, hi);
                m.vertices.push_back({p, pos, sheet++});
            }
        return result;
    }
    void polygon(const Tile &t, Key p, int a, bool starts_in_rock, int slot) {
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        std::array<Id, 4> ring{};
        // Adjacent cell bases in +axis cyclic order. The corresponding corner
        // bits identify the same physical Hermite sample in all four cells.
        int i = 0;
        for (int mask : {bit(u) | bit(v), bit(v), 0, bit(u)}) {
            Key b = p;
            if (mask & bit(u))
                --b[u];
            if (mask & bit(v))
                --b[v];
            ring[i] = cell(t, b)[edge_no(a, mask) + 12 * slot];
            if (ring[i++] == absent)
                throw std::logic_error("missing cell crossing");
        }
        if (edge(t, p, a).count == 2) {
            int split = 0, only = -1;
            int k = 0;
            for (int mask : {bit(u) | bit(v), bit(v), 0, bit(u)}) {
                Key b = p;
                if (mask & bit(u))
                    --b[u];
                if (mask & bit(v))
                    --b[v];
                if (cell(t, b)[edge_no(a, mask) + 12 * (1 - slot)] != ring[k]) {
                    ++split;
                    only = k;
                }
                ++k;
            }
            // At the tip of a thin sheet, the reverse quad may coincide
            // at three corners. Keep just the two distinct triangles (one
            // per traversal) and never emit the shared opposite cap twice.
            if (!split)
                return;
            if (split == 1) {
                std::array<Id, 3> tri = {ring[only], ring[(only + 1) % 4], ring[(only + 3) % 4]};
                if (!starts_in_rock)
                    std::swap(tri[1], tri[2]);
                if (!slot)
                    ++m.quads;
                const auto pos = [&](int index) { return m.vertices[tri[index]].p; };
                if (length(cross(pos(1) - pos(0), pos(2) - pos(0))) == 0)
                    ++m.degenerate_faces;
                else
                    m.faces.push_back({tri});
                return;
            }
        }
        if (!starts_in_rock)
            std::swap(ring[1], ring[3]);
        const Vec normal = edge(t, p, a).points[slot].n;
        auto area = [&](int j) {
            const Vec r = m.vertices[ring[j]].p;
            return cross(m.vertices[ring[(j + 1) % 4]].p - r, m.vertices[ring[(j + 2) % 4]].p - r);
        };
        // Prefer the diagonal whose worse triangle has larger projected area.
        auto score = [&](int j) { return std::min(dot(area(j), normal), dot(area(j + 2), normal)); };
        int start = score(1) > score(0) ? 1 : 0;
        ++m.quads;
        for (int j : {start, start + 2}) {
            if (length(area(j)) == 0) {
                ++m.degenerate_faces;
                continue;
            }
            m.faces.push_back({{ring[j], ring[(j + 1) % 4], ring[(j + 2) % 4]}});
        }
    }
    void append(const Tile &t) {
        for (int z = 0; z < cells; ++z)
            for (int y = 0; y < cells; ++y)
                for (int x = 0; x < cells; ++x) {
                    const Key p{t.base.x + x, t.base.y + y, t.base.z + z};
                    const Sample s = t.at(p);
                    for (int a = 0; a < 3; ++a) {
                        const auto &e = edge(t, p, a);
                        for (int k = 0; k < e.count; ++k)
                            polygon(t, p, a, (s.distance < 0) != (k != 0), k);
                    }
                }
    }
};
} // namespace
Mesh extract(const Field &field, Grid grid, std::span<const Key> chunks) {
    require(grid.voxel > 0 && std::isfinite(grid.voxel) && finite(grid.origin), "invalid grid");
    Builder b{grid, {}, {}, {}};
    // Stable output even if a caller supplies duplicate or shuffled chunks.
    for (Key k : std::set<Key>(chunks.begin(), chunks.end()))
        b.append(Tile(field, grid, k));
    // Compact unused tip vertices without changing (cell,sheet) identity.
    std::vector<Id> remap(b.m.vertices.size(), absent);
    for (auto &f : b.m.faces)
        for (auto id : f.v)
            remap[id] = 0;
    Id next = 0;
    for (Id i = 0; i < b.m.vertices.size(); ++i)
        if (remap[i] == 0) {
            b.m.vertices[next] = b.m.vertices[i];
            remap[i] = next++;
        }
    b.m.vertices.resize(next);
    for (auto &f : b.m.faces)
        for (auto &id : f.v)
            id = remap[id];
    return std::move(b.m);
}

Shading normals_45(const Mesh &mesh) {
    require(mesh.faces.size() < UINT32_MAX / 3, "too many shading corners");
    struct Side {
        Id first, second;
    };
    std::map<std::pair<Id, Id>, std::vector<Side>> edges;
    std::vector<std::vector<Id>> incident(mesh.vertices.size());
    std::vector<Vec> fn;
    std::vector<Vec> weighted;
    Shading sh;
    sh.indices.resize(mesh.faces.size());
    for (Id f = 0; f < mesh.faces.size(); ++f) {
        const auto &ids = mesh.faces[f].v;
        auto pos = [&](int k) { return mesh.vertices.at(ids[k % 3]).p; };
        const Vec face = unit(cross(pos(1) - pos(0), pos(2) - pos(0)));
        fn.push_back(face);
        for (Id j = 0; j < 3; ++j) {
            Id k = (j + 1) % 3;
            const Vec u = pos(k) - pos(j), v = pos(j + 2) - pos(j);
            weighted.push_back(face * std::atan2(length(cross(u, v)), dot(u, v)));
            incident.at(ids[j]).push_back(3 * f + j);
            Side side{3 * f + j, 3 * f + k};
            if (ids[j] > ids[k])
                std::swap(side.first, side.second);
            edges[std::minmax(ids[j], ids[k])].push_back(side);
        }
    }
    // Join only through shared edges. Coincident positions alone do not
    // connect fans. Do not short-circuit a hard boundary via another path.
    struct Link {
        Id u, v;
        double cosine;
    };
    std::vector<std::vector<Link>> links(mesh.vertices.size());
    for (auto &[ends, s] : edges)
        if (s.size() == 2) {
            double d = dot(fn[s[0].first / 3], fn[s[1].first / 3]);
            links[ends.first].push_back({s[0].first, s[1].first, d});
            links[ends.second].push_back({s[0].second, s[1].second, d});
        }
    constexpr double threshold = std::numbers::sqrt2 / 2 + 8 * std::numeric_limits<double>::epsilon();
    std::vector<Id> group(weighted.size());
    std::iota(group.begin(), group.end(), Id{});
    for (std::size_t v = 0; v < incident.size(); ++v) {
        auto &fan = incident[v];
        auto &joins = links[v];
        std::stable_sort(joins.begin(), joins.end(), [](auto a, auto b) { return a.cosine > b.cosine; });
        for (auto link : joins) {
            if (link.cosine <= threshold)
                break;
            const Id a = group[link.u], b = group[link.v];
            if (a == b)
                continue;
            bool blocked = false;
            for (auto h : joins)
                if (h.cosine <= threshold &&
                    ((group[h.u] == a && group[h.v] == b) || (group[h.u] == b && group[h.v] == a))) {
                    blocked = true;
                    break;
                }
            if (!blocked)
                for (Id c : fan)
                    if (group[c] == b)
                        group[c] = a;
        }
        for (Id c : fan)
            if (group[c] == c) {
                Vec sum;
                for (Id j : fan)
                    if (group[j] == c) {
                        sum = sum + weighted[j];
                        sh.indices[j / 3].v[j % 3] = static_cast<Id>(sh.normals.size());
                    }
                sh.normals.push_back(length(sum) > 1e-14 ? unit(sum) : fn[c / 3]);
            }
    }
    return sh;
}

} // namespace omg::sdf
