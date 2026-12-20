#include "game/vehicles/vehicle_asset.hpp"
#include "game/vehicles/vehicle_materials.hpp"
#include "engine/resources/glb_reader.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <map>
#include <numeric>

namespace omg::vehicles {
namespace {
using namespace glb;
using V = glm::vec3;
using M = glm::mat4;
V convert(V p) {
    return {p.x, -p.z, p.y};
}
M transform(Json node) {
    M m(1);
    if (auto values = member(node, "matrix")) {
        require(!member(node, "scale") && !member(node, "translation") && !member(node, "rotation") &&
                    length(values) == 16,
                "invalid node matrix");
        for (unsigned i = 0; i < 16; ++i)
            m[i / 4][i % 4] = scalar(item(values, i));
        require(m[0].w == 0 && m[1].w == 0 && m[2].w == 0 && m[3].w == 1, "non-affine node");
    } else {
        if (auto t = member(node, "translation"))
            m = glm::translate(m, triple(t));
        if (auto r = member(node, "rotation")) {
            require(length(r) == 4, "bad quaternion");
            glm::quat q(scalar(item(r, 3)), scalar(item(r, 0)), scalar(item(r, 1)), scalar(item(r, 2)));
            require(std::abs(glm::length(q) - 1) < 1.e-4f, "invalid rotation");
            m *= glm::mat4_cast(glm::normalize(q));
        }
        if (auto s = member(node, "scale"))
            m = glm::scale(m, triple(s));
    }
    const M basis{{1, 0, 0, 0}, {0, 0, 1, 0}, {0, -1, 0, 0}, {0, 0, 0, 1}};
    return basis * m * glm::transpose(basis);
}
struct Finish {
    Material material;
    bool paint;
};
Finish finish(Json root, Json src) {
    const auto name = stringValue(field(src, "name"));
    const auto pbr = field(src, "pbrMetallicRoughness");
    const auto base = member(pbr, "baseColorTexture");
    Material m;
    if (base) {
        auto texture = [&](Json info, const char *file) {
            require(integer(info, "texCoord") == 0 && !member(info, "extensions"),
                    "expected untransformed UV0");
            auto tex = item(field(root, "textures"), number(field(info, "index")));
            auto image = item(field(root, "images"), number(field(tex, "source")));
            const auto uri = stringValue(field(image, "uri"));
            require(uri == "../textures/polyhaven/" + std::string(name) + "/" + file,
                    "unregistered vehicle texture URI");
            if (auto sampler = member(tex, "sampler")) {
                auto wrap = item(field(root, "samplers"), number(sampler));
                require(integer(wrap, "wrapS", 10497) == 10497 && integer(wrap, "wrapT", 10497) == 10497,
                        "expected repeat wrap");
            }
        };
        texture(base, "albedo.png");
        auto normal = field(src, "normalTexture");
        texture(normal, "normal.png");
        texture(field(pbr, "metallicRoughnessTexture"), "orm.png");
        texture(field(src, "occlusionTexture"), "orm.png");
        m = vehicleTrim(name);
        m.normalScale = factor(normal, "scale");
    } else {
        require(!member(pbr, "metallicRoughnessTexture") && !member(src, "normalTexture") &&
                    !member(src, "occlusionTexture"),
                "incomplete vehicle scan");
        require(name != "interior_leather" && name != "interior_rug" && name != "interior_linen" &&
                    name != "steel" && name != "vehicle_rubber",
                "missing required maps");
    }
    m.metallic = factor(pbr, "metallicFactor");
    m.roughness = factor(pbr, "roughnessFactor");
    float opacity = 1;
    if (auto color = member(pbr, "baseColorFactor")) {
        require(length(color) == 4, "expected RGBA factor");
        for (int i = 0; i < 3; ++i)
            m.baseColor[i] = scalar(item(color, i));
        opacity = scalar(item(color, 3));
        require(opacity >= 0 && opacity <= 1, "invalid opacity");
    }
    if (auto emission = member(src, "emissiveFactor"))
        m.emissive = triple(emission);
    if (auto alpha = member(src, "alphaMode")) {
        auto mode = stringValue(alpha);
        if (mode == "BLEND") {
            require(opacity > 0 && opacity < 1, "glass must transmit light");
            m.model = Material::Model::Glass;
        } else
            require(mode == "OPAQUE", "unsupported vehicle alpha mode");
    }
    require(name != "glass" || m.blended(), "opaque glass");
    require(!member(src, "emissiveTexture"), "unsupported emissive texture");
    m.validate();
    return {m, name == "paint"};
}

std::shared_ptr<const Mesh> geometry(Accessors &reader, Json prim, const Finish &finish) {
    require(integer(prim, "mode", 4) == 4 && !member(prim, "targets"), "expected rigid triangles");
    auto attrs = field(prim, "attributes");
    auto attr = [&](const char *name) { return reader.accessor(field(attrs, name)); };
    auto pos = attr("POSITION");
    const unsigned n = number(field(pos, "count"));
    const auto p = reader.dense(pos, n, 3), normal = reader.dense(attr("NORMAL"), n, 3);
    const auto uv = reader.dense(attr("TEXCOORD_0"), n, 2, Encoding::normalized);
    const auto tangent = reader.dense(attr("TANGENT"), n, 4);
    reader.charge(n, sizeof(Vertex));
    auto mesh = std::make_shared<Mesh>();
    mesh->vertices.resize(n);
    for (unsigned i = 0; i < n; ++i) {
        auto &v = mesh->vertices[i];
        // Existing scene ABI: clearcoat tag 9 (mesh.frag); finish 14
        // encoded as -2 - 14 for the blended, reflective home.frag path.
        if (finish.paint)
            v.metalRough = {0, 9};
        if (finish.material.model == Material::Model::Glass)
            v.metalRough = {-16.f, finish.material.roughness};
        v.position = convert(p.vec(i));
        v.normal = convert(normal.vec(i));
        v.uv = {uv.get(i, 0), uv.get(i, 1)};
        const auto t = convert(tangent.vec(i));
        require(std::abs(glm::length(v.normal) - 1) < .001f && std::abs(glm::length(t) - 1) < .001f &&
                    std::abs(glm::dot(t, v.normal)) < .002f && glm::length(v.position) < 100,
                "invalid vehicle vertex basis or scale");
        v.tangent = {t, tangent.get(i, 3)};
    }
    auto &idx = mesh->indices;
    if (auto ref = member(prim, "indices")) {
        const auto ids = reader.accessor(ref);
        const unsigned count = number(field(ids, "count"));
        const auto stream = reader.dense(ids, count, 1, Encoding::index);
        reader.charge(count, sizeof(unsigned));
        idx.reserve(count);
        for (unsigned i = 0; i < count; ++i)
            idx.push_back(stream.raw(i));
    } else {
        reader.charge(n, sizeof(unsigned));
        idx.resize(n);
        std::iota(idx.begin(), idx.end(), 0u);
    }
    mesh->finalize();
    for (std::size_t i = 0; i < idx.size(); i += 3) {
        auto point = [&](int k) { return mesh->vertices[idx[i + k]].position; };
        require(glm::length(glm::cross(point(1) - point(0), point(2) - point(0))) > 0,
                "degenerate vehicle triangle");
    }
    return mesh;
}
struct Rig {
    VehicleAsset &car;
    std::map<std::string, NodeId, std::less<>> names;
    std::vector<std::size_t> start;
    NodeId need(std::string_view key) const {
        auto it = names.find(key);
        if (it == names.end())
            fail("missing vehicle node " + std::string(key));
        return it->second;
    }
    std::span<VehiclePart> parts(NodeId i) {
        return std::span(car.parts).subspan(start[i], start[i + 1] - start[i]);
    }
    NodeId part(std::string_view name, NodeId ancestor) {
        auto i = need(name);
        auto parent = car.nodes[i].parent;
        while (parent && *parent != ancestor)
            parent = car.nodes[*parent].parent;
        if (!parent || parts(i).empty())
            fail("misplaced or empty " + std::string(name));
        return i;
    }
    void socket(NodeId i, V p) const {
        if (!(glm::distance(car.socket(i), p) < .005f))
            fail("misaligned " + car.nodes[i].name);
    }
    void glazing(NodeId i) {
        for (auto &p : parts(i))
            require(p.material.model == Material::Model::Glass, "opaque vehicle window");
    }
    void panel(NodeId id) {
        const auto display = parts(id);
        require(display.size() == 1, "screen requires one draw");
        const auto &mesh = *display.front().mesh;
        unsigned mask = 0;
        for (const auto &v : mesh.vertices) {
            require(glm::all(glm::greaterThanEqual(v.uv, glm::vec2(0))) &&
                        glm::all(glm::lessThanEqual(v.uv, glm::vec2(1))),
                    "screen UV out of range");
            if ((v.uv.x == 0 || v.uv.x == 1) && (v.uv.y == 0 || v.uv.y == 1))
                mask |= 1u << unsigned(v.uv.x + 2 * v.uv.y);
        }
        require(mask == 15, "screen needs all four UV corners");
    }
    void bind() {
        auto &a = car;
        const auto &s = a.spec;
        a.chassis = need("chassis");
        require(a.chassis == 0 && !parts(0).empty() && a.nodes[0].local == M(1),
                "expected identity chassis root");
        require(std::ranges::any_of(a.parts, &VehiclePart::paint), "missing body paint");
        require(
            std::ranges::any_of(std::span(s.wheels).first(s.count), &physics::vehicle::WheelSpec::steering),
            "missing steer axle");
        a.glass = part("glass", a.chassis);
        glazing(a.glass);
        a.interior = part("interior", a.chassis);
        a.steering = part("steering_wheel", a.interior);
        a.screens = {part("screen_dash", a.interior), part("screen_center", a.interior)};
        for (auto i : a.screens)
            panel(i);
        a.cockpit = need("cam_cockpit");
        a.hood = need("cam_hood");
        a.cargo = need("cargo_socket");
        for (auto &sock : s.sockets) {
            if (sock.name == physics::vehicle::Socket::cockpit)
                socket(a.cockpit, sock.position);
            if (sock.name == physics::vehicle::Socket::cargo)
                socket(a.cargo, sock.position);
        }
        for (unsigned i = 0; i < s.seatCount; ++i) {
            a.seats[i] = part(i ? "seat_passenger_" + std::to_string(i) : "seat_driver", a.interior);
            socket(a.seats[i], s.seats[i].position);
        }
        auto pivot = [&](NodeId id, V at) {
            socket(id, at);
            require(a.nodes[id].parent == a.chassis && glm::mat3(a.nodes[id].local) == glm::mat3(1),
                    "dynamic pivot must use chassis axes");
        };
        for (unsigned i = 0; i < s.doorCount; ++i) {
            const auto &d = s.doors[i];
            const bool rear =
                std::ranges::any_of(std::span(s.doors).first(s.doorCount), [&](const auto &other) {
                    return other.hinge.y * d.hinge.y > 0 && other.hinge.x > d.hinge.x;
                });
            const std::string suffix = std::string(rear ? "r" : "f") + (d.hinge.y > 0 ? "l" : "r");
            a.doors[i] = part("door_" + suffix, a.chassis);
            pivot(a.doors[i], d.hinge);
            require(std::find(a.doors.begin(), a.doors.begin() + i, a.doors[i]) == a.doors.begin() + i,
                    "ambiguous door layout");
            a.sideGlass[i] = part("glass_" + suffix, a.doors[i]);
            glazing(a.sideGlass[i]);
        }
        constexpr const char *lamps[]{"head_l",    "head_r",    "brake_l", "brake_r",
                                      "reverse_l", "reverse_r", "turn_l",  "turn_r"};
        for (unsigned i = 0; i < a.lamps.size(); ++i) {
            a.lamps[i] = part(std::string("light_") + lamps[i], a.chassis);
            for (auto &p : parts(a.lamps[i]))
                p.lamp = Lamp(i);
        }
        // Non-actuated sockets may be nested under static trim only.
        auto stationary = [&](NodeId node) {
            for (auto parent = a.nodes[node].parent; parent; parent = a.nodes[*parent].parent) {
                const auto &n = a.nodes[*parent].name;
                require(*parent != a.steering && !n.starts_with("wheel_") && !n.starts_with("door_"),
                        "fixed socket below an actuator");
            }
        };
        for (auto id :
             {a.cockpit, a.hood, a.cargo, a.interior, a.glass, a.steering, a.screens[0], a.screens[1]})
            stationary(id);
        for (auto id : std::span(a.seats).first(s.seatCount))
            stationary(id);
        unsigned wheels = 0, doors = 0;
        for (auto &node : a.nodes) {
            wheels += node.name.starts_with("wheel_");
            doors += node.name.starts_with("door_");
        }
        require(wheels == s.count && doors == s.doorCount, "wrong number of wheels or doors");
        for (unsigned i = 0; i < s.count; ++i) {
            const auto &w = s.wheels[i];
            auto &g = a.wheels[i];
            auto index = std::to_string(i);
            g.pivot = need("wheel_" + index);
            const V center = w.mount + w.axis * w.staticLength;
            pivot(g.pivot, center);
            g.hub = part("hub_" + index, g.pivot);
            g.roll = part("roll_" + index, g.pivot);
            socket(g.roll, center);
            require(a.nodes[g.roll].parent == g.pivot && glm::mat3(a.nodes[g.roll].local) == glm::mat3(1),
                    "invalid spin frame");
            g.tire = part("tire_" + index, g.roll);
            g.disc = part("disc_" + index, g.roll);
            g.caliper = part("caliper_" + index, g.pivot);
            require(a.nodes[g.caliper].parent == g.pivot && a.nodes[g.hub].parent == g.pivot,
                    "caliper or hub would spin");
            float radius = 0;
            for (auto &p : parts(g.tire))
                for (auto &v : p.mesh->vertices) {
                    auto local = V(a.nodes[g.tire].bind * glm::vec4(v.position, 1)) - center;
                    radius = std::max(radius, std::hypot(local.x, local.z));
                }
            require(std::abs(radius - w.radius) < .005f, "wrong wheel radius");
        }
    }
};

std::shared_ptr<const VehicleAsset> decode(Accessors reader, const physics::vehicle::VehicleSpec &spec) {
    const auto root = reader.root;
    auto scene = item(field(root, "scenes"), integer(root, "scene"));
    auto roots = field(scene, "nodes"), nodes = field(root, "nodes"), materials = field(root, "materials");
    require(length(roots) == 1 && length(nodes) <= 2048 && length(materials) <= 256,
            "vehicle scene budget or root count");
    auto car = std::make_shared<VehicleAsset>();
    car->spec = spec;
    Rig rig{*car, {}, {}};
    std::vector<Finish> finishes;
    for (unsigned i = 0; i < length(materials); ++i)
        finishes.push_back(finish(root, item(materials, i)));
    std::vector<bool> used(length(nodes));
    auto visit = [&](auto &&self, unsigned index, std::optional<NodeId> parent, unsigned depth) -> void {
        require(depth <= 64 && index < used.size() && !used[index], "invalid or cyclic vehicle hierarchy");
        used[index] = true;
        auto node = item(nodes, index);
        auto name = stringValue(field(node, "name"));
        const NodeId id = unsigned(car->nodes.size());
        require(!name.empty() && name.size() <= 128 && rig.names.emplace(name, id).second,
                "missing or duplicate node name");
        require(!member(node, "skin"), "vehicles require rigid nodes");
        const auto local = transform(node);
        const M bind = parent ? car->nodes[*parent].bind * local : local;
        require(glm::determinant(glm::mat3(bind)) > 1.e-10f && glm::length(V(bind[3])) < 100,
                "invalid node transform");
        for (int j = 0; j < 3; ++j)
            require(glm::length(V(bind[j])) < 100, "invalid node scale");
        car->nodes.push_back({std::string(name), parent, local, bind});
        rig.start.push_back(car->parts.size());
        if (auto mesh = member(node, "mesh")) {
            auto primitives = field(item(field(root, "meshes"), number(mesh)), "primitives");
            require(length(primitives) > 0 && length(primitives) <= 4096 - car->parts.size(),
                    "vehicle primitive budget");
            for (unsigned j = 0; j < length(primitives); ++j) {
                auto src = item(primitives, j);
                auto m = number(field(src, "material"));
                require(m < finishes.size(), "bad material index");
                auto &f = finishes[m];
                car->parts.push_back({id, geometry(reader, src, f), f.material, f.paint, {}});
            }
        }
        if (auto children = member(node, "children"))
            for (unsigned i = 0; i < length(children); ++i)
                self(self, number(item(children, i)), id, depth + 1);
    };
    visit(visit, number(item(roots, 0)), {}, 0);
    rig.start.push_back(car->parts.size());
    rig.bind();
    // The caller inserts opaque occupants and other scene objects before
    // submitting the final transparent range.
    const auto split =
        std::stable_partition(car->parts.begin(), car->parts.end(),
                              [](const VehiclePart &part) { return !part.material.blended(); });
    car->opaqueCount = unsigned(split - car->parts.begin());
    return car;
}
} // namespace
std::filesystem::path vehicleDirectory() {
    return OMG_VEHICLE_DIR;
}
std::shared_ptr<const VehicleAsset> VehicleAsset::load(const std::filesystem::path &path,
                                                       const physics::vehicle::VehicleSpec &s) {
    physics::vehicle::validate(s);
    if (!s.count || !s.seatCount || !s.doorCount)
        throw std::invalid_argument("expected seated wheeled vehicle");
    return glb::read(path, [&](glb::Accessors reader) { return decode(reader, s); });
}
} // namespace omg::vehicles
