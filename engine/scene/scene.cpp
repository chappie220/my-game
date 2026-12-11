#include "engine/scene/scene.hpp"

#include <cmath>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>

namespace omg {
glm::mat4 Transform::matrix(glm::dvec3 origin) const {
    const auto translation = glm::translate(glm::mat4(1), glm::vec3(position - origin));
    return glm::scale(translation * glm::mat4_cast(rotation), scale);
}

Entity Scene::create(Transform initial) {
    const auto entity = registry_.create();
    registry_.add<Transform>(entity, initial);
    return entity;
}

Entity Scene::createCamera(glm::dvec3 eye, glm::dvec3 target) {
    const auto delta = target - eye;
    const double length = glm::length(delta);
    if (!std::isfinite(length) || length == 0)
        throw std::invalid_argument("invalid camera direction");
    const auto direction = glm::vec3(delta / length);
    const auto up = std::abs(direction.y) > 0.999f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    const auto entity = create({eye, glm::quatLookAtRH(direction, up), glm::vec3(1)});
    registry_.add<Camera>(entity);
    return entity;
}

Transform &Scene::transform(Entity entity) {
    auto *value = registry_.get<Transform>(entity);
    if (!value)
        throw std::out_of_range("missing transform");
    return *value;
}

glm::mat4 Scene::cameraViewProjection(Entity entity, float aspect, glm::dvec3 origin) const {
    const auto *camera = registry_.get<Camera>(entity);
    const auto *pose = registry_.get<Transform>(entity);
    if (!camera || !pose)
        throw std::out_of_range("missing camera");
    if (!std::isfinite(aspect) || !(aspect > 0 && camera->nearPlane > 0 &&
                                    camera->farPlane > camera->nearPlane && std::isfinite(camera->farPlane) &&
                                    camera->verticalFov > 0 && camera->verticalFov < glm::pi<float>())) {
        throw std::invalid_argument("invalid camera frustum");
    }
    auto projection = glm::perspectiveRH_ZO(camera->verticalFov, aspect, camera->nearPlane, camera->farPlane);
    projection[1][1] *= -1;
    const auto rotation = glm::mat4_cast(glm::conjugate(pose->rotation));
    return projection * glm::translate(rotation, -glm::vec3(pose->position - origin));
}

void Scene::step(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("invalid timestep");
    registry_.each<Transform, Velocity>([seconds](Entity, Transform &t, const Velocity &velocity) {
        t.position += velocity.metersPerSecond * seconds;
    });
}

std::vector<Entity> Scene::within(glm::dvec3 center, double radius) {
    if (!std::isfinite(radius) || radius < 0)
        throw std::invalid_argument("invalid search radius");
    std::vector<Entity> result;
    registry_.each<Transform>([&](Entity entity, const Transform &t) {
        const auto d = t.position - center;
        if (std::hypot(d.x, d.y, d.z) <= radius)
            result.push_back(entity);
    });
    return result;
}
} // namespace omg
