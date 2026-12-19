#pragma once

#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory_resource>
#include <span>
#include <vector>

namespace omg::physics {
using BodyId = std::uint64_t;

struct Pose {
    glm::dvec3 center;
    glm::quat rotation{1, 0, 0, 0};
};
struct Sphere {
    BodyId id;
    Pose pose;
    float radius, mass;
    glm::vec3 velocity{}, spin{};
};
struct Plane {
    glm::dvec3 point;
    glm::vec3 normal;
};
struct Material {
    float staticFriction, dynamicFriction, restitution;
    float linearDamping{}, angularDamping{};
};
enum class Coverage { ready, pending };
struct Sweep {
    glm::dvec3 start, end;
    float radius;
};
// Bind once outside the step. Both queries read the same immutable snapshot,
// are allocation-free and do not call back into the solver.
struct Environment {
    std::function<glm::vec3(glm::dvec3)> gravity;
    std::function<Coverage(const Sweep &)> coverage;
};
enum class StepStatus { advanced, waitingForCoverage };
struct StepResult {
    StepStatus status;
    std::size_t candidates{}, contacts{}, warmStarts{};
};

// One bounded group of solid spheres against a single stationary half-space.
// The supplied resource must outlive the island. Public indices follow ids().
class SphereIsland {
  public:
    static constexpr double fixedDelta = 1.0 / 60.0;
    static constexpr unsigned substeps = 4, iterations = 2;
    SphereIsland(std::span<const Sphere>, Plane, Material,
                 std::pmr::memory_resource &resource = *std::pmr::get_default_resource());
    SphereIsland(const SphereIsland &) = delete;
    SphereIsland &operator=(const SphereIsland &) = delete;

    [[nodiscard]] StepResult step(const Environment &);
    std::span<const BodyId> ids() const { return ids_; }
    Pose sample(std::size_t index, double alpha) const;
    glm::vec3 velocity(std::size_t index) const { return velocity_[slot(index)]; }
    glm::vec3 spin(std::size_t index) const { return spin_[slot(index)]; }

  private:
    template<class T> using Array = std::pmr::vector<T>;
    struct Contact {
        std::size_t a, b;
        glm::vec3 normal;
        float target, normalMass, tangentMass;
        float impulse{};
        glm::vec3 friction{};
    };
    struct Scratch {
        Array<glm::vec3> displacement, velocity, spin;
        Array<glm::quat> rotation;
        Array<float> flight;
        Array<Contact> first, second;
    };
    std::size_t slot(std::size_t index) const;
    Coverage drift(std::size_t i, float duration, const Environment &);
    void generate(std::span<const Contact> last, Array<Contact> &out, StepResult &);
    glm::vec3 relative(const Contact &) const;
    void apply(const Contact &, glm::vec3);
    void solve(Contact &);

    Plane plane_;
    Material material_;
    Array<BodyId> ids_;
    // Slot zero is the stationary plane, absent from the public ID list.
    Array<Pose> previous_, current_;
    Array<float> radius_, inverseMass_, inverseInertia_;
    Array<glm::vec3> velocity_, spin_;
    Array<Contact> cache_;
    Scratch work_;
};
} // namespace omg::physics
