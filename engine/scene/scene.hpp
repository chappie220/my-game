#pragma once

#include "engine/ecs/registry.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <vector>

namespace omg {
struct Transform {
    glm::dvec3 position{};
    glm::quat rotation{1, 0, 0, 0};
    glm::vec3 scale{1};
    glm::mat4 matrix(glm::dvec3 origin = {}) const;
};
struct Velocity {
    glm::dvec3 metersPerSecond{};
};
struct Camera {
    float verticalFov{glm::radians(52.0f)};
    float nearPlane{0.1f};
    float farPlane{1000.0f};
};

class Scene {
public:
    Entity create(Transform transform = {});
    Entity createCamera(glm::dvec3 eye, glm::dvec3 target);
    Transform &transform(Entity entity);
    glm::mat4 cameraViewProjection(Entity camera, float aspect, glm::dvec3 origin = {}) const;
    void step(double seconds);
    std::vector<Entity> within(glm::dvec3 center, double radius);
    Registry<Transform, Velocity, Camera> &entities() { return registry_; }

private:
    Registry<Transform, Velocity, Camera> registry_;
};
} // namespace omg
