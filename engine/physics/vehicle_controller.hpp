#pragma once
#include "engine/physics/static_stream.hpp"
#include "engine/physics/water_query.hpp"
#include "engine/physics/vehicle_spec.hpp"
#include <variant>

namespace omg::physics::vehicle {
using VehicleHandle = Handle<struct VehicleTag>;
using StepStatus = rigid::Status;
struct VehicleInput {
    float throttle{}, brake{}, steer{};
    bool handbrake{}, reverse{}, abs = true, tcs = true;
};
struct RoadWeather {
    float wetness{}, snow{}, glaze{};
    glm::vec3 wind{};
    // Optional material table indexed by chunk object and triangle feature.
    float (*grip)(BodyId, rigid::FeatureId) = nullptr;
};
enum class WheelContactState { airborne, rolling, limited };
struct WheelState {
    WheelContactState contact{};
    float compression{}, steer{}, omega{}, roll{}, slip{}, slipAngle{}, load{}, friction{};
    bool absActive{}, tcsActive{};
    float waterDepth{};
};
enum class EngineFault { none, flooded, isolated };
enum class RestartResult { none, restarted, submerged };
struct VehicleSnapshot {
    Pose pose{};
    glm::vec3 velocity{}, spin{};
    float rpm{};
    int gear = 1;
    bool brakeLights{}, reverseLights{};
    unsigned count{};
    std::array<WheelState, maxWheels> wheels{};
    EngineFault fault{};
    RestartResult restart{};
    float submergence{}, waterDepth{}, intakeDepth{}, thrust{};
    double exposure{};
};
VehicleSnapshot interpolate(const VehicleSnapshot &, const VehicleSnapshot &, double alpha);
struct Wrench {
    glm::vec3 force{}, torque{};
};
// Borrowed, pure, allocation-free. A rejected tick may evaluate a module again.
struct ForceModule {
    const void *context;
    Wrench (*evaluate)(const void *, VehicleHandle, const VehicleSnapshot &, float dt);
};
struct Spawn {
    BodyId id;
    VehicleSpec spec;
    Pose pose;
    glm::vec3 velocity{};
};
struct Destroy {};
struct TuneWheel {
    unsigned index;
    WheelSpec spec;
};
struct ApplyImpulse {
    glm::vec3 impulse;
    glm::dvec3 point;
};
struct RestartEngine {};
using Action =
    std::variant<Spawn, Destroy, VehicleInput, TuneWheel, DrivetrainSpec, ApplyImpulse, RestartEngine>;
enum class CommandStatus { queued, applied, staleHandle, capacity };
struct Command {
    VehicleHandle target;
    Action action;
    CommandStatus status{};
};
class VehicleCommandBuffer {
    std::vector<Command> commands_;

  public:
    explicit VehicleCommandBuffer(std::size_t capacity);
    Command &push(VehicleHandle, Action);
    std::span<Command> commands() { return commands_; }
    void clear() { commands_.clear(); }
};
// Owner thread. World outlives the system. Only this owner edits chassis
// membership and steps the world. Snapshot borrows expire on step/destroy.
class VehicleSystem {
  public:
    explicit VehicleSystem(rigid::World &);
    ~VehicleSystem();
    // Membership edits run between fixed steps. Spawn writes its new handle into target.
    void consume(VehicleCommandBuffer &);
    VehicleHandle spawn(const Spawn &);
    CommandStatus setInput(VehicleHandle, VehicleInput);
    void attach(ForceModule);
    const VehicleSnapshot &current(VehicleHandle) const;
    const VehicleSnapshot &previous(VehicleHandle) const;
    rigid::BodyHandle chassis(VehicleHandle) const;
    [[nodiscard]] StepStatus step(const rigid::Gravity &, const rigid::StaticView &, RoadWeather = {});

    [[nodiscard]] StepStatus step(const rigid::Gravity &, const rigid::StaticView &, RoadWeather,
                                  const WaterQuery &);

  private:
    StepStatus advance(const rigid::Gravity &, const rigid::StaticView &, RoadWeather, const WaterQuery *);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace omg::physics::vehicle
