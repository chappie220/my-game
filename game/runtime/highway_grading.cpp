#include "game/runtime/highway_grading.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <optional>
#include <cassert>
#include <tuple>

namespace omg::planet {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
using Node = city::HighwayStation;
using city::Crossing;

constexpr double formation = -.32; // metres below finished pavement
constexpr double crown = 9.15;     // between the outer arch and headwall coping
constexpr double toe = 17.;        // outer limit of terrain blending from shoulder

struct Footprint {
    double outside, height;
    D up;
};

// Distances are relative to the chord used for the deck mesh. Use radial
// projection so a tall pier and its footing share the same reservation.
Footprint project(D p, const Node &a, const Node &b) {
    const D up = glm::normalize(a.up + b.up);
    auto horizontal = [&](D d) { return d - up * glm::dot(d, up); };
    const D edge = horizontal(b.position - a.position);
    const double t = std::clamp(glm::dot(edge, p - a.position) / glm::dot(edge, edge), 0., 1.);
    const D d = p - glm::mix(a.position, b.position, t);
    return {glm::length(horizontal(d)) - std::lerp(a.halfWidth, b.halfWidth, t),
            glm::dot(d, up), up};
}

bool entrance(std::span<const Node> n, unsigned i) {
    return i == 1 || n[i - 1].incoming != Crossing::Tunnel;
}
bool exitPortal(std::span<const Node> n, unsigned i) {
    return i + 1 == n.size() || n[i + 1].incoming != Crossing::Tunnel;
}

struct Mouth {
    D point, up, inward, right;
    double width;

    Mouth(const Node &n, double sign)
        : point(n.position), up(n.up),
          inward(sign * glm::normalize(n.tangent - up * glm::dot(n.tangent, up))),
          right(glm::cross(inward, up)), width(n.halfWidth) {}

    double side(D p) const { return std::abs(glm::dot(p - point, right)) - width; }
    double depth(D p) const { return glm::dot(p - point, inward); }
};

struct Segment {
    city::Id id;
    unsigned index;
    const Node &a, &b;
};

// Separate the finished pavement from the subgrade. A bridge keeps the
// original bed, except where a shallow abutment needs a cut. Tunnel terrain
// stays above the lining. The two surfaces meet the portal on different
// sides of the retaining wall, never via a triangle across the bore.
struct Formation {
    std::vector<Segment> sections;
    std::vector<Mouth> mouths;
    Formation(const Terrain &tile, std::span<const HighwaySlice> slices) {
        double radius = 0.;
        for (const auto &v : tile.mesh.vertices)
            radius = std::max(radius, double(glm::length(v.position)));
        for (auto &s : slices) {
            for (unsigned i = s.first + 1; i <= s.last; ++i) {
                auto &a = s.nodes[i - 1], &b = s.nodes[i];
                if (project(tile.origin, a, b).outside > radius + toe + 1.)
                    continue;
                sections.push_back({s.id, i, a, b});
                if (b.incoming == Crossing::Tunnel) {
                    if (entrance(s.nodes, i))
                        mouths.emplace_back(a, 1.);
                    if (exitPortal(s.nodes, i))
                        mouths.emplace_back(b, -1.);
                }
            }
        }
    }

    bool refine(D a, D b) const {
        const double width = glm::length(a - b);
        if (width <= 1.25)
            return false;
        D center = .5 * (a + b);
        for (auto &m : mouths)
            if (m.side(center) <= 5. + width * .5 &&
                std::abs(m.depth(center)) <= 3. + width * .5)
                return true;
        if (width <= 4.)
            return false;
        for (auto &s : sections)
            if (project(center, s.a, s.b).outside < 6. + width * .5)
                return true;
        return false;
    }

