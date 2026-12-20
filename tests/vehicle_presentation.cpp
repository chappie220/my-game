#include "game/vehicles/vehicle_presentation.hpp"
#include "game/vehicles/vehicle_materials.hpp"
#include <gtest/gtest.h>
#include <glm/gtc/matrix_transform.hpp>
#include <fstream>
#include <iostream>
#include <set>
#include <chrono>
#include <cstring>
#include <algorithm>

namespace {
using namespace omg;
namespace v = omg::vehicles;
namespace k = omg::physics::vehicle;
using V = glm::vec3;
using D = glm::dvec3;
using M = glm::mat4;
using Mode = v::VehicleCameraMode;
struct ModelCase {
    const char *file;
    k::VehicleSpec (*preset)();
};
constexpr ModelCase models[] = {
    {"electric_sedan.glb", k::electricSedan}, {"trail_suv.glb", k::trailSuv}, {"city_bus.glb", k::cityBus}};
k::VehicleSnapshot rest(const k::VehicleSpec &s) {
    k::VehicleSnapshot snap;
    snap.count = s.count;
    snap.pose.center = D(s.com);
    snap.driveType = s.drive.type;
    for (unsigned i = 0; i < s.count; ++i)
        snap.wheels[i].compression = s.wheels[i].travel - s.wheels[i].staticLength;
    return snap;
}
V xyz(M m, V p = {}) {
    return V(m * glm::vec4(p, 1));
}
TEST(VehiclePresentation, ThreeRigsHaveRealCabinGlassAndSharedScans) {
    std::set<const TextureImage *> sheets;
    for (auto [file, make] : models) {
        SCOPED_TRACE(file);
        auto s = make();
        auto asset = v::VehicleAsset::load(v::vehicleDirectory() / file, s);
        const auto &a = *asset;
        std::size_t glass = 0, triangles = 0, seats = 0;
        bool clearcoat = false;
        for (const auto &p : a.parts) {
            auto &mesh = *p.mesh;
            triangles += mesh.indices.size() / 3;
            if (p.material.blended()) {
                ++glass;
                EXPECT_EQ(p.material.model, Material::Model::Glass);
                EXPECT_EQ(mesh.vertices[0].metalRough.x, -16);
            }
            if (p.paint) {
                EXPECT_EQ(mesh.vertices[0].metalRough.y, 9);
                EXPECT_GT(p.material.metallic, .5f);
                EXPECT_LE(p.material.roughness, .25f);
                clearcoat = true;
            }
            if (p.material.textured()) {
                EXPECT_TRUE(p.material.albedoMap->srgb);
                EXPECT_FALSE(p.material.normalMap->srgb);
                EXPECT_FALSE(p.material.ormMap->srgb);
                for (const auto &map : {p.material.albedoMap, p.material.normalMap, p.material.ormMap}) {
                    EXPECT_EQ(map->width, 512);
                    EXPECT_EQ(map->height, 512);
                    sheets.insert(map.get());
                }
            }
            const auto name = a.nodes[p.node].name;
            if (name.starts_with("seat_"))
                ++seats;
            if (name.starts_with("seat_") || name.starts_with("screen_") || p.node == a.steering) {
                const auto center =
                    xyz(a.nodes[p.node].bind, .5f * (mesh.bounds.maximum + mesh.bounds.minimum));
                EXPECT_LT(std::abs(center.x), s.half.x);
                EXPECT_LT(std::abs(center.y), s.half.y);
                EXPECT_LT(std::abs(center.z), s.half.z + .25f);
            }
        }
        EXPECT_GE(seats, s.seatCount);
        EXPECT_TRUE(clearcoat);
        EXPECT_GE(glass, s.doorCount + 1);
        EXPECT_EQ(a.opaqueCount + glass, a.parts.size());
        for (unsigned i = 0; i < a.parts.size(); ++i)
            ASSERT_EQ(a.parts[i].material.blended(), i >= a.opaqueCount);
        for (unsigned i = 0; i < s.count; ++i) {
            const auto &w = s.wheels[i];
            const auto pivot = a.socket(a.wheels[i].pivot);
            EXPECT_LT(glm::length(pivot - w.mount - w.axis * w.staticLength), .005f);
            float radius = 0;
            for (auto &p : a.parts)
                if (p.node == a.wheels[i].tire)
                    for (auto &vert : p.mesh->vertices) {
                        const auto q = xyz(a.nodes[p.node].bind, vert.position) - pivot;
                        radius = std::max(radius, std::hypot(q.x, q.z));
                    }
            EXPECT_NEAR(radius, w.radius, .005f);
        }
        std::cout << file << " nodes=" << a.nodes.size() << " triangles=" << triangles
                  << " draws=" << a.parts.size() << " glass=" << glass << '\n';
    }
    EXPECT_EQ(sheets.size(), 15);
}
TEST(VehiclePresentation, ReloadPreservesOldFrameAndRejectsDamagedExternalFiles) {
    const auto path = v::vehicleDirectory() / models[0].file;
    auto s = k::electricSedan();
    auto initial = v::VehicleAsset::load(path, s);
    v::VehiclePresentation view(initial);
    const V color(.12f, .18f, .08f);
    view.paint(color);
    const auto lease = view.draws().front().mesh;
    std::ifstream in(path, std::ios::binary);
    const std::string source{std::istreambuf_iterator<char>(in), {}};
    const auto scratch =
        std::filesystem::temp_directory_path() /
        ("omg-vehicle-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
         ".glb");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::filesystem::remove(path); }
    } cleanup{scratch};
    for (auto [key, change] : {std::pair{"wheel_0", "whale_0"},
                               {"chassis", "chassix"},
                               {"glass_fl", "grass_fl"},
                               {"seat_driver", "seat_broken"},
                               {"normal.png", "absent.png"},
                               {"TANGENT", "MISSING"},
                               {"byteLength", "byteLengtX"}}) {
        std::string broken = source;
        auto n = broken.find(key);
        ASSERT_NE(n, std::string::npos) << key;
        broken.replace(n, std::strlen(key), change);
        std::ofstream(scratch, std::ios::binary).write(broken.data(), std::streamsize(broken.size()));
        EXPECT_THROW(view.reload(scratch), std::runtime_error) << key;
        EXPECT_EQ(&view.asset(), initial.get());
    }
    std::ofstream(scratch, std::ios::binary).write(source.data(), 24);
    EXPECT_THROW(view.reload(scratch), std::runtime_error);
    std::filesystem::copy_file(path, scratch, std::filesystem::copy_options::overwrite_existing);
    view.reload(scratch);
    EXPECT_NE(view.draws().front().mesh, lease);
    EXPECT_FALSE(lease->vertices.empty());
    for (unsigned i = 0; i < view.draws().size(); ++i)
        if (view.asset().parts[i].paint)
            EXPECT_EQ(view.draws()[i].material.baseColor, color);
    EXPECT_THROW(view.reload(v::vehicleDirectory() / models[1].file), std::runtime_error);
    EXPECT_THROW(view.paint({-1, 0, 0}), std::invalid_argument);
}
TEST(VehiclePresentation, FullJounceAndSteerClearActualFenderMeshes) {
    for (auto [file, make] : models) {
        SCOPED_TRACE(file);
        const auto spec = make();
        const auto a = v::VehicleAsset::load(v::vehicleDirectory() / file, spec);
        v::VehiclePresentation frame(a);
        auto s = rest(spec);
        float minimum = 100.f;
        for (unsigned i = 0; i < s.count; ++i) {
            const auto &w = spec.wheels[i];
            const auto &nodes = a->wheels[i];
            const auto name = "fender_" + std::to_string(i);
            const auto center = w.mount;
            s.wheels[i].compression = w.travel;
            auto arch = std::ranges::find(a->nodes, name, &v::VehicleNode::name);
            ASSERT_NE(arch, a->nodes.end());
            float clearance = 100;
            // Every binder triangle is outside this cylinder in chassis XZ.
            // Measure the closest point on its projected edges, not just vertices.
            for (auto &part : a->parts)
                if (a->nodes[part.node].name == name) {
                    const auto &m = *part.mesh;
                    glm::vec2 q[3];
                    for (std::size_t t = 0; t < m.indices.size(); t += 3) {
                        for (int j = 0; j < 3; ++j) {
                            const V d = xyz(arch->bind, m.vertices[m.indices[t + j]].position) - center;
                            q[j] = {d.x, d.z};
                        }
                        for (int j = 0; j < 3; ++j) {
                            const auto edge = q[(j + 1) % 3] - q[j];
                            float len2 = glm::dot(edge, edge);
                            auto p = q[j];
                            if (len2 > 0)
                                p += edge * std::clamp(-glm::dot(edge, p) / len2, 0.f, 1.f);
                            clearance = std::min(clearance, glm::length(p));
                        }
                    }
                }
            ASSERT_LT(clearance, 2);
            for (float factor : {-1.f, -.5f, 0.f, .5f, 1.f}) {
                s.wheels[i].steer = w.steering ? w.maxSteer * factor : 0;
                s.wheels[i].roll = factor;
                frame.update(s, s, .5, {}, Mode::Chase);
                auto transforms = frame.matrices();
                EXPECT_LT(glm::distance(xyz(transforms[nodes.pivot]), center), .00001f);
                for (auto &part : a->parts)
                    if (part.node == nodes.tire)
                        for (auto &vertex : part.mesh->vertices) {
                            const auto p = xyz(transforms[nodes.tire], vertex.position) - center;
                            minimum = std::min(minimum, clearance - std::hypot(p.x, p.z));
                        }
                const auto steer = glm::rotate(M(1), s.wheels[i].steer, V(0, 0, 1));
                EXPECT_LT(glm::length(transforms[nodes.caliper][0] - steer[0]), 1.e-5f);
                EXPECT_LT(
                    glm::length(transforms[nodes.disc][0] - glm::rotate(steer, factor, V(0, 1, 0))[0]),
                    1.e-5f);
            }
        }
        std::cout << file << " min_radial_clearance_m=" << minimum << '\n';
        EXPECT_GT(minimum, 0);
    }
}
TEST(VehiclePresentation, MovingPivotsLightsAndMetrePrecision) {
    const D anchor(1.e7, -1.e7, 1.e7);
    for (auto [file, make] : models) {
        auto spec = make();
        auto a = v::VehicleAsset::load(v::vehicleDirectory() / file, spec);
        v::VehiclePresentation view(a);
        auto before = rest(spec);
        before.pose.center += anchor;
        auto after = before;
        after.pose.center.x += .001;
        for (unsigned i = 0; i < spec.doorCount; ++i)
            after.doors[i] = spec.doors[i].angle;
        for (unsigned i = 0; i < 2; ++i)
            after.wheels[i].steer = .22f;
        after.controls = {
            .throttle = .42f, .brake = .2f, .headlights = true, .indicator = k::TurnSignal::left};
        after.velocity = {10, 0, 0};
        after.rpm = 3000;
        after.powerKW = 62;
        after.brakeLights = true;
        after.wheels[0].absActive = true;
        after.wheels[1].tcsActive = true;
        view.update(before, after, .5, anchor, Mode::Chase);
        auto m = view.matrices();
        EXPECT_NEAR(xyz(m[0]).x, .0005, 1.e-7);
        const auto relative = glm::inverse(m[0]);
        for (unsigned i = 0; i < spec.doorCount; ++i) {
            const auto &door = spec.doors[i];
            auto actual = relative * m[a->doors[i]];
            EXPECT_LT(glm::distance(xyz(actual), door.hinge), .00001);
            for (auto &part : a->parts)
                if (part.node == a->doors[i] || part.node == a->sideGlass[i]) {
                    for (auto &vert : part.mesh->vertices) {
                        auto offset = xyz(a->nodes[part.node].bind, vert.position) - door.hinge;
                        ASSERT_LE(-offset.x, door.length + .006f);
                        ASSERT_LE(std::abs(offset.z), door.height * .5f + .006f);
                    }
                }
            auto q = glm::angleAxis(.5f * door.angle, door.axis);
            auto glass = a->sideGlass[i];
            auto pane = std::ranges::find(a->parts, glass, &v::VehiclePart::node);
            ASSERT_NE(pane, a->parts.end());
            auto corner = pane->mesh->vertices.front().position;
            auto expected = door.hinge + q * (xyz(a->nodes[glass].bind, corner) - door.hinge);
            EXPECT_LT(glm::distance(xyz(relative * m[glass], corner), expected), .00001);
        }
        auto yaw = glm::rotate(M(1), -.11f * 15.f, V(1, 0, 0));
        EXPECT_LT(glm::length(m[a->steering][1] - yaw[1]), .00001);
        const auto &d = view.dashboard();
        EXPECT_FLOAT_EQ(d.kmh, 18);
        EXPECT_FLOAT_EQ(d.powerKW, 31);
        EXPECT_FLOAT_EQ(d.throttlePercent, 42);
        EXPECT_FLOAT_EQ(d.brakePercent, 20);
        EXPECT_TRUE(d.abs && d.tcs);
        EXPECT_GT(d.lamps[unsigned(v::Lamp::brakeLeft)], 0);
        EXPECT_GT(d.lamps[unsigned(v::Lamp::turnLeft)], 0);
        EXPECT_EQ(d.lamps[unsigned(v::Lamp::turnRight)], 0);
        auto lamp = v::Lamp::turnLeft;
        auto it = std::ranges::find(a->parts, a->lamps[unsigned(lamp)], &v::VehiclePart::node);
        auto lit = std::size_t(it - a->parts.begin());
        EXPECT_GT(glm::length(view.draws()[lit].material.emissive), 0);
        after.signalSeconds = .6;
        after.reverseLights = true;
        after.gear = -1;
        after.overturned = true;
        after.fault = k::EngineFault::flooded;
        after.waterDepth = 1.2f;
        view.update(before, after, 1, anchor, Mode::Cockpit);
        EXPECT_EQ(d.mode, Mode::Cockpit);
        EXPECT_TRUE(d.overturned);
        EXPECT_EQ(d.fault, k::EngineFault::flooded);
        EXPECT_EQ(d.waterDepth, 1.2f);
        EXPECT_EQ(d.range, v::GearDisplay::Reverse);
        EXPECT_GT(d.lamps[unsigned(v::Lamp::reverseRight)], 0);
        EXPECT_EQ(view.draws()[lit].material.emissive, it->material.emissive);
        after.controls.neutral = true;
        view.update(after, after, 1, anchor, Mode::Cockpit);
        EXPECT_EQ(d.range, v::GearDisplay::Neutral);
        after.velocity = {};
        after.controls.handbrake = true;
        view.update(after, after, 1, anchor, Mode::Cockpit);
        EXPECT_EQ(d.range, v::GearDisplay::Park);
        for (unsigned i = 0; i < view.draws().size(); ++i)
            EXPECT_EQ(view.draws()[i].mesh, a->parts[i].mesh);
        after.pose.center.z = std::numeric_limits<double>::quiet_NaN();
        EXPECT_THROW(view.update(before, after, 1, anchor, Mode::Cockpit), std::invalid_argument);
    }
}
TEST(VehiclePresentation, SeatedPaletteBetweenHeadlinerAndFootwell) {
    character::Model model;
    for (int style = -1; style <= character::maximum(character::Field::hair); ++style) {
        SCOPED_TRACE(style);
        character::Profile profile{};
        if (style >= 0) {
            profile.values[unsigned(character::Field::height)] = 10;
            profile.values[unsigned(character::Field::hair)] = style;
            profile.values[unsigned(character::Field::gender)] = 10;
        }
        v::SeatedDriver driver(model, profile);
        const auto parts = model.bind(profile);
        float crown = -10, sole = 10;
        for (auto &part : parts) {
            auto &mesh = part.mesh;
            ASSERT_EQ(mesh.jointCount, 45u);
            for (unsigned i = 0; i < mesh.vertices.size(); ++i) {
                auto &skin = mesh.skin[i];
                M blend(0);
                for (int j = 0; j < 4; ++j)
                    blend += skin.weights[j] * driver.joints[skin.joints[j]];
                V p = xyz(driver.hipFromModel * blend, mesh.vertices[i].position);
                crown = std::max(crown, p.z);
                sole = std::min(sole, p.z);
            }
        }
        for (auto [file, make] : models) {
            auto spec = make();
            auto a = v::VehicleAsset::load(v::vehicleDirectory() / file, spec);
            v::VehiclePresentation view(a);
            auto s = rest(spec);
            view.update(s, s, 1, {}, Mode::Cockpit);
            EXPECT_FALSE(view.driver(driver));
            s.seats[0] = {82, k::OccupantState::Seated, 0};
            view.update(s, s, 1, {}, Mode::Cockpit);
            const auto binding = view.driver(driver).value();
            const auto at = xyz(binding * glm::inverse(driver.hipFromModel));
            EXPECT_LT(glm::distance(at, spec.seats[0].position), .00001f);
            float roof = 100, floor = -100;
            // Intersect the real cabin triangles above the hip and below the shoes.
            for (const auto &part : a->parts)
                if (part.node == a->interior) {
                    auto &m = *part.mesh;
                    for (unsigned i = 0; i < m.indices.size(); i += 3) {
                        auto vertex = [&](unsigned k) {
                            return xyz(a->nodes[part.node].bind, m.vertices[m.indices[i + k]].position);
                        };
                        const V p = vertex(0), q = vertex(1) - p, r = vertex(2) - p;
                        const glm::mat2 xy{glm::vec2(q), glm::vec2(r)};
                        if (std::abs(glm::determinant(xy)) < 1.e-8)
                            continue;
                        for (float offset : {0.f, .55f}) {
                            const auto uv = glm::inverse(xy) * glm::vec2(at + V(offset, 0, 0) - p);
                            if (uv.x < 0 || uv.y < 0 || uv.x + uv.y > 1)
                                continue;
                            const float z = p.z + uv.x * q.z + uv.y * r.z;
                            if (offset == 0 && z > at.z)
                                roof = std::min(roof, z);
                            if (offset > 0 && z < at.z)
                                floor = std::max(floor, z);
                        }
                    }
                }
            const auto overhead = roof - at.z - crown, under = at.z + sole - floor;
            EXPECT_LT(roof, 2);
            EXPECT_GT(floor, -2);
            EXPECT_GT(overhead, 0);
            EXPECT_GT(under, 0);
            std::cout << file << " head_clearance_m=" << overhead << " sole_clearance_m=" << under << '\n';
        }
    }
}
TEST(VehiclePresentation, CommittedTelemetryFollowsDriverAndWaitsForPhysics) {
    namespace r = omg::physics::rigid;
    auto spec = k::electricSedan();
    auto a = v::VehicleAsset::load(v::vehicleDirectory() / models[0].file, spec);
    v::VehiclePresentation view(a);
    r::World world{1, {64, 128, 384, 16}};
    k::VehicleSystem system(world);
    auto car = system.spawn({21, spec, {{0, 0, .54}}, {7, 0, 0}});
    const auto grid = r::Grid{D(-32), 64, {1, 1, 1}};
    r::StaticTable floor(grid, 1), unknown(grid, 1);
    const std::array<r::WorldTriangle, 2> deck{
        {{{-32, -32, 0}, {32, -32, 0}, {32, 32, 0}, 1}, {{-32, -32, 0}, {32, 32, 0}, {-32, 32, 0}, 2}}};
    r::PagePair pages(1);
    r::Command command = r::Mount{{0, 1}, r::cook({1, 200}, 1, {}, deck)};
    ASSERT_EQ(r::seal(pages, {1, 1, {&command, 1}}), r::Publish::accepted);
    ASSERT_EQ(r::commit(floor, pages, 1), r::Commit::applied);
    r::Gravity g{V(0, 0, -9.81f)};
    auto sample = [&]() -> const v::VehicleDashboardData & {
        view.update(system.previous(car), system.current(car), 1, {}, Mode::Cockpit);
        return view.dashboard();
    };
    ASSERT_EQ(
        system.setInput(car, {.throttle = .6f, .headlights = true, .indicator = k::TurnSignal::hazard}),
        k::CommandStatus::applied);
    ASSERT_EQ(system.step(g, floor.view()), k::StepStatus::advanced);
    EXPECT_GT(sample().powerKW, 0);
    EXPECT_EQ(sample().range, v::GearDisplay::Drive);
    EXPECT_GT(sample().lamps[unsigned(v::Lamp::turnRight)], 0);
    const auto previous = sample();
    ASSERT_EQ(system.setInput(car, {.throttle = 1, .neutral = true}), k::CommandStatus::applied);
    ASSERT_EQ(system.step(g, unknown.view()), k::StepStatus::waitingForCoverage);
    EXPECT_EQ(sample().lamps, previous.lamps);
    EXPECT_EQ(sample().powerKW, previous.powerKW);
    ASSERT_EQ(system.step(g, floor.view()), k::StepStatus::advanced);
    EXPECT_EQ(sample().powerKW, 0);
    EXPECT_EQ(sample().range, v::GearDisplay::Neutral);
}
} // namespace
