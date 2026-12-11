#pragma once

#include "engine/ecs/registry.hpp"
#include "engine/core/event_dispatcher.hpp"
#include "engine/core/events.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <vector>

namespace omg {
struct Transform {
    glm::dvec3 position{};
    glm::quat rotation{1, 0, 0, 0};
    glm::vec3 scale{1};
    glm::dmat4 localMatrix() const;
    glm::mat4 matrix(glm::dvec3 origin = {}) const;
    bool operator==(const Transform &) const = default;
};
struct Velocity {
    glm::dvec3 metersPerSecond{};
};
enum class Projection { Perspective, Orthographic };
struct Camera {
    float verticalFov{glm::radians(52.0f)};
    float nearPlane{0.1f};
    float farPlane{1000.0f};
    Projection mode{Projection::Perspective};
    float orthographicHeight{10.f};
    glm::mat4 projection(float aspect) const;
};

class Scene {
public:
    Entity create(Transform transform = {});
    Entity createCamera(glm::dvec3 eye, glm::dvec3 target);
    bool destroy(Entity entity) { return registry_.destroy(entity); }
    Transform &transform(Entity entity);
    void setParent(Entity child, Entity parent = {});
    Entity parent(Entity child) const;
    glm::mat4 worldMatrix(Entity entity, glm::dvec3 origin = {}) const;
    glm::mat4 cameraView(Entity camera, glm::dvec3 origin = {}) const;
    glm::mat4 cameraViewProjection(Entity camera, float aspect, glm::dvec3 origin = {}) const;
    void step(double seconds);
    std::vector<Entity> within(glm::dvec3 center, double radius);
    Registry<Transform, Velocity, Camera> &entities() { return registry_; }

private:
    struct Node {
        Entity entity;
        Entity parent;
        Transform local{};
        glm::dmat4 world{1};
        glm::dquat orientation{1, 0, 0, 0};
        bool dirty{true};
        std::uint64_t revision{};
        std::uint64_t parentRevision{};
    };
    Node &node(Entity entity) const;
    const Node &resolve(Entity entity) const;
    Registry<Transform, Velocity, Camera> registry_;
    // Slot-indexed cache keyed by full entity identity. Queries run on the scene owner thread.
    mutable std::vector<Node> nodes_;
    mutable std::vector<Entity> path_;
};

struct SceneTag;
using SceneId = Handle<SceneTag>;

struct SceneEvent { SceneId previous, active; };

class SceneManager {
public:
    EventDispatcher<SceneEvent> &events() { return events_; }
    SceneId create();
    bool activate(SceneId scene);
    bool destroy(SceneId scene);
    Scene *get(SceneId scene) { return scenes_.get(scene); }
    Scene *active() { return scenes_.get(active_); }
    SceneId activeId() const { return active_; }

private:
    ResourceStore<Scene, SceneTag> scenes_;
    SceneId active_;
    EventDispatcher<SceneEvent> events_;
};
} // namespace omg
