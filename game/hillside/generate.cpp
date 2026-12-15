#include "engine/hillside/furnish/layout_effort.hpp"
#include "engine/hillside/floor_effort.hpp"
#include "game/hillside/scene.hpp"
#include "engine/hillside/building.hpp"
#include "engine/hillside/housing_plan.hpp"
#include "engine/hillside/housing_walls.hpp"
#include "engine/hillside/furnish/layout.hpp"
#include "engine/hillside/model/resident_models.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>

namespace omg::hillside {
namespace {
namespace h = omg::home;
namespace g = omg::home::geo;
namespace l = omg::layout;
namespace d = omg::dit;
using g::P;
constexpr double ep = 1e-7;
void require(bool v, const char *reason) {
    if (!v)
        throw std::runtime_error(reason);
}
g::Rect rect(h::Rect b) {
    return {b.x - b.w / 2, b.y - b.d / 2, b.x + b.w / 2, b.y + b.d / 2};
}
g::Stair core(const h::House &a) {
    return {{a.core.x, a.core.y}, {a.core.nx, a.core.ny}};
}
bool close(double a, double b) {
    return std::abs(a - b) < ep;
}

std::vector<g::Wall> walls(const h::House &a, int f) {
    const auto &p = a.floor.at(f);
    const auto r = rect(p.outer);
    std::vector<g::Wall> out{
        {true, r.y0 + g::outer * .5, r.x0, r.x1, g::outer, f, {}},
        {true, r.y1 - g::outer * .5, r.x0, r.x1, g::outer, f, {}},
        {false, r.x0 + g::outer * .5, r.y0 + g::outer, r.y1 - g::outer, g::outer, f, {}},
        {false, r.x1 - g::outer * .5, r.y0 + g::outer, r.y1 - g::outer, g::outer, f, {}}};
    auto shared = [&](g::Rect b, g::Rect c, bool along_x) {
        const double fu = along_x ? b.y1 : b.x1, fv = along_x ? c.y0 : c.x0;
        if (!close(fv - fu, g::inner))
            return;
        const double lo = std::max(along_x ? b.x0 : b.y0, along_x ? c.x0 : c.y0);
        const double hi = std::min(along_x ? b.x1 : b.y1, along_x ? c.x1 : c.y1);
        if (hi - lo > ep)
            out.push_back({along_x, (fu + fv) * .5, lo, hi, g::inner, f, {}});
    };
    for (unsigned i = 0; i < p.rooms.size(); ++i)
        for (unsigned j = 0; j < p.rooms.size(); ++j)
            if (i != j) {
                const auto b = rect(p.rooms[i].rect()), c = rect(p.rooms[j].rect());
                shared(b, c, true);
                shared(b, c, false);
            }
    for (const auto &q : p.doors) {
        const bool ax = q.ny != 0;
        const double line = ax ? q.y : q.x, center = ax ? q.x : q.y, cut = q.width + .070;
        auto find = [&](double t) {
            return std::ranges::find_if(out, [&](const auto &w) {
                return w.axis_x == ax && close(w.thickness, t) && close(line, w.pos) &&
                       center - cut * .5 > w.lo + .002 && center + cut * .5 < w.hi - .002;
            });
        };
        auto w = find(q.a < 0 ? g::outer : g::inner);
        if (w == out.end()) {
            if (q.a < 0) {
                // Accept a door record on a geometric facade plane only if its opening
                // maps to that same physical exterior wall, not whichever wall is nearby.
                w = std::ranges::find_if(out, [&](const auto &z) {
                    return z.axis_x == ax && close(z.thickness, g::outer) &&
                           std::abs(line - z.pos) <= .1000001 && center - cut * .5 > z.lo + .002 &&
                           center + cut * .5 < z.hi - .002;
                });
            } else {
                // A split coplanar pair is retained as one wall when exactly coincident.
                const auto rb = rect(p.rooms.at(static_cast<unsigned>(q.b)).rect());
                const double face = ax ? (q.ny > 0 ? rb.y0 : rb.y1) : (q.nx > 0 ? rb.x0 : rb.x1);
                const auto nt = ax ? q.ny : q.nx;
                w = std::ranges::find_if(out, [&](const auto &z) {
                    return z.axis_x == ax && close(z.thickness, g::inner) &&
                           close(z.pos, face - nt * g::inner * .5) && center - cut * .5 > z.lo + .002 &&
                           center + cut * .5 < z.hi - .002;
                });
            }
        }
        require(w != out.end(), "door not supported by full wall segment");
        require(std::ranges::none_of(
                    w->holes,
                    [&](const auto &o) { return std::abs(o.center - center) < (cut + o.w) * .5 + .025; }),
                "doors overlap");
        w->holes.push_back(
            {center, cut, 0., (q.a == 0 || q.b == 0) ? 2.45 : 2.23, q.a < 0 && f == 1, q.a < 0});
    }
    // Select actual exterior face segments by room, reserving door and wall corners.
    for (const auto &rr : p.rooms) {
        if (rr.type == h::STAIRWELL || rr.type == h::CLOSET || rr.type == h::UTILITY)
            continue;
        auto b = rect(rr.rect());
        for (auto &w : out)
            if (close(w.thickness, g::outer)) {
                const auto low = w.axis_x ? b.y0 : b.x0, high = w.axis_x ? b.y1 : b.x1;
                if (!close(w.pos, low - g::outer * .5) && !close(w.pos, high + g::outer * .5))
                    continue;
                auto lo = std::max(w.lo + .35, (w.axis_x ? b.x0 : b.y0) + .26);
                auto hi = std::min(w.hi - .35, (w.axis_x ? b.x1 : b.y1) - .26);
                if (hi - lo < .68)
                    continue;
                // Keep long living room exterior apertures broad; high bath privacy glazing.
                std::vector<std::pair<double, double>> options{{lo, hi}};
                for (auto aperture : w.holes) {
                    const auto ll = aperture.center - aperture.w * .5 - .30,
                               hh = aperture.center + aperture.w * .5 + .30;
                    std::vector<std::pair<double, double>> next;
                    for (auto [u, v] : options) {
                        if (std::min(v, ll) > u)
                            next.emplace_back(u, std::min(v, ll));
                        if (v > std::max(u, hh))
                            next.emplace_back(std::max(u, hh), v);
                    }
                    options = std::move(next);
                }
                if (options.empty())
                    continue;
                auto [bl, bh] =
                    *std::ranges::max_element(options, {}, [](auto q) { return q.second - q.first; });
                const bool priv = rr.type == h::BATHROOM || rr.type == h::POWDER_BATH;
                const auto wide = std::min(rr.type == h::LIVING_DINING ? 2.55 : priv ? .92 : 1.58, bh - bl);
                if (wide < .64)
                    continue;
                w.holes.push_back({(bl + bh) * .5, wide,
                                   priv                          ? 1.51
                                   : rr.type == h::LIVING_DINING ? .69
                                                                 : .90,
                                   priv ? 2.13 : 2.26, true, true});
            }
    }
    h::close_junctions(p, out, f);
    return out;
}
l::Room room(const h::House &a, int f, unsigned i) {
    const auto &from = a.floor.at(f);
    const auto &r = from.rooms.at(i);
    l::Room out{r.x, r.y, r.w, r.d, g::story * f, r.type, {}};
    for (const auto &q : from.doors)
        if (q.a == int(i) || q.b == int(i)) {
            const double s = q.b == int(i) ? 1. : -1.;
            double sx = q.nx * s, sy = q.ny * s;
            const auto rb = rect(r.rect());
            const double x = sx ? (sx > 0 ? rb.x0 : rb.x1) : q.x, y = sy ? (sy > 0 ? rb.y0 : rb.y1) : q.y;
            out.doors.push_back(
                {x, y, sx, sy, q.width, q.a == 0 || q.b == 0, from.landing.x, from.landing.y});
        }
    return out;
}
// Place the validated seed-dependent programme in the local hillside frame.
// The 2nd stage consumes only room geometry, semantic role and doorway vectors.
h::House plan(std::uint64_t seed, d::NetworkLease &network) {
    const h::Program program{11. + .05 * double(seed % 10), 9.25 + .05 * double((seed * 17) % 6),
                             7.15 + .025 * double((seed * 23) % 5),
                             (seed % 2 ? 1. : -1.) *
                                 ((seed % 7 == 0) ? 3.45 : .9 + .08 * double((seed * 7) % 10))};
    std::array<float, 112> tensor{};
    h::sample_plan(network, h::condition(program), seed, tensor, program);
    auto house = h::project_ground(program, tensor);
    h::sample_plan(network, h::upper_condition(house), seed ^ 0x6a09e667f3bcc909ULL, tensor, program, &house);
    h::project_upper(house, tensor);
    require(h::valid(house), "invalid 2F house plan");
    g::verify_stair(core(house), rect(house.floor[1].outer));
    return house;
}

void furnish(SceneData &out, const h::House &house, d::NetworkLease &network) {
    std::array<float, 648> tensor{};
    for (int level = 0; level < 2; ++level) {
        const auto &f = house.floor[level];
        const double z = g::story * level;
        for (const auto &q : f.doors) {
            // The stair has a framed open passage at each landing, never a leaf.
            if (q.a == 0 || q.b == 0)
                continue;
            auto kind = q.a >= 0 ? DoorKind::Interior : level ? DoorKind::Terrace : DoorKind::Entry;
            out.portals.push_back({{q.x, q.y, z}, {q.nx, q.ny, 0}, q.width, 2.23 - .055, kind, level});
        }
        for (unsigned i = 0; i < f.rooms.size(); ++i) {
            auto r = room(house, level, i);
            const auto id = static_cast<std::uint32_t>(out.rooms.size());
            out.rooms.push_back({{r.x, r.y, z + g::clear_height / 2},
                                 {r.w / 2, r.d / 2, g::clear_height / 2},
                                 r.type,
                                 level,
                                 id});
            if (r.type == h::STAIRWELL || r.type == h::UPPER_HALL)
                continue;
            const auto key = out.seed ^ (0x9e3779b97f4a7c15ULL * (1 + i + std::uint64_t(level) * 41));
            l::sample_furniture(network, r, key, tensor);
            auto result = l::decode(r, tensor);
            auto validation = l::validate(r, result.items);
            if (!validation.ok)
                throw std::runtime_error(std::string("Stage B: ") + validation.reason);
            for (const auto &item : result.items) {
                // Local width is X; local forward is +Y. Input pivot is at feet.
                const auto tag = l::registry[item.cat].name;
                out.props.push_back({{{item.x, item.y, item.z + item.h / 2},
                                      {item.w / 2, item.d / 2, item.h / 2},
                                      std::atan2(-item.fx, item.fy),
                                      tag,
                                      !item.non_blocking,
                                      false},
                                     tag,
                                     level,
                                     id});
            }
        }
    }
}

// The renderer, surface sampler and collision solver consume this same assembly.
// Apertures are cut before the wall is emitted: never "paint on" a traversable door.
struct Builder {
    SceneData &scene;