    D offset(D p) const {
        struct Candidate {
            Footprint footprint;
            std::tuple<double, city::Id, unsigned> key;
            Crossing kind;
        };
        std::optional<Candidate> closest;
        for (auto &s : sections) {
            auto f = project(p, s.a, s.b);
            if (f.outside >= toe)
                continue;
            auto key = std::tuple{f.outside, s.id, s.index};
            if (!closest || key < closest->key)
                closest = Candidate{f, key, s.b.incoming};
        }
        if (!closest)
            return D(0.);
        const auto &f = closest->footprint;
        auto kind = closest->kind;
        double z = f.height;
        if (kind == Crossing::Tunnel)
            z = std::max(z, crown);
        else if (kind == Crossing::Surface)
            z = formation;
        else
            z = std::min(z, formation);
        // At a bend the nearest *chord* can change sides slightly before
        // the portal plane. Use the actual station frame at the headwall.
        for (auto &m : mouths) {
            auto x = m.depth(p);
            if (std::abs(x) > 8. || m.side(p) > 8.)
                continue;
            const double level = glm::dot(p - m.point, m.up);
            if (x > 0.)
                z = std::lerp(crown, std::max(level, crown), glm::smoothstep(0., 8., x));
            else
                z = std::min(formation, z);
        }
        return f.up * ((z - f.height) * (1. - glm::smoothstep(5., toe, f.outside)));
    }
};

// Packed climate charts are discrete, so inherit the nearer original
// sample instead of interpolating two packed 24-bit words.
struct Sample {
    D p;
    Vertex v;
};
Sample between(const Sample &a, const Sample &b, double t) {
    Sample s = t < .5 ? a : b;
    s.p = glm::mix(a.p, b.p, t);
    s.v.position = glm::mix(a.v.position, b.v.position, float(t));
    s.v.albedo = glm::mix(a.v.albedo, b.v.albedo, float(t));
    s.v.metalRough = glm::mix(a.v.metalRough, b.v.metalRough, float(t));
    return s;
}
void displace(Sample &s, D move, D origin) {
    if (move == D(0.))
        return;
    s.p += move;
    s.v.position = V(s.p - origin);
    s.v.metalRough.x = 0.f;
    s.v.metalRough.y += float(glm::dot(move, glm::normalize(s.p)) / 65536.);
}

struct Cutter {
    Terrain &tile;
    const Formation &road;
    std::vector<Sample> source;

    Sample graded(unsigned i) const { return {tile.collision[i], tile.mesh.vertices[i]}; }
    void set(unsigned i, Sample s) {
        tile.collision[i] = s.p;
        tile.mesh.vertices[i] = s.v;
    }
    unsigned append(Sample s) {
        unsigned i = unsigned(tile.collision.size());
        tile.collision.push_back(s.p);
        tile.mesh.vertices.push_back(s.v);
        return i;
    }
    unsigned midpoint(unsigned a, unsigned b) {
        auto s = between(source[a], source[b], .5);
        source.push_back(s);
        displace(s, road.offset(s.p), tile.origin);
        return append(s);
    }
    unsigned lip(unsigned a, unsigned b, double t, const Mouth &m, bool inside) {
        auto s = between(graded(a), graded(b), t);
        const double height = glm::dot(s.p - m.point, m.up);
        const double w = 1. - glm::smoothstep(1.2, 3.8, m.side(s.p));
        displace(s, m.up * (w * ((inside ? crown : formation) - height)), tile.origin);
        source.push_back(between(source[a], source[b], t));
        return append(s);
    }
    void split(std::array<unsigned, 3> abc, const Mouth &m,
               const std::array<double, 3> &d, bool inside) {
        std::array<unsigned, 4> out{};
        unsigned count = 0;
        for (unsigned j = 0; j < 3; ++j) {
            auto k = (j + 1) % 3;
            if (d[j] == 0.)
                out[count++] = lip(abc[j], abc[k], 0., m, inside);
            else if ((d[j] > 0.) == inside)
                out[count++] = abc[j];
            if (d[j] * d[k] < 0.)
                out[count++] = lip(abc[j], abc[k], d[j] / (d[j] - d[k]), m, inside);
        }
        for (unsigned j = 2; j < count; ++j)
            tile.mesh.indices.insert(tile.mesh.indices.end(), {out[0], out[j - 1], out[j]});
    }

    void emit(unsigned a, unsigned b, unsigned c) {
        std::array<unsigned, 3> abc{a, b, c};
        for (auto &m : road.mouths) {
            if (m.side(tile.collision[a]) > 6.)
                continue;
            std::array<double, 3> distance;
            for (unsigned i = 0; i < 3; ++i) {
                double d = m.depth(tile.collision[abc[i]]);
                distance[i] = std::abs(d) < .0001 ? 0. : d;
            }
            auto [lo, hi] = std::minmax_element(distance.begin(), distance.end());
            if (*lo > 0. || *hi < 0.)
                continue;
            if (*lo < 0.)
                split(abc, m, distance, false);
            if (*hi > 0.)
                split(abc, m, distance, true);
            return;
        }
        tile.mesh.indices.insert(tile.mesh.indices.end(), {a, b, c});
    }

