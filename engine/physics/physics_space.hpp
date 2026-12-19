#pragma once

#include "engine/physics/rigid_world.hpp"
#include "engine/world/fidelity.hpp"

namespace omg::physics::rigid {

struct MotionState {
    Pose pose;
    glm::vec3 velocity, spin;
};

// One immutable vehicle sample per fixed tick. Vehicle inputs use world axes.
// The cabin World simulates metres relative to frame.origin along frame.axes.
class LocalGrid {
  public:
    LocalGrid(LocalFrame frame, glm::dvec3 velocity, glm::dvec3 spin,
              glm::dvec3 acceleration, glm::dvec3 angularAcceleration);
    MotionState enter(MotionState world) const;
    MotionState leave(MotionState local) const;
    const LocalFrame &frame() const { return frame_; }
    glm::dvec3 acceleration(glm::dvec3 localPosition, glm::dvec3 localVelocity,
                            glm::dvec3 worldAcceleration) const;

  private:
    LocalFrame frame_;
    glm::dvec3 velocity_, spin_, acceleration_, angularAcceleration_;
};

struct WorldRecord {
    BodyId id;
    MotionState state;
    std::uint64_t shapeRevision, tick;
};
struct ConstraintLink {
    BodyId a, b;
};
enum class BubbleStatus { ready, waitingForCoverage, insufficientCapacity };

// Membership owner for one bounded group. Add all of its dynamic bodies here.
// Call update at the step barrier, before World::step. The world layer owns
// Street and Distant records, only Local has a live physics handle.
class PhysicsBubble {
  public:
    explicit PhysicsBubble(World &, double fixedDelta = 1. / 60);
    PhysicsBubble(const PhysicsBubble &) = delete;
    PhysicsBubble &operator=(const PhysicsBubble &) = delete;
    void add(Body, std::uint64_t shapeRevision, bool player = false);
    [[nodiscard]] BubbleStatus update(std::uint64_t tick, glm::dvec3 observer, const CoverageQuery &,
                                      std::span<const ConstraintLink> links = {});
    world::Fidelity tier(BodyId) const;
    std::optional<BodyHandle> handle(BodyId) const;
    std::optional<WorldRecord> record(BodyId) const;
    // The world simulation can edit a returned body only while it owns it.
    void write(WorldRecord);
    // All membership and geometry edits of registered bodies go through this owner.
    void replaceShape(BodyId, std::vector<Part>, std::uint64_t revision);
    Sweep prefetch(BodyId) const;

  private:
    struct Entry {
        BodyId id;
        std::vector<Part> parts;
        Filter filter;
        Material material;
        bool continuous, allowSleep, player;
        std::uint64_t revision;
        float radius;
        std::variant<BodyHandle, WorldRecord> owner;
        std::optional<world::Fidelity> tier;
    };
    struct Plan {
        MotionState state;
        std::size_t root;
        world::Fidelity level;
        glm::dvec3 travel;
        double lo, hi;
    };
    std::size_t index(BodyId) const;
    MotionState read(const Entry &) const;
    std::size_t root(std::size_t);
    void join(std::size_t, std::size_t);
    void promoteSweeps();

    World &physics_;
    double dt_;
    std::uint64_t tick_{};
    bool frozen_{};
    std::vector<Entry> entries_;
    std::vector<Plan> plan_;
    std::vector<std::size_t> order_;
};
} // namespace omg::physics::rigid