    void add(const char *tag, g::Rect rect, double bottom, double top, bool support = false) {
        const auto c = rect.center();
        require(rect.width() > ep && rect.depth() > ep && top - bottom > ep, "empty architectural piece");
        scene.shell.push_back({{c.x, c.y, (bottom + top) / 2},
                               {rect.width() / 2, rect.depth() / 2, (top - bottom) / 2},
                               0,
                               tag,
                               true,
                               support});
        if (support)
            scene.walkSurfaces.push_back(scene.shell.back());
    }
    void frame(const g::Wall &w, const g::Opening &o) {
        auto strip = [&](const char *tag, double a, double b, double thickness, double lo, double hi) {
            add(tag, g::bar(w.axis_x, w.pos, a, b, thickness), g::story * w.level + lo,
                g::story * w.level + hi);
        };
        const double a = o.center - o.w / 2, b = o.center + o.w / 2, t = w.thickness + .023;
        strip("trim", a, a + .035, t, o.bottom, o.top);
        strip("trim", b - .035, b, t, o.bottom, o.top);
        strip("trim", a + .035, b - .035, t, o.top - .055, o.top);
        if (o.bottom > ep && o.glass) {
            strip("trim", a + .035, b - .035, t, o.bottom, o.bottom + .04);
            strip("trim", o.center - .013, o.center + .013, .055, o.bottom + .04, o.top - .055);
            strip("glazing", a + .035, o.center - .013, .012, o.bottom + .04, o.top - .055);
            strip("glazing", o.center + .013, b - .035, .012, o.bottom + .04, o.top - .055);
        }
        // The moving slider, entry and swinging leaves belong to gameplay.
    }
    void partition(const g::Wall &w) {
        const double z = w.level * g::story;
        std::vector<double> cuts{0, g::clear_height};
        for (const auto &o : w.holes) {
            cuts.push_back(o.bottom);
            cuts.push_back(o.top);
            frame(w, o);
        }
        std::ranges::sort(cuts);
        for (std::size_t j = 1; j < cuts.size(); ++j) {
            const double lo = cuts[j - 1], hi = cuts[j];
            if (hi - lo <= ep)
                continue;
            for (auto part : g::partition_pieces(w, lo, hi))
                add(w.thickness > g::inner + .01 ? "extwall" : "innerwall", part, z + lo, z + hi);
        }
    }
    void entry(g::Stair stoop) {
        // The stoop bears against the face of the plinth rather than crossing it.
        constexpr double seam = -.24 - g::outer * .5;
        add("foundation", g::transform(stoop, -.87, seam, .87, -.10), -.165, -.055);
        add("foundation", g::transform(stoop, -.87, -.55, .87, seam), -.82, -.055);
        add("terrace", g::transform(stoop, -.87, -.55, .87, -.10), -.055, -.015, true);
        for (auto s : {std::array{-.96, -.55, -.14}, std::array{-1.35, -.96, -.255}}) {
            const auto part = g::transform(stoop, -.87, s[0], .87, s[1]);
            add("foundation", part, -.82, s[2] - .04);
            add("terrace", part, s[2] - .04, s[2], true);
        }
    }
    void balustrade(g::Rect terrace, g::Rect ground) {
        const auto rail = [&](bool axisX, double pos, double a, double b) {
            double length = b - a;
            const int count = std::max(2, int(std::ceil(length / .115)));
            add("rail", g::bar(axisX, pos, a, b, .061), g::story + 1.014, g::story + 1.06);
            add("rail", g::bar(axisX, pos, a, b, .025), g::story + .105, g::story + .135);
            for (int i = 0; i < count; ++i) {
                const double at = std::lerp(a, b, (i + .5) / count);
                auto post = g::bar(axisX, pos, at - .010, at + .010, .027);
                add("rail", post, g::story - .014, g::story + .105);
                add("rail", post, g::story + .135, g::story + 1.014);
            }
        };
        for (double x : {terrace.x0, terrace.x1}) {
            if (close(x, ground.x0) || close(x, ground.x1))
                rail(false, x + (close(x, ground.x0) ? .065 : -.065), terrace.y0 + .096, terrace.y1 - .096);
        }
        for (double y : {terrace.y0, terrace.y1}) {
            if (close(y, ground.y0) || close(y, ground.y1))
                rail(true, y + (close(y, ground.y0) ? .065 : -.065), terrace.x0 + .035, terrace.x1 - .035);
        }
    }
    void stairs(g::Stair s) {
        const auto treads = g::treads(s);
        // The eighteenth riser meets the finished 2F floor. Only 17 tread
        // surfaces are emitted, including the wide mid-landing at 1.525 m.
        for (int i = 0; i < 17; ++i) {
            const auto [tread, z] = treads[i];
            add("stair", tread, z - .225, z - .029);
            add("timber", tread, z - .029, z, true);
        }
        constexpr double rise = g::story / 18, run = .25;
        for (double side : {-1., 1.}) {
            const double u = side * .118;
            const double v0 = side < 0 ? 1.6 : -.4;
            const double z0 = side < 0 ? 0. : g::story / 2;
            for (int i = 0; i < 8; ++i) {
                const double v = v0 + side * run * (i + .5), z = z0 + rise * (i + .5);
                const auto at = g::transform(s, u, v, u, v).center();
                const double yaw = std::atan2(-s.n.x, s.n.y);
                scene.shell.push_back({{at.x, at.y, z + .96},
                                       {.0225, std::hypot(run, rise) / 2, .0225},
                                       yaw,
                                       "rail",
                                       true,
                                       false,
                                       side * std::atan2(rise, run)});
                add("rail", g::transform(s, u - .014, v - .014, u + .014, v + .014), z + rise / 2, z + .923);
            }
        }
    }
    void assemble(const h::House &house) {
        const auto ground = rect(house.floor[0].outer), upper = rect(house.floor[1].outer);
        const auto landing = rect(house.terrace);
        const auto stair = core(house);
        const auto &door = house.floor[0].doors.front();
        scene.entry = {door.x, door.y, 0};
        scene.entryDirection = {door.nx, door.ny, 0};
        scene.stair = {stair.center.x, stair.center.y, 0};
        scene.stairDirection = {stair.n.x, stair.n.y, 0};
        scene.lowerOuterHalf = {ground.width() / 2, ground.depth() / 2, g::clear_height / 2};
        scene.upperOuterCenter = {upper.center().x, upper.center().y, g::story};
        scene.upperOuterHalf = {upper.width() / 2, upper.depth() / 2, g::clear_height / 2};
        scene.terrace = {landing.center().x, landing.center().y, g::story - .014};
        scene.terraceHalf = {landing.width() / 2, landing.depth() / 2, .093};

        add("foundation", {ground.x0 - .24, ground.y0 - .24, ground.x1 + .24, ground.y1 + .24}, -.78, -.165);
        add("floor", ground, -.165, 0, true);
        for (auto part : g::slab_pieces(upper, g::stair_rect(stair)))
            add("floor", part, g::story - .20, g::story, true);
        add("terrace", landing, g::story - .20, g::story - .014, true);
        const double ceiling = g::story + g::clear_height;
        add("roof", {upper.x0 - .20, upper.y0 - .20, upper.x1 + .20, upper.y1 + .20}, ceiling,
            ceiling + .225);
        for (int f = 0; f < 2; ++f)
            for (const auto &wall : walls(house, f))
                partition(wall);
        stairs(stair);
        entry({{door.x, door.y}, {door.nx, door.ny}});
        balustrade(landing, ground);
    }
};

// Collision reads the actual R2 surface; interpolating the analytic field instead
// would disagree at the pad's sharp grade change. The index owns its positions:
// returning or copying a SceneData must not leave a callback into a stale vector.
class GroundIndex {
    static constexpr int extent = 25, side = 2 * extent;
    using Face = std::array<Point, 3>;
    std::vector<Face> faces_;
    std::array<std::vector<unsigned>, side * side> bins_;
    static int cell(double p) { return std::clamp(int(std::floor(p)) + extent, 0, side - 1); }