    // Edge-only decisions give adjoining terrain patches the same midpoints
    // on shared edges, including across a 2:1 stitched border.
    void triangle(unsigned a, unsigned b, unsigned c) {
        bool ab = road.refine(source[a].p, source[b].p);
        bool bc = road.refine(source[b].p, source[c].p);
        bool ca = road.refine(source[c].p, source[a].p);
        if (!(ab || bc || ca))
            return emit(a, b, c);
        if (ab && bc && ca) {
            auto x = midpoint(a, b), y = midpoint(b, c), z = midpoint(c, a);
            triangle(a, x, z);
            triangle(b, y, x);
            triangle(c, z, y);
            triangle(x, y, z);
            return;
        }
        // Rotate labels so the first and optionally the second edge split.
        if (!ab || ca) {
            if (bc && !ab) {
                std::tie(a, b, c) = std::tuple{b, c, a};
                bc = ca;
            } else {
                std::tie(a, b, c) = std::tuple{c, a, b};
                bc = ab;
            }
        }
        auto x = midpoint(a, b);
        triangle(a, x, c);
        if (bc) {
            auto y = midpoint(b, c);
            triangle(x, b, y);
            triangle(x, y, c);
        } else
            triangle(x, b, c);
    }

    void run() {
        auto &mesh = tile.mesh;
        auto &points = tile.collision;
        source.reserve(points.size());
        for (unsigned i = 0; i < points.size(); ++i) {
            auto s = graded(i);
            source.push_back(s);
            displace(s, road.offset(s.p), tile.origin);
            set(i, s);
        }
        auto indices = std::move(mesh.indices);
        mesh.indices.clear();
        mesh.indices.reserve(indices.size());
        for (size_t i = 0; i < indices.size(); i += 3)
            triangle(indices[i], indices[i + 1], indices[i + 2]);
        std::vector<D> normals(points.size(), D(0.));
        for (size_t i = 0; i < mesh.indices.size(); i += 3) {
            auto a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
            D n = glm::cross(points[b] - points[a], points[c] - points[a]);
            normals[a] += n;
            normals[b] += n;
            normals[c] += n;
        }
        auto hash = [&](uint64_t n) { tile.checksum = (tile.checksum ^ n) * 0x100000001b3ull; };
        for (unsigned i = 0; i < points.size(); ++i) {
            for (int j = 0; j < 3; ++j)
                hash(std::bit_cast<uint64_t>(points[i][j]));
            if (points[i] != source[i].p && normals[i] != D(0.)) {
                auto &v = mesh.vertices[i];
                v.normal = V(glm::normalize(normals[i]));
                const auto basis = std::abs(v.normal.y) < .99 ? V(0, 1, 0) : V(1, 0, 0);
                v.tangent = {glm::normalize(glm::cross(basis, v.normal)), 1.f};
            }
        }
        for (auto k : mesh.indices)
            hash(k);
        mesh.subsets.clear();
        mesh.finalize();
    }
};
} // namespace

void gradeHighways(Terrain &tile, std::span<const HighwaySlice> slices) {
    Formation road(tile, slices);
    if (road.sections.empty())
        return;
    Cutter{tile, road, {}}.run();
}

bool highwayReserve(D point, double radius, std::span<const HighwaySlice> slices) {
    for (const auto &s : slices)
        for (unsigned i = s.first + 1; i <= s.last; ++i) {
            auto &a = s.nodes[i - 1], &b = s.nodes[i];
            // A whole page may participate in a vegetation query. Reject far
            // samples in the segment's radial cylinder before normalizing.
            const double reach = b.distance - a.distance + std::max(a.halfWidth, b.halfWidth)
                               + 8. + radius;
            const D across = glm::cross(a.up + b.up, point - a.position);
            if (glm::dot(across, across) > 4. * reach * reach)
                continue;
            auto q = project(point, a, b);
            if (q.outside > 8. + radius)
                continue;
            if (b.incoming != Crossing::Tunnel || q.height < 11.)
                return true;
            if ((entrance(s.nodes, i) && glm::distance(point, a.position) < 24. + radius) ||
                (exitPortal(s.nodes, i) && glm::distance(point, b.position) < 24. + radius))
                return true;
        }
    return false;
}
} // namespace omg::planet
