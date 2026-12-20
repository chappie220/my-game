#pragma once

#include "engine/physics/rigid_geometry.hpp"
#include "engine/physics/sphere_island.hpp"
#include "engine/resources/resource_store.hpp"
#include <memory>

namespace omg::physics::rigid {
struct LocalFrame {
    glm::dvec3 origin{};
    glm::dmat3 axes{1};
    glm::vec3 point(glm::dvec3 p) const { return glm::vec3(glm::transpose(axes) * (p - origin)); }
    glm::dvec3 offset(glm::vec3 dx) const { return axes * glm::dvec3(dx); }
};

struct Schedule {
    double fixedDelta = 1. / 60;
    unsigned substeps = 1, iterations = 8;
    unsigned toiBudget = 4;
};
struct Execution {
    unsigned workers = 1;
    bool sleeping = false;
    bool simd = true;
    unsigned colorThreshold = 16;
};
struct Spring {
    float stiffness, damping;
};
struct Budget {
    std::size_t pairs, points, rows, events;
};
enum class Motion { dynamic, fixed, kinematic };
enum class Layer { core, debris, trigger };
struct Filter {
    Layer layer = Layer::core;
    std::uint32_t group = 1, mask = UINT32_MAX;
};
struct Part {
    Shape shape;
    glm::vec3 offset{};
    glm::quat rotation{1, 0, 0, 0};
    float density = 1;
};
struct Body {
    BodyId id;
    std::vector<Part> parts;
    Pose pose; // center of mass, world orientation of the assembly
    glm::vec3 velocity{}, spin{};
    Motion motion = Motion::dynamic;
    Filter filter{};
    Material material{.6f, .4f, 0};
    bool continuous{};
    bool allowSleep = true;
};
using BodyHandle = Handle<struct RigidTag>;
struct State {
    BodyId id;
    BodyHandle handle;
    Pose previous, current;
    glm::vec3 velocity, spin;
};
struct Snapshot {
    std::span<const State> bodies;
    void interpolate(double alpha, std::span<Pose> destination) const;
};
struct Event {
    BodyId a, b;
    unsigned substep;
};
// One positive normal impulse (N s) per contact point, in solver order.
// World-space point on A, normal A -> B, pre-solve point velocity A - B.
// A streamed B uses a chunk object ID, not a live body ID. One-way
// contacts transfer momentum only on the sides marked applied.
struct CollisionReport {
    BodyId a, b;
    Motion motionA, motionB;
    glm::dvec3 point;
    glm::vec3 normal, relativeVelocity;
    float impulse;
    bool streamed, appliedA, appliedB;
};
struct Contact {
    BodyId a, b;
    std::uint64_t feature;
    std::uint32_t partA, partB;
    glm::vec3 anchorA, anchorB; // body-local, or solver-frame B for a streamed support
    glm::vec3 normal;           // frame-local
    float support;
    glm::vec2 tangent;        // in the deterministic basis of normal
    std::uint64_t revision{}; // geometry revision for a streamed support
    bool streamed{};
};
enum class Status { advanced, waitingForCoverage, insufficientCapacity, ccdBudgetExhausted };
struct Result {
    Status status;
    Budget required;                  // high-water counts up to the first exhausted stage
    std::size_t contacts, warmStarts; // last substep
    float maxDepth;                   // peak over all substeps
    std::size_t reinsertions{}, narrowTests{}, anchorRefreshes{};
    std::size_t staticPoints{}, ccdBodies{}, toiEvents{};
    std::size_t active{}, sleeping{}, islands{}, colors{}, wideBatches{};
};

class LocalGrid;
class Gravity {
  public:
    explicit Gravity(glm::vec3 acceleration);
    Gravity(glm::dvec3 center, float magnitude);
    // The grid is immutable and borrowed for the lifetime of this field.
    Gravity(const LocalGrid &, glm::dvec3 worldAcceleration);
    Gravity(const LocalGrid &&, glm::dvec3) = delete;
    bool movingFrame() const { return grid_ != nullptr; }
    glm::vec3 referenceAcceleration() const;
    bool varying() const { return radial() || movingFrame(); }
    glm::vec3 uniform() const { return acceleration_; }
    bool radial() const { return center_.has_value(); }
    bool operator==(const Gravity &) const = default;
    glm::vec3 at(glm::dvec3 position, glm::vec3 velocity = {}) const;

