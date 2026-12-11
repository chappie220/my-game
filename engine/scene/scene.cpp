#include "engine/scene/scene.hpp"

#include <cmath>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>

namespace omg {
namespace {
glm::mat4 relativeTo(glm::dmat4 world, glm::dvec3 origin) {
    world[3] -= glm::dvec4(origin, 0);
    return glm::mat4(world);
}
} // namespace

glm::dmat4 Transform::localMatrix() const {
    const auto translation = glm::translate(glm::dmat4(1), position);
    return glm::scale(translation * glm::mat4_cast(glm::normalize(glm::dquat(rotation))), glm::dvec3(scale));
}

glm::mat4 Transform::matrix(glm::dvec3 origin) const {
    return relativeTo(localMatrix(), origin);
}

glm::mat4 Camera::projection(float aspect) const {
    if (!std::isfinite(aspect) || aspect <= 0 || !(nearPlane > 0 && farPlane > nearPlane) ||
        !std::isfinite(farPlane))
        throw std::invalid_argument("invalid camera frustum");
    glm::mat4 result;
    if (mode == Projection::Perspective) {
        if (!(verticalFov > 0 && verticalFov < glm::pi<float>()))
            throw std::invalid_argument("invalid camera field of view");
        result = glm::perspectiveRH_ZO(verticalFov, aspect, nearPlane, farPlane);
    } else {
        const float height = orthographicHeight * .5f;
        const float width = height * aspect;
        if (!(height > 0 && width > 0 && std::isfinite(width)))
            throw std::invalid_argument("invalid orthographic extent");
        result = glm::orthoRH_ZO(-width, width, -height, height, nearPlane, farPlane);
    }
    result[1][1] *= -1;
    return result;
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

Scene::Node &Scene::node(Entity entity) const {
    if (!registry_.alive(entity))
        throw std::out_of_range("expired entity");
    if (nodes_.size() <= entity.slot)
        nodes_.resize(static_cast<std::size_t>(entity.slot) + 1);
    Node &entry = nodes_[entity.slot];
    if (entry.entity != entity) {
        entry = {};
        entry.entity = entity;
    }
    return entry;
}

Entity Scene::parent(Entity child) const {
    auto &entry = node(child);
    if (entry.parent != Entity{} && !registry_.alive(entry.parent)) {
        entry.parent = {};
        entry.dirty = true;
    }
    return entry.parent;
}

void Scene::setParent(Entity child, Entity next) {
    if (!registry_.get<Transform>(child) || (next != Entity{} && !registry_.get<Transform>(next)))
        throw std::out_of_range("missing transform");
    if (parent(child) == next)
        return;
    for (auto ancestor = next; ancestor != Entity{}; ancestor = parent(ancestor)) {
        if (ancestor == child)
            throw std::invalid_argument("scene hierarchy cycle");
    }
    auto &entry = node(child);
    entry.parent = next;
    entry.dirty = true;
}

const Scene::Node &Scene::resolve(Entity entity) const {
    path_.clear();
    for (auto cursor = entity; registry_.get<Transform>(cursor); cursor = parent(cursor))
        path_.push_back(cursor);
    if (path_.empty())
        throw std::out_of_range("missing transform");

    const Node *ancestor = nullptr;
    for (auto it = path_.rbegin(); it != path_.rend(); ++it) {
        Node &entry = nodes_[it->slot];
        const auto &pose = *registry_.get<Transform>(*it);
        const auto parentRevision = ancestor ? ancestor->revision : 0;
        if (entry.dirty || entry.parentRevision != parentRevision || entry.local != pose) {
            const auto local = pose.localMatrix();
            const auto orientation = glm::normalize(glm::dquat(pose.rotation));
            entry.world = ancestor ? ancestor->world * local : local;
            entry.orientation = ancestor ? glm::normalize(ancestor->orientation * orientation) : orientation;
            entry.local = pose;
            entry.parentRevision = parentRevision;
            entry.dirty = false;
            ++entry.revision;
        }
        ancestor = &entry;
    }
    return *ancestor;
}

glm::mat4 Scene::worldMatrix(Entity entity, glm::dvec3 origin) const {
    return relativeTo(resolve(entity).world, origin);
}

glm::mat4 Scene::cameraView(Entity entity, glm::dvec3 origin) const {
    if (!registry_.get<Camera>(entity))
        throw std::out_of_range("missing camera");
    const auto &pose = resolve(entity);
    const auto rotation = glm::mat4_cast(glm::quat(glm::conjugate(pose.orientation)));
    return glm::translate(rotation, -glm::vec3(glm::dvec3(pose.world[3]) - origin));
}

glm::mat4 Scene::cameraViewProjection(Entity entity, float aspect, glm::dvec3 origin) const {
    const auto *camera = registry_.get<Camera>(entity);
    if (!camera)
        throw std::out_of_range("missing camera");
    return camera->projection(aspect) * cameraView(entity, origin);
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
    registry_.each<Transform>([&](Entity entity, const Transform &) {
        const auto delta = glm::dvec3(resolve(entity).world[3]) - center;
        if (std::hypot(delta.x, delta.y, delta.z) <= radius)
            result.push_back(entity);
    });
    return result;
}

SceneId SceneManager::create() {
    auto id = scenes_.emplace();
    try {
        if (active_ == SceneId{})
            activate(id);
    } catch (...) {
        scenes_.erase(id);
        throw;
    }
    return id;
}

bool SceneManager::activate(SceneId scene) {
    if (!scenes_.get(scene))
        return false;
    if (active_ == scene)
        return true;
    if (events_.observed())
        events_.post({active_, scene});
    active_ = scene;
    return true;
}

bool SceneManager::destroy(SceneId scene) {
    if (!scenes_.get(scene))
        return false;
    if (scene == active_) {
        if (events_.observed())
            events_.post({scene, {}});
        active_ = {};
    }
    scenes_.erase(scene);
    return true;
}
} // namespace omg
