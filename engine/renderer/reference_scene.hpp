#pragma once
#include "engine/renderer/reference_mesh.hpp"
#include "engine/renderer/render_world.hpp"
#include "engine/resources/resource_manager.hpp"
#include "engine/scene/scene.hpp"

namespace omg {
// Deterministic fixture for lighting comparisons. The reference camera is a root entity.
class ReferenceScene {
    struct Object {
        Entity entity;
        Geometry geometry;
        Material surface;
        bool castsShadow;
    };
    std::vector<Object> objects_;
    glm::dvec3 center_{};
    unsigned lightCount_{};

  public:
    Entity load(Scene &scene, ResourceManager &resources, glm::dvec3 center, unsigned count,
                unsigned lights, bool visibilityTest = false) {
        if (!count || lights > 16)
            throw std::invalid_argument("invalid scene fixture");
        center_ = center;
        lightCount_ = lights;
        const auto floor = resources.request<Mesh>(ResourceType::mesh, "plane", planeMesh);
        const auto sphere =
            resources.request<Mesh>(ResourceType::mesh, "sphere", [] { return sphereMesh(); });
        const auto sphereLow =
            resources.request<Mesh>(ResourceType::mesh, "sphere-low", [] { return sphereMesh(12); });
        const auto box = resources.request<Mesh>(ResourceType::mesh, "cube", cubeMesh);
        auto eye = visibilityTest ? scene.createCamera(center + glm::dvec3(0, 5, 8), center)
                                  : scene.createCamera(center + glm::dvec3(2.1, 4.25, 7.15),
                                                       center + glm::dvec3(0, .70, 0));
        auto take = [&](ResourceHandle<Mesh> handle) {
            resources.wait(handle);
            auto mesh = resources.get(handle);
            resources.release(handle);
            return mesh;
        };
        const Geometry ground{take(floor), {}}, ball{take(sphere), take(sphereLow)}, cube{take(box), {}};
        objects_.reserve(count);
        auto add = [&](const Geometry &geometry, glm::dvec3 p, glm::vec3 scale, Material m,
                       bool casts = true) {
            objects_.push_back({scene.create({center + p, {1, 0, 0, 0}, scale}), geometry, m, casts});
        };
        add(ground, {}, glm::vec3(1), {{.18f, .225f, .27f}, {}, .02f, .72f, 1, .6f, 1}, false);
        if (visibilityTest) {
            auto &camera = *scene.entities().get<Camera>(eye);
            camera.mode = Projection::Orthographic;
            camera.orthographicHeight = 5;
            // At 3:2 the left box is outside x=-3.75, but casts onto the visible floor.
            add(cube, {-4.35, 1.4, 1.5}, {.65f, 2.8f, .65f}, {}, true);
            add(ball, {3.75, .55, 0}, glm::vec3(.55f), {{.1f, .65f, .32f}}, false);
            // Submit the rear sphere last, so only depth testing keeps the blue center.
            add(ball, {0, 1.4, 1.12}, glm::vec3(.55f), {{.04f, .16f, .86f}}, false);
            add(ball, {0, .7, 0}, glm::vec3(.7f), {{.8f, .1f, .02f}}, false);
            return eye;
        }
        if (count > 1)
            add(cube, {0, .225, -1.05}, {8.1f, .45f, 1.8f}, {{.07f, .1f, .14f}, {}, .38f, .36f});
        for (unsigned i = 2; i < count; ++i) {
            const unsigned k = i - 2;
            if (k < 10) {
                const double x = (int(k % 5) - 2) * 1.6;
                const float t = float(k % 5) / 4;
                if (k < 5)
                    add(ball, {x, .70, 1}, glm::vec3(.70f), {{.025f, .45f, .41f}, {}, t, .23f});
                else
                    add(ball, {x, 1.15, -1.05}, glm::vec3(.70f),
                        {{.87f, .36f, .11f}, {}, .90f, .12f + .74f * t});
            } else {
                const unsigned j = k - 10;
                const double x = (int(j % 32) - 16) * .42;
                add(ball, {x, .17, -2.5 - (j / 32) * .42}, glm::vec3(.17f),
                    {{.55f, .60f, .70f}, {}, .6f, .3f});
            }
        }
        return eye;
    }

    void extract(Frame &frame, Scene &scene, Entity camera, float aspect, bool alternate, bool stress) {
        const auto origin = scene.transform(camera).position;
        const glm::vec3 center(center_ - origin);
        frame.eyeWorld = {};
        frame.orthographic = scene.entities().get<Camera>(camera)->mode == Projection::Orthographic;
        frame.viewProjection = scene.cameraViewProjection(camera, aspect, origin);
        frame.light = DirectionalLight::referenceLight(center);
        frame.lights.clear();
        frame.draws.clear();
        frame.visible = frame.culled = 0;
        if (frame.triangle())
            return;
        for (unsigned i = 0; i < lightCount_; ++i) {
            if (i == 1) {
                const glm::vec3 offset{-3, 4, -2};
                frame.lights.push_back({{center + offset, 9},
                                        {1, .64f, .37f, 38},
                                        {glm::normalize(glm::vec3(-1, .6f, 0) - offset), .72f},
                                        {.91f, 0, 0, 0}});
            } else {
                const float a = i * 2.4f;
                frame.lights.push_back({{center + glm::vec3(4 * std::cos(a), 2.6f, 1 + 4 * std::sin(a)), 8},
                                        {.38f, .68f, 1, i == 0 ? 27.f : 5.f},
                                        {0, -1, 0, -2},
                                        {}});
            }
        }
        if (stress)
            for (auto &object : objects_) {
                if (object.geometry.distant) {
                    object.geometry.mesh = std::make_shared<const Mesh>(sphereMesh(32));
                    break;
                }
            }
        for (const auto &object : objects_) {
            auto material = object.surface;
            if (alternate && object.geometry.distant) {
                material.baseColor = {.85f, .03f, .08f};
                material.roughness = .65f;
                material.emissive = {.2f, 0, 0};
            }
            submitInstance(frame, object.geometry, scene.worldMatrix(object.entity, origin), {&material, 1},
                           object.castsShadow);
        }
    }
};
} // namespace omg