  private:
    std::optional<glm::dvec3> center_;
    glm::vec3 acceleration_;
    const LocalGrid *grid_{};
};
using CoverageQuery = std::function<Coverage(const Sweep &)>;
class StaticView;
enum class ImpulseStatus { applied, staleHandle, immovable };
// Immutable, COM-relative collision pieces shared with presentation leases.
struct Piece {
    Shape shape;
    glm::vec3 offset;
    glm::mat3 axes;
};
using Geometry = std::shared_ptr<const std::vector<Piece>>;
struct PartView {
    const State &state;
    const Shape &shape;
    glm::vec3 offset; // body-local
    glm::mat3 axes;   // part to body
    Motion motion;
    Filter filter;
    float inverseMass;
};

// Owner-thread world. Configure, mutate membership and read borrowed views between steps.
class World {
  public:
    World(std::size_t capacity, Budget, LocalFrame = {},
          std::pmr::memory_resource & = *std::pmr::get_default_resource());
    ~World();
    BodyHandle create(Body);
    BodyHandle create(Body, glm::vec3 centerOffset);
    Schedule schedule() const;
    glm::mat3 inverseInertia(BodyHandle) const; // body-local
    // For an external contact solve including gravity on the first substep.
    // Trial velocities are still subject to damping, collision response and CCD.
    struct TrialMotion {
        BodyHandle body;
        glm::vec3 velocity, spin;
    };
    [[nodiscard]] Result step(const Gravity &, const StaticView &, std::span<const TrialMotion>);
    void destroy(BodyHandle);
    bool alive(BodyHandle) const;
    void configure(Schedule, std::optional<Spring> = std::nullopt);
    void execution(Execution);
    void setVelocity(BodyHandle, glm::vec3 velocity, glm::vec3 spin = {});
    void impulse(BodyHandle, glm::vec3 linearImpulse);
    [[nodiscard]] ImpulseStatus impulseAt(BodyHandle, glm::vec3 impulse, glm::dvec3 worldPoint);
    using PartVisitor = void (*)(void *, const PartView &);
    // Borrowed, owner-thread only. Do not mutate or nest queries in the callback.
    void visitParts(glm::dvec3 lo, glm::dvec3 hi, void *, PartVisitor) const;
    const State *state(BodyHandle) const; // null for expired handles
    Geometry geometry(BodyHandle) const;
    void replaceShape(BodyHandle, std::vector<Part>);
    bool sleeping(BodyHandle) const;
    static float radius(Body);
    BodyId island(BodyHandle) const;
    void reframe(LocalFrame);
    void reserve(Budget);
    void freeze(); // collapse interpolation after a failed external coverage check
    std::size_t capacity() const;
    [[nodiscard]] Result step(const Gravity &, const CoverageQuery &);
    [[nodiscard]] Result step(const Gravity &, const StaticView &);
    std::uint64_t revision() const; // increments only on successful fixed steps
    Snapshot snapshot() const;
    std::span<const Contact> contacts() const;
    std::span<const Event> triggers() const;
    // Opt in between steps. Borrowed until another successful commit, a
    // tracking change, reserve or configure. Failed trials never publish.
    void trackImpacts(bool enabled);
    std::size_t impactCapacity() const;
    std::span<const CollisionReport> impacts() const;

  private:
    Result advance(const Gravity &, const CoverageQuery *, const StaticView *, std::span<const TrialMotion> = {});
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace omg::physics::rigid
