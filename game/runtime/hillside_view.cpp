#include "game/runtime/hillside_view.hpp"
#include "engine/logging/log.hpp"
#include "engine/platform/filesystem.hpp"
#include "engine/renderer/reference_mesh.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <numbers>
#include <stdexcept>
#include <tuple>

namespace omg::hillside {
namespace {
constexpr glm::vec3 up{0, 0, 1};
glm::vec3 vector(Point p) { return {p.x, p.y, p.z}; }
glm::mat4 pose(const Box &b) {
    return glm::rotate(glm::rotate(glm::translate(glm::mat4{1}, vector(b.center)),
                                   float(b.yaw), up), float(b.pitch), glm::vec3{1,0,0});
}
glm::mat4 boxTransform(const Box &b) {
    return glm::scale(pose(b), 2.f * vector(b.half));
}
Draw draw(std::shared_ptr<const Mesh> mesh, Material m, glm::mat4 model = glm::mat4{1}) {
    return {mesh, 0, static_cast<std::uint32_t>(mesh->indices.size()), true,
            m.model != Material::Model::Glass, model, m};
}
Material interior(glm::vec3 color) {
    Material m;
    m.model = Material::Model::Interior;
    m.baseColor = color;
    return m;
}
std::shared_ptr<const Mesh> terrainMesh(const SceneData &scene,bool assembled) {
    auto mesh = std::make_shared<Mesh>();
    mesh->vertices.reserve(scene.terrain.size() * 3);
    mesh->indices.reserve(scene.terrain.size() * 3);
    using Key = std::array<double, 3>;
    auto key = [](Point p){ return Key{p.x, p.y, p.z}; };
    // The dual mesh has shared positions even where sharp shading splits its
    // normals. Averaging adjacent source labels provides a one-cell blend
    // that does not follow arbitrary triangle edges.
    std::map<Key, std::array<unsigned, 2>> sources;
    for (const auto &tri : scene.terrain)
        for (const auto &p : tri.p) ++sources[key(p)][tri.source != 0];
    auto emit=[&](const Vertex &v) {
        mesh->indices.push_back(static_cast<std::uint32_t>(mesh->vertices.size()));
        mesh->vertices.push_back(v);
    };
    // The parcel owns only this rectangular patch, not the source 48 m R2
    // chunk. Clip in original terrain space so the collider height sampler
    // and visible entry grade remain unchanged throughout the patch.
    std::vector<Vertex> polygon, next;
    polygon.reserve(8);
    next.reserve(8);
    for (const auto &tri : scene.terrain) {
        polygon.clear();
        for (int i = 0; i < 3; ++i) {
            const auto n = glm::normalize(vector(tri.normal[i]));
            const auto axis = std::abs(n.z) > .85f ? glm::vec3{1, 0, 0} : up;
            const auto t = glm::normalize(glm::cross(axis, n));
            auto p = vector(tri.p[i]);
            const auto mask = sources.at(key(tri.p[i]));
            const auto pad = float(mask[1]) / float(mask[0] + mask[1]);
            // Channel 3 is reserved for the R2 material, with 0=natural, 1=ground pad.
            Vertex v{p,n,glm::vec3{1},{pad,3.f},{p.x,p.y},{t,1}};
            if (assembled) polygon.push_back(v);
            else emit(v);
        }
        if (!assembled) continue;
        struct Plane { int axis; float sign, bound; };
        constexpr Plane parcel[]{{0,1,-9.25f},{0,-1,9.25f},{1,1,-6.85f},{1,-1,16.f}};
        for(auto [axis,sign,bound] : parcel) {
            if(polygon.empty()) break;
            next.clear();
            auto prev=polygon.back();
            auto d=[&](const Vertex &v) { return sign*(v.position[axis]-bound); };
            for(const auto &cur:polygon) {
                const float u=d(prev), v=d(cur);
                if((u<0)!=(v<0)) {
                    const float t=u/(u-v);
                    auto position=glm::mix(prev.position,cur.position,t);
                    position[axis]=bound;
                    const auto normal=glm::normalize(glm::mix(prev.normal,cur.normal,t));
                    const auto tangent=glm::normalize(glm::cross(
                        std::abs(normal.z)>.85f?glm::vec3{1,0,0}:up,normal));
                    next.push_back({position,normal,glm::vec3{1},
                        glm::mix(prev.metalRough,cur.metalRough,t),{position.x,position.y},{tangent,1}});
                }
                if(v>=0) next.push_back(cur);
                prev=cur;
            }
            polygon.swap(next);
        }
        for(std::size_t i=1;i+1<polygon.size();++i) {
            const auto area=glm::cross(polygon[i].position-polygon[0].position,
                             polygon[i+1].position-polygon[0].position);
            if(glm::dot(area,area)<=1e-14f) continue;
            emit(polygon[0]); emit(polygon[i]); emit(polygon[i+1]);
        }
    }
    mesh->finalize();
    return mesh;
}
Mesh boxMesh(glm::vec2 finish, bool projected = false) {
    auto mesh = cubeMesh();
    for (auto &v : mesh.vertices) {
        v.metalRough = finish;
        // Unit-cube batches request metre UVs on their extruded world faces.
        if (projected) v.uv.x += 10000.f;
    }
    return mesh;
}
SceneData dressed(const RuntimeConfig &config, StylePack p) {
    auto result = generate(config.seed, config.houseWeights.empty()
        ? assetPath("assets/hillside") : config.houseWeights);
    dress(result, p);
    return result;
}
std::shared_ptr<Overlay> crosshair(int w, int h) {
    auto overlay = std::make_shared<Overlay>();
    if (w >= 7 && h >= 7) {
        constexpr std::uint32_t ink = 0xc0f9f9f9;
        overlay->patches.push_back({std::uint32_t(w / 2 - 3), std::uint32_t(h / 2),
                                    7, 1, std::vector<std::uint32_t>(7, ink)});
        overlay->patches.push_back({std::uint32_t(w / 2), std::uint32_t(h / 2 - 3),
                                    1, 7, std::vector<std::uint32_t>(7, ink)});
    }
    return overlay;
}
}

View::View(const RuntimeConfig &config,bool assembled)
    : style_(parseStyle(config.houseStyle)), data_(dressed(config, style_)), motion_(data_),
      cube_(std::make_shared<Mesh>(boxMesh(surface(style_, "door").metalRough))),
      pane_(std::make_shared<Mesh>(boxMesh(surface(style_, "glazing").metalRough))) {
    if (!assembled) opaque_.push_back(draw(terrainMesh(data_,false), Material{}));
    auto facade = facadeMesh(style_, data_);
    if (!facade.indices.empty())
        opaque_.push_back(draw(std::make_shared<Mesh>(std::move(facade)), interior({1, 1, 1})));
    std::map<std::string, std::shared_ptr<std::vector<glm::mat4>>> batches;
    const auto glazing = surface(style_, "glazing");
    auto glass = interior(glazing.color);
    glass.model = Material::Model::Glass;
    for (const auto &b : data_.shell) {
        if (b.material == "glazing") {
            translucent_.push_back(draw(pane_, glass, boxTransform(b)));
            continue;
        }
        auto &batch = batches[b.material];
        if (!batch) batch = std::make_shared<std::vector<glm::mat4>>();
        batch->push_back(boxTransform(b));
    }
    for (const auto &[tag, batch] : batches) {
        const auto material = surface(style_, tag);
        auto item = draw(std::make_shared<Mesh>(boxMesh(material.metalRough, true)), interior(material.color));
        item.instances = batch;
        opaque_.push_back(std::move(item));
    }
    outside_ = opaque_;
    using Key = std::tuple<std::string, std::string, double, double, double, bool>;
    struct Group {
        std::shared_ptr<const Mesh> mesh;
        std::shared_ptr<std::vector<glm::mat4>> transforms{std::make_shared<std::vector<glm::mat4>>()};
    };
    std::map<Key, Group> furnishings;
    for (auto &p : data_.props) {
        const auto &h = p.box.half;
        auto &group = furnishings[{p.asset, p.box.material, h.x, h.y, h.z, p.box.center.z < 2.85}];
        if (!group.mesh) group.mesh = std::make_shared<Mesh>(propMesh(style_, p));
        group.transforms->push_back(pose(p.box));
    }
    for (const auto &[key, group] : furnishings) {
        auto item = draw(group.mesh, interior({1, 1, 1}));
        item.instances = group.transforms;
        if (std::get<5>(key)) outside_.push_back(item);
        opaque_.push_back(std::move(item));
    }
    lighting();

    exterior_ = config.houseView == "exterior" || (config.houseView.empty() && !config.housePlay);
    lens_ = exterior_ ? .66f : 1.04f;
    if (exterior_) {
        const auto front = vector(data_.entryDirection);
        const auto across = glm::cross(front, up);
        aim_ = {0.f, 0.f, 2.65f};
        eye_ = aim_ - 18.1f * front - 11.8f * across + 6.9f * up;
    } else if (config.houseView=="layout-compare") {
        // Unchanged headless world-space camera across the five seed-4 layouts.
        // Adopt first checks the capsule; do not capture from inside furniture.
        if (!motion_.adopt({-.75,-.15,0.}, {-2.50,-2.37,-.4}))
            throw std::runtime_error("fixed layout comparison camera is obstructed");
        log(LogLevel::info, "Hillside layout-compare eye=(-0.75,-0.15,1.60) look=(-2.50,-2.37,-0.40)");
    } else if (!config.houseView.empty()) {
        if (!motion_.travel(config.houseView))
            throw std::runtime_error("hillside traversal failed: " + config.houseView);
        const auto stats = motion_.stats();
        log(LogLevel::info, std::format(
            "Hillside tour={} ticks={} walked_m={:.3f} climbed={} descended={} max_rise_m={:.3f} doors={} feet_z={:.3f}",
            config.houseView, stats.ticks, stats.pathLength, stats.climbed, stats.descended,
            stats.maxRise, stats.opened, motion_.feet().z));
    }
    log(LogLevel::info, std::format("Hillside seed={} style={} R2_triangles={} rooms={} props={} portals={} instance_batches={}",
        data_.seed, config.houseStyle, data_.terrain.size(), data_.rooms.size(), data_.props.size(),
        data_.portals.size(), batches.size() + furnishings.size()));
}

void View::lighting() {
    for (const auto &r : data_.rooms) {
        if (lights_.size() == 16 || r.role == 0 || r.half.x * r.half.y < .44) continue;
        auto bulb = vector(r.center) + up * float(r.half.z - .25);
        const auto size = vector(r.half);
        lights_.push_back({{bulb, std::max(4.f, 2.1f * glm::length(size))},
                           {1.0f, .84f, .67f, 11.f + 1.6f * size.x * size.y},
                           {1, 0, 0, -3}, {size.x, size.y, float(r.center.z - r.half.z),
                                            float(r.center.z + r.half.z)}});
        volumes_.emplace_back();
    }
}

void View::controls(const Window &window, const FrameTiming &timing) {
    if (exterior_ || window.headless()) return;
    const auto &keys = window.input();
    if (!keys.focused()) { intent_ = {}; motion_.stopPeering(); return; }
    const auto input = window.controls();
    auto down = [&](auto key){return keys.button(key).down;};
    auto tap = [&](auto key){return keys.button(key).pressed;};
    const auto drag = down(MouseButton::left) ? keys.mouseMotion() : Point2{};
    intent_.turn += (int(down(Key::left)) - int(down(Key::right))) * timing.variableDelta * 1.93 - drag.x * .0031;
    intent_.tilt += (int(down(Key::up)) - int(down(Key::down))) * timing.variableDelta * 1.6 - drag.y * .0031;
    intent_.move = {input.sideways, input.forward};
    intent_.run = down(Key::leftShift) || down(Key::rightShift);
    intent_.use |= tap(Key::e);
    intent_.bolt |= tap(Key::f);
    intent_.lookThrough = down(MouseButton::right);
    intent_.doorNotches = std::clamp(intent_.doorNotches + int(std::round(keys.mouseWheel().y)), -9, 9);
    for (unsigned i = 0; i < timing.fixedSteps; ++i) {
        auto step = intent_;
        step.turn /= timing.fixedSteps - i;
        step.tilt /= timing.fixedSteps - i;
        motion_.step(step, timing.fixedDelta);
        intent_.turn -= step.turn;
        intent_.tilt -= step.tilt;
        intent_.use = intent_.bolt = false;
        intent_.doorNotches = 0;
    }
}

void View::camera(Frame &frame, float aspect, int width, int height) const {
    frame.setDepthPost(true);
    const auto eye = exterior_ ? eye_ : vector(motion_.eye());
    const auto target = exterior_ ? aim_ : eye + vector(motion_.facing());
    const bool peephole = !exterior_ && motion_.peeking();
    const float aperture = peephole ? 1.95f : lens_;
    frame.eyeWorld = eye;
    auto p = glm::perspectiveRH_ZO(aperture, aspect, peephole ? .015f : .055f, 105.f);
    p[1][1] *= -1;
    frame.viewProjection = p * glm::lookAtRH(eye, target, up);
    frame.equidistantHalfAngle = peephole ? .97f : 0.f;
    frame.exposure = exterior_ ? 1.04f : 1.15f;
    frame.sky = {up, -1.f};
    frame.fog = {.56f, .71f, .91f, 0.f};
    frame.clear = {.45f, .68f, .84f};
    const auto sun = glm::normalize(glm::vec3{-4.2f, -5.2f, 7.4f});
    auto shadow = glm::orthoRH_ZO(-17.f, 17.f, -17.f, 17.f, .3f, 58.f);
    shadow[1][1] *= -1;
    const auto center = 2.f * up;
    frame.light = {sun, shadow * glm::lookAtRH(center + sun * 28.f, center, up), {1.f, .93f, .81f}, 3.4f};
    frame.overlay = exterior_ || peephole ? nullptr : crosshair(width, height);
}

void View::doors(Frame &frame) const {
    auto glass = interior(surface(style_, "glazing").color);
    glass.model = Material::Model::Glass;
    auto glazing = translucent_;
    for (std::size_t i = 0; i < data_.portals.size(); ++i) {
        auto leaf = motion_.leaf(i);
        if (data_.portals[i].kind != DoorKind::Terrace) {
            const auto wood = surface(style_, "door");
            frame.draws.push_back(draw(cube_, interior(wood.color), boxTransform(leaf)));
            // Joinery stays inside the physical leaf envelope apart from the handle.
            const auto x = glm::vec3{std::cos(leaf.yaw), std::sin(leaf.yaw), 0.};
            const auto y = glm::cross(up, x);
            const auto a = vector(leaf.center) - .78f * float(motion_.hingeSign(i) * leaf.half.x) * x;
            const auto dark = interior(surface(style_, "trim").color);
            for (float sign : {-1.f, 1.f}) {
                auto t = a + sign * float(leaf.half.y + .027) * y;
                t.z = float(leaf.center.z - leaf.half.z + 1.02);
                Box handle{{t.x, t.y, t.z}, {.069, .031, .013}, leaf.yaw, {}, false, false};
                frame.draws.push_back(draw(cube_, dark, boxTransform(handle)));
            }
        } else {
            auto b = leaf;
            b.half.x = std::max(.014, b.half.x - .027);
            b.half.z = std::max(.014, b.half.z - .028);
            b.half.y *= .35;
            glazing.push_back(draw(pane_, glass, boxTransform(b)));
            const auto paint = interior(surface(style_, "trim").color);
            const auto r = glm::vec3{std::cos(leaf.yaw), std::sin(leaf.yaw), 0.};
            for (float side : {-1.f, 1.f}) {
                auto v = leaf;
                v.half.x = .014;
                const auto c = vector(v.center) + r * side * float(leaf.half.x - v.half.x);
                v.center = {c.x, c.y, c.z};
                frame.draws.push_back(draw(cube_, paint, boxTransform(v)));
                auto h = leaf;
                h.center.z += side * (leaf.half.z - .014);
                h.half.z = .014;
                h.half.x = b.half.x;
                frame.draws.push_back(draw(cube_, paint, boxTransform(h)));
            }
        }
    }
    std::ranges::sort(glazing, std::greater<>{}, [&](const Draw &d){
        auto p = glm::vec3(d.model[3]) - frame.eyeWorld;
        return glm::dot(p, p);
    });
    frame.draws.insert(frame.draws.end(), glazing.begin(), glazing.end());
}

void View::appendTo(Frame &frame,const glm::mat4 &placement,bool inside) {
    auto &local=appended_;
    local.eyeWorld=glm::vec3(glm::inverse(placement)*glm::vec4(frame.eyeWorld,1.f));
    local.draws=inside?opaque_:outside_;
    doors(local);
    for(auto &d:local.draws) {
        d.model=placement*d.model;
        frame.draws.push_back(std::move(d));
    }
    if(inside) {
        if(frame.volumes.empty()) frame.volumes.resize(frame.lights.size());
        for(auto l:lights_) {
            if(frame.lights.size()>=16) break;
            auto at=placement*glm::vec4(glm::vec3(l.positionRange),1.f);
            l.positionRange={glm::vec3(at),l.positionRange.w};
            const glm::mat3 basis(placement);
            l.directionOuter={basis*glm::vec3(l.directionOuter),l.directionOuter.w};
            auto rotated=glm::abs(basis[0])*l.params.x+glm::abs(basis[1])*l.params.y;
            l.params={rotated.x,rotated.y,l.params.z+placement[3].z,l.params.w+placement[3].z};
            frame.lights.push_back(l);
            frame.volumes.emplace_back();
        }
    }
    frame.visible=static_cast<unsigned>(frame.draws.size());
}

void View::update(Frame &frame, const Window &window, const FrameTiming &timing, float aspect) {
    controls(window, timing);
    const auto [w, h] = window.pixels();
    camera(frame, aspect, w, h);
    frame.draws = opaque_;
    doors(frame);
    frame.lights = lights_;
    frame.volumes = volumes_;
    frame.visible = static_cast<unsigned>(frame.draws.size());
}
} // namespace omg::hillside
