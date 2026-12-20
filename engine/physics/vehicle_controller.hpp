#pragma once
#include "engine/physics/static_stream.hpp"
#include "engine/physics/water_query.hpp"
#include "engine/physics/vehicle_spec.hpp"
#include "engine/physics/character_coupling.hpp"
#include <variant>

namespace omg::physics::vehicle {
using VehicleHandle = Handle<struct VehicleTag>;
using StepStatus = rigid::Status;
enum class TurnSignal { off, left, right, hazard };
struct VehicleInput {
    float throttle{}, brake{}, steer{};
    bool handbrake{}, reverse{}, abs = true, tcs = true;
    bool headlights{}, neutral{};
    TurnSignal indicator{};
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
enum class RightingStatus {
    idle,
    queued,
    notOverturned,
    movingTooFast,
    waitingForCoverage,
    obstructed,
    active,
    completed
};
struct RequestRighting {};
enum class OccupantState { Outside, OpeningToBoard, Seated, OpeningToExit };
enum class BoardStatus {
    opening,
    staleHandle,
    invalidSeat,
    policyDenied,
    seatOccupied,
    busy,
    movingTooFast,
    outOfReach,
    doorBlocked,
    waitingForCoverage
};
enum class DisembarkStatus {
    opening,
    staleHandle,
    invalidSeat,
    notSeated,
    policyDenied,
    movingTooFast,
    allExitsBlocked,
    waitingForCoverage
};
struct SeatState {
    BodyId occupant{};
    OccupantState state = OccupantState::Outside;
    unsigned door{};
};
enum class CabinStatus {
    entered,
    left,
    accepted,
    staleHandle,
    noCabin,
    outsideEntrance,
    busy,
    blocked,
    notAboard,
    waitingForCoverage
};
struct VehicleHooks {
    void *context{};
    bool (*canEnter)(void *, VehicleHandle, BodyId, unsigned){};
    bool (*canExit)(void *, VehicleHandle, BodyId, unsigned){};
    VehicleInput (*modifyInput)(void *, VehicleHandle, VehicleInput){};
};
struct CollisionEvent {
    VehicleHandle vehicle;
    BodyId other;
    glm::dvec3 point;
    glm::vec3 normal, relativeVelocity;
    float impulse;
    rigid::Motion otherMotion;
    bool streamed;
};
struct BoardEvent {
    VehicleHandle vehicle;
    BodyId occupant;
    unsigned seat, door;
};
struct DisembarkEvent {
    VehicleHandle vehicle;
    BodyId occupant;
    unsigned seat, door;
};
struct RolloverEvent {
    VehicleHandle vehicle;
    bool overturned;
};
using VehicleEvent = std::variant<CollisionEvent, BoardEvent, DisembarkEvent, RolloverEvent>;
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
    std::array<SeatState, maxSeats> seats{};
    std::array<float, maxDoors> doors{};
    std::optional<rigid::LocalGrid> grid;
    glm::dvec3 acceleration{}, angularAcceleration{};
    bool overturned{}, rightingActive{};
    RightingStatus righting = RightingStatus::idle;
    double invertedSeconds{};
    VehicleInput controls{};
    float powerKW{}; // delivered mechanical power at the driven wheels
    double signalSeconds{};
    Drive driveType{};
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
using Action = std::variant<Spawn, Destroy, VehicleInput, TuneWheel, DrivetrainSpec, ApplyImpulse,
                            RestartEngine, RequestRighting>;
enum class CommandStatus { queued, applied, staleHandle, capacity, occupied, notDriver, notVehicle };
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
    void hooks(VehicleHooks);
    // Borrow nearby walkers through each door trial. Release before their lifetime ends.
    void pedestrians(std::span<const CharacterCoupling>);
    // Pushes targeting chassis are already enqueued. The caller owns any non-vehicle pushes.
    CoupledResult walkOutside(CharacterCoupling &, const rigid::StaticView &, const rigid::Gravity &,
                              const LocomotionEnvironment &, LocomotionInput);
    CommandStatus push(const PushRequest &);
    std::span<const VehicleEvent> events() const;
    // Rider addresses must remain stable until released, cancelled, or system shutdown.
    BoardStatus board(VehicleHandle, unsigned seat, CharacterCoupling &, const rigid::StaticView &,
                      const rigid::Gravity &);
    DisembarkStatus exit(VehicleHandle, unsigned seat, const rigid::StaticView &, const rigid::Gravity &);
    CommandStatus drive(VehicleHandle, BodyId, VehicleInput);
    RightingStatus rightingStatus(VehicleHandle) const;
    CabinStatus enterCabin(VehicleHandle, CharacterCoupling &);
    // Pure frame handoff at a matching threshold owned by another movement system.
    CabinStatus transferFromCabin(VehicleHandle, CharacterCoupling &);
    // Walking onto world geometry additionally requires exterior clearance and support.
    CabinStatus leaveCabin(VehicleHandle, CharacterCoupling &, const rigid::StaticView &);
    CabinStatus walkCabin(VehicleHandle, CharacterCoupling &, LocomotionInput);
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