  public:
    explicit GroundIndex(const std::vector<Triangle> &terrain) {
        faces_.reserve(terrain.size());
        for (const auto &f : terrain) {
            const auto [a, b, c] = f.p;
            const int x0 = cell(std::min({a.x, b.x, c.x})), x1 = cell(std::max({a.x, b.x, c.x}));
            const int y0 = cell(std::min({a.y, b.y, c.y})), y1 = cell(std::max({a.y, b.y, c.y}));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                    bins_[y * side + x].push_back(unsigned(faces_.size()));
            faces_.push_back(f.p);
        }
    }
    double height(double x, double y) const {
        double z = -std::numeric_limits<double>::infinity();
        if (!(std::abs(x) <= extent && std::abs(y) <= extent))
            return z;
        for (auto i : bins_[cell(y) * side + cell(x)]) {
            const auto &[a, b, c] = faces_[i];
            const double ux = b.x - a.x, uy = b.y - a.y, vx = c.x - a.x, vy = c.y - a.y;
            const double det = ux * vy - uy * vx;
            if (det <= 1e-14)
                continue;
            const double u = ((x - a.x) * vy - (y - a.y) * vx) / det;
            const double v = (ux * (y - a.y) - uy * (x - a.x)) / det;
            if (u >= -1e-9 && v >= -1e-9 && u + v <= 1 + 1e-9)
                z = std::max(z, a.z + u * (b.z - a.z) + v * (c.z - a.z));
        }
        return z;
    }
};

void makeGround(SceneData &out) {
    const auto half = out.lowerOuterHalf;
    const g::Rect ground{-half.x, -half.y, half.x, half.y};
    const auto field =
        g::site(ground, {out.entryDirection.x, out.entryDirection.y}, {out.entry.x, out.entry.y});
    for (double x : {-half.x, 0., half.x})
        for (double y : {-half.y, 0., half.y}) {
            require(field.sample({x, y, -.58}).distance <= .004, "foundation misses terrain");
            require(field.sample({x, y, -.11}).distance > .02, "terrain crosses floor");
        }
    std::vector<sdf::Key> chunks;
    for (int x = -2; x < 2; ++x)
        for (int y = -2; y < 2; ++y)
            for (int z = -1; z < 1; ++z)
                chunks.push_back({x, y, z});
    const auto mesh = sdf::extract(field, {{}, .375}, chunks);
    const auto shading = sdf::normals_45(mesh);
    out.terrain.reserve(mesh.faces.size());
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        Triangle tri{};
        sdf::Vec center{};
        for (int j = 0; j < 3; ++j) {
            const auto p = mesh.vertices[mesh.faces[i].v[j]].p;
            const auto n = shading.normals[shading.indices[i].v[j]];
            tri.p[j] = {p.x, p.y, p.z};
            tri.normal[j] = {n.x, n.y, n.z};
            center = center + p;
        }
        tri.source = field.sample(center / 3).source_id;
        out.terrain.push_back(tri);
    }
    out.terrainHeight = [index = std::make_shared<const GroundIndex>(out.terrain)](double x, double y) {
        return index->height(x, y);
    };
}
} // namespace

SceneData generateLayout(std::uint64_t seed, const std::filesystem::path &weights) {
    SceneData out;
    out.seed = seed;
    const auto house = [&] {
        d::NetworkLease a(weights / "a" / "dit_fp32.bin");
        return plan(seed, a);
    }();
    d::NetworkLease b(weights / "b" / "dit_fp32.bin");
    furnish(out, house, b);
    Builder{out}.assemble(house);
    return out;
}

SceneData generate(std::uint64_t seed, const std::filesystem::path &weights) {
    auto out = generateLayout(seed, weights);
    makeGround(out);
    return out;
}
} // namespace omg::hillside
