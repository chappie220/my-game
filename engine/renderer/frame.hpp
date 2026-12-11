#pragma once

#include "engine/renderer/reference_mesh.hpp"
#include "engine/renderer/render_graph.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <memory>

namespace omg {
struct DirectionalLight {
    glm::vec3 direction;
    glm::mat4 shadowViewProjection;

    static DirectionalLight referenceLight() {
        const auto direction = glm::normalize(glm::vec3{-3.5f, 6.f, 3.2f});
        auto projection = glm::orthoRH_ZO(-6.f, 6.f, -6.f, 6.f, .1f, 22.f);
        projection[1][1] *= -1.f;
        auto view = glm::lookAtRH(direction * 10.f, glm::vec3{0}, glm::vec3{0, 1, 0});
        return {direction, projection * view};
    }
};

struct Frame {
    RenderGraph graph{makeSceneGraph(false)};
    bool triangle() const { return graph.executionOrder().front() == PassId::Triangle; }
    bool shadows = true;
    std::shared_ptr<const Mesh> mesh;
    DirectionalLight light = DirectionalLight::referenceLight();
    glm::mat4 viewProjection{1.0f};
    glm::vec3 eyeWorld{4.0f, 3.0f, 5.0f};
};
} // namespace omg
