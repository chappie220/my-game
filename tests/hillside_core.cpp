// C++23 boundary cases for architectural CSG. No renderer or test framework.
#include "engine/hillside/r2/sdf_dc.hpp"
#include "engine/hillside/housing_plan.hpp"
#include "game/hillside/scene.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <set>
#include <stdexcept>
#include <utility>
using namespace omg::sdf;
namespace {
void check(bool pass, const char *reason) {
    if (!pass)
        throw std::runtime_error(reason);
}

void stages() {
    auto empty = [](Vec) { return 50.; };
    const Obb room{{0, 0, 0}, {}, {1, 1, 1}, Operation::SHARP_SUBTRACT, 0};
    const Obb tunnel{{3, 0, 0}, {}, {1, 1, 1}, Operation::SHARP_SUBTRACT, 0};
    const Obb base{{0, 0, 0}, {}, {2, 2, 2}, Operation::SMOOTH_UNION, .35};
    const Obb annex{{3, 0, 0}, {}, {2, 2, 2}, Operation::SMOOTH_UNION, .55};
    const Field model = Field::architecture(empty, {room, base, tunnel, annex});
    const Field reference(empty, {base, annex, room, tunnel});
    check(model.sample({}).source_id == 1 && model.sample({3, 0, 0}).source_id == 3,
          "lost original cut IDs after staging");
    check(model.sample({-1.5, 0, 0}).source_id == 1 && model.sample({-1.9, 0, 0}).source_id == 2 &&
              model.sample({4.9, 0, 0}).source_id == 4,
          "lost original foundation IDs");
    for (int j = -20; j <= 20; ++j)
        for (int i = -32; i <= 56; ++i) {
            const Vec p{i * .1, j * .1, .1};
            check(model.sample(p).distance == reference.sample(p).distance,
                  "interleaved inputs changed staged result");
        }
    check(model.sample({}).distance > 0 && model.sample({3, 0, 0}).distance > 0, "foundation refilled void");
    std::cout << "PASS stable foundations-first CSG; 3649 field comparisons; original source IDs retained\n";
}

void sharp() {
    const auto r = Rotation::around_z(.42);
    auto point = [&](double x) { return r.to_world({x, .3, .2}); };
    int calls = 0;
    const Obb room{{}, {r}, {1, 1, 1}, Operation::SHARP_SUBTRACT, 0};
    const Field f = Field::architecture(
        [&](Vec) {
            ++calls;
            return -3.;
        },
        {room});
    auto normal = f.gradient(point(1), 1.);
    check(calls == 1 && dot(normal, r.column[0]) < -.999999999, "sharp cut used terrain differences");
    Hermite h;
    check(f.sharp_hit(point(.997), point(.98), point(1.01), h) && h.sharp &&
              std::abs(r.to_local(h.p).x - 1) < 1e-12 && dot(h.n, normal) > .999999,
          "analytic cut root left a CSG-branch residual");
    const Field masked = Field::architecture([](Vec) { return .7; }, {room});
    check(!masked.sharp_hit(point(.997), point(.98), point(1.01), h), "masked plane falsely accepted");
    std::cout << "PASS analytic cut gradient, bracketed plane zero, buried-plane rejection\n";
}

void sliver() {
    // Local analytic extension of the steep meridian of the original hill.
    // Only the 0.375 m cells around the wall defect are relevant here.
    const Rotation r = Rotation::around_z(21 * std::numbers::pi / 180.);
    const Vec c{0, 1.5, .16};
    const Grid g{{-17.81, -17.84, -11.92}, .375};
    auto steep = [&](Vec p) {
        const Vec v = r.to_local(p - c);
        const double R = 32.2 + 3.8 * (std::sin(1.11) - std::sin(.10));
        const double Z = 4.65 + 3.8 * (std::cos(1.11) - std::cos(.10));
        return (std::hypot(v.x - 4, v.y - 31) - R) * std::sin(1.11) + (p.z - Z) * std::cos(1.11);
    };
    const auto field = Field::architecture(steep, {{c, r, {4.7, 7.85, 2.54}, Operation::SHARP_SUBTRACT, 0}});
    const auto a = g.world({39, 38, 36}), b = g.world({39, 39, 36});
    check(field.sample(a).distance > 0 && field.sample(b).distance > 0 &&
              field.sample((a + b) * .5).distance < 0,
          "missing air-rock-air control");
    const auto m = extract(field, g, std::array<Key, 1>{{{1, 1, 1}}});
    std::set<std::pair<Key, unsigned>> keys;
    int found = 0, wall = 0, terrain = 0;
    for (const auto &v : m.vertices) {
        check(keys.emplace(v.cell, v.sheet).second, "duplicate cell/sheet");
        auto lo = g.world(v.cell);
        for (int j = 0; j < 3; ++j)
            check(v.p[j] >= lo[j] && v.p[j] <= lo[j] + g.voxel, "vertex outside its own cell");
        if (v.cell != Key{38, 38, 35})
            continue;
        ++found;
        if (std::abs(r.to_local(v.p - c).x + 4.7) < 1e-5)
            ++wall;
        if (std::abs(steep(v.p)) < .002)
            ++terrain;
    }
    check(found == 2 && wall == 1 && terrain == 1, "wall and hill were welded across a solid sliver");
    check(!m.degenerate_faces && m.faces.size() == 2 * m.quads, "invalid sliver topology");
    std::cout
        << "PASS original air-rock-air edge: separate hill and wall sheets in (38,38,35); bounded QEF\n";
}
} // namespace
namespace {
namespace h = omg::hillside;
bool near(double a, double b) {
    return std::abs(a - b) < 1e-7;
}

void verifyTerrain(const h::SceneData &scene) {
    std::array<std::size_t, 2> count{};
    std::size_t probes = 0;
    check(scene.terrain.size() > 30000, "truncated hillside");
    for (const auto &t : scene.terrain) {
        ++count.at(t.source);
        for (const auto &n : t.normal)
            check(near(n.x * n.x + n.y * n.y + n.z * n.z, 1), "non-unit R2 normal");
        const auto [a, b, c] = t.p;
        // Terrain may fold around a cut. On a nearly planar patch the visible
        // triangle's barycentre must coincide with physics, not a second field.
        if (std::abs(a.x) < 4 && std::abs(a.y) < 3) {
            check(near(scene.terrainHeight((a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3),
                       (a.z + b.z + c.z) / 3),
                  "foundation triangle/height mismatch");
            ++probes;
        }
    }
    check(count[0] > 10000 && count[1] > 200 && probes > 200, "missing terrain or foundation branch");
    for (int x = -230; x <= 230; ++x)
        for (int y = -230; y <= 230; ++y)
            check(std::isfinite(scene.terrainHeight(x * .1, y * .1)), "hole in walkable height query");
    check(!std::isfinite(scene.terrainHeight(32, 0)), "infinite floor outside R2");
    const auto z = scene.terrainHeight(scene.entry.x, scene.entry.y - 1.36);
    check(z < -.255 && z > -.435, "entry riser unsupported");
    std::cout << "PASS R2 slope triangles=" << count[0] << " pad=" << count[1]
              << " height coverage=212521/212521 barycentres=" << probes << '\n';
}

void verifyRooms(const h::SceneData &scene) {
    check(scene.seed == 4 && scene.rooms.size() == 16 && scene.props.size() == 40 &&
              near(scene.stair.x, -1.2) && near(scene.stair.y, 2.875) && near(scene.entry.x, -1.54),
          "seed 4 prototype regression");
    int stairCount = 0, beds = 0, rugs = 0;
    for (const auto &room : scene.rooms) {
        if (room.role == omg::home::STAIRWELL) {
            ++stairCount;
            check(near(room.center.x, scene.stair.x) && near(room.center.y, scene.stair.y) &&
                      near(room.half.x, 1.2) && near(room.half.y, 1.6),
                  "upper and lower stair shafts disagree");
        }
    }
    for (const auto &prop : scene.props) {
        const auto &room = scene.rooms.at(prop.room);
        const auto &b = prop.box;
        check(room.level == prop.level && room.id == prop.room && room.role != omg::home::STAIRWELL &&
                  room.role != omg::home::UPPER_HALL,
              "invalid room ownership");
        check(near(b.center.z - b.half.z, room.center.z - room.half.z), "unseated prop");
        const double c = std::abs(std::cos(b.yaw)), s = std::abs(std::sin(b.yaw));
        check(std::abs(b.center.x - room.center.x) + c * b.half.x + s * b.half.y <= room.half.x + 1e-7 &&
                  std::abs(b.center.y - room.center.y) + c * b.half.y + s * b.half.x <= room.half.y + 1e-7,
              "rotated prop outside room");
        if (prop.asset == "double_bed" || prop.asset == "single_bed")
            ++beds;
        if (prop.asset == "rug")
            ++rugs;
        check(b.solid == (prop.asset != "rug"), "incorrect blocking layer");
    }
    check(stairCount == 2 && beds == 2 && rugs == 1, "missing room programme");
    check(scene.portals.size() + 2 == scene.rooms.size(), "wrong number of moving leaves");
    // Dynamic leaves must be the only things blocking their apertures.
    for (const auto &door : scene.portals) {
        const bool axisX = door.inward.y != 0;
        const double hx = axisX ? door.width / 2 : .06, hy = axisX ? .06 : door.width / 2;
        for (const auto &box : scene.shell) {
            if (!box.solid || box.center.z + box.half.z <= door.center.z + 1e-6 ||
                box.center.z - box.half.z >= door.center.z + door.height - 1e-6)
                continue;
            check(std::abs(door.center.x - box.center.x) >= hx + box.half.x - 1e-6 ||
                      std::abs(door.center.y - box.center.y) >= hy + box.half.y - 1e-6,
                  "shell obstructs door aperture");
        }
    }
    std::cout << "PASS seed=4 portal apertures=" << scene.portals.size() << " rooms=" << scene.rooms.size()
              << " props=" << scene.props.size() << '\n';
}

void verifySupports(const h::SceneData &scene) {
    std::array<bool, 17> treads{};
    double area = 0;
    for (const auto &support : scene.walkSurfaces) {
        const double top = support.center.z + support.half.z;
        if (support.material == "timber") {
            const auto i = std::lround(18 * top / 3.05);
            check(i >= 1 && i <= 17 && near(i * 3.05 / 18, top), "unexpected stair height");
            treads[i - 1] = true;
        }
        if (support.material == "floor" && near(top, 3.05)) {
            check(std::abs(support.center.x - scene.stair.x) >= 1.2 + support.half.x - 1e-7 ||
                      std::abs(support.center.y - scene.stair.y) >= 1.6 + support.half.y - 1e-7,
                  "floor covers shaft");
            area += 4 * support.half.x * support.half.y;
        }
    }
    check(std::ranges::all_of(treads, [](bool b) { return b; }), "missing stair tread or midlanding");
    check(near(area, 4 * scene.upperOuterHalf.x * scene.upperOuterHalf.y - 2.4 * 3.2), "wrong 2F slab area");
    std::cout << "PASS vertical core: 17 wood supports, riser 18 to slab, shaft clear\n";
}
} // namespace
int main(int argc, char **argv) try {
    check(argc == 2, "expected assets/hillside root");
    stages();
    sharp();
    sliver();
    const auto scene = h::generate(4, argv[1]);
    verifyTerrain(scene);
    verifyRooms(scene);
    verifySupports(scene);
} catch (const std::exception &e) {
    std::cerr << "Hillside core: " << e.what() << '\n';
    return 1;
}
