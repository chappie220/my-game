#include "game/runtime/planet_physics.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/terrain/hydrograph.hpp"
#include "game/runtime/planet_water.hpp"

#include <stdexcept>

namespace omg::planet {
namespace {
namespace p = physics;
namespace r = p::rigid;
using D = glm::dvec3;
using V = glm::vec3;

p::CharacterPose touchdown(const Definition &def, const Hit &hit, D facing) {
    const D up = unitDirection(hit.position);
    D foot = hit.position + up * .001;
    // Entry from flight has no ballistic history. Spawn at the equilibrium
    // waterline over deep beds, never at the bottom of the ocean.
    if (const auto water = waterColumn(def, up)) {
        const double level = def.radius + water->elevation - 1.8 * 750. / water->density;
        if (level > glm::length(foot))
            foot = level * up;
    }
    return {foot, V(up), V(unitDirection(facing - up * glm::dot(facing, up)))};
}

r::Body crate(unsigned index, p::Pose pose, V velocity = {}, V spin = {}) {
    return {index + 1, {{r::Box{crateHalf[index]}, {}, {1, 0, 0, 0}, 18.f}}, pose, velocity, spin,
            r::Motion::dynamic, {}, {.42f, .29f, .04f, .1f, .15f}};
}
} // namespace

PlanetPhysics::PlanetPhysics(const Definition &definition, const TileStream &stream, const Hit &ground, D facing,
                             RoadCover roads, LandingCargo cargo)
    : definition_(definition), terrain_(definition),
      world_(2, {256, 1024, 3072, 64}, {ground.position, Tangent::at(ground.position).axes}),
      actor_(10, touchdown(definition, ground, facing)) {
    terrain_.sync(stream, roads);
    world_.execution({1, true});
    const auto scene = view();
    const auto &pose = current();
    committed_.previous = committed_.current = pose;
    publish();

    if (cargo == LandingCargo::none)
        return;
    const D up = unitDirection(pose.foot), front(pose.forward), left = glm::cross(up, front);
    // Align each case with the actual triangle under its centre. Keep the
    // load in the landing zone rather than creating new props while walking.
    for (unsigned i = 0; i < crateHalf.size(); ++i) {
        const D offset = i == 0 ? 2.15 * front : 3.35 * front + 1.7 * left;
        const auto result = r::cast(scene, r::WorldRay{pose.foot + offset + 4. * up, -up, 8});
        const auto *hit = std::get_if<r::Hit>(&result);
        if (!hit || glm::dot(hit->normal, up) < .65 || waterColumn(definition, unitDirection(hit->point)))
            continue;
        const D side = unitDirection(glm::cross(hit->normal, front));
        const glm::dmat3 axes{glm::cross(side, hit->normal), side, hit->normal};
        const D center = hit->point + hit->normal * (crateHalf[i].z + .025);
        world_.create(crate(i, {center, glm::quat(glm::quat_cast(axes))}));
    }
}

void PlanetPhysics::publish() {
    // This session releases its display lease before the next simulation pass.
    if (pages_.publish(committed_) != r::SnapshotPublish::published)
        throw std::logic_error("surface display lease held across simulation");
}

void PlanetPhysics::maintainBubble(const r::StaticView &scene) {
    // Outside the detailed local cover a case retains its last committed
    // state. Do not integrate missing terrain or replay dormant time.
    std::array<r::BodyHandle, 2> retire;
    unsigned count = 0;
    for (const auto &body : world_.snapshot().bodies) {
        if (glm::distance(body.current.center, current().foot) > 24.) {
            dormant_[body.id - 1] = crate(unsigned(body.id - 1), body.current, body.velocity, body.spin);
            retire[count++] = body.handle;
        }
    }
    for (unsigned i = 0; i < count; ++i)
        world_.destroy(retire[i]);
    for (auto &body : dormant_) {
        if (!body || glm::distance(body->pose.center, current().foot) > 18.)
            continue;
        const D center = body->pose.center;
        if (scene.coverage({center, center, 1.f}) == p::Coverage::ready) {
            world_.create(std::move(*body));
            body.reset();
        }
    }
}

void PlanetPhysics::sync(const TileStream &stream, RoadCover roads) {
    terrain_.sync(stream, roads);
    // Creation and retirement own shape buffers. Keep them on the resource
    // side of the fixed step and retain deferred pushes across a freeze.
    if (!roads.pending)
        maintainBubble(view());
}

p::CharacterStepStatus PlanetPhysics::step(const SurfaceInput &input) {
    const auto scene = view();
    const auto freeze = [&] {
        committed_.previous = committed_.current;
        committed_.appliedYaw = 0;
        committed_.action = p::Action::none;
        committed_.landed = false;
        committed_.deck.reset();
        publish();
        return p::CharacterStepStatus::waitingForCoverage;
    };
    if (terrain_.awaitingRoads()) {
        // An empty road/terrain transaction also collapses the rigid
        // interpolation interval without applying an outstanding impulse.
        if (!world_.snapshot().bodies.empty()) {
            const auto result = world_.step(gravity_, scene);
            if (result.status != r::Status::waitingForCoverage)
                throw std::logic_error("partial planetary coverage at player");
        }
        return freeze();
    }
    for (const auto &request : requests_) {
        const auto status = world_.impulseAt(request.target, request.impulse, request.point);
        if (status != r::ImpulseStatus::applied)
            throw std::logic_error("unexpected supply case generation or motion");
        ++pushes_;
    }
    requests_ = {};
    const auto step = world_.step(gravity_, scene);
    if (step.status == r::Status::waitingForCoverage)
        return freeze();
    if (step.status != r::Status::advanced)
        throw std::runtime_error("planetary rigid solver budget exhausted");

    const auto &pose = current();
    const auto state = actor_.locomotion().state();
    const bool swimming = state == p::LocomotionState::Swimming || state == p::LocomotionState::Underwater;
    p::LocomotionInput move;
    move.yaw = float(input.yaw.radians - committed_.consumed.radians);
    const V front = glm::angleAxis(move.yaw, pose.up) * pose.forward;
    move.move = input.forward * front + input.right * glm::cross(front, pose.up);
    const float speed = glm::length(move.move);
    if (speed > 1)
        move.move /= speed;
    move.gait = input.crouch && !swimming ? p::Gait::Crouch : input.sprint ? p::Gait::Sprint : p::Gait::Jog;
    move.paceSpeed = input.paceSpeed;
    move.jump = input.jump && !swimming;
    move.climb = input.climb;
    move.swimVertical = float(input.ascend) - float(input.crouch);
    const float height = pose.stance == p::Stance::standing ? 1.80f : 1.15f;
    p::LocomotionEnvironment env;
    auto water = [&](D foot, V up, std::uint64_t) { return waterAt(definition_, scene, foot, up, height); };
    env.water = std::ref(water);
    const auto motion = actor_.step(scene, world_, gravity_, env, move);
    const auto status = motion.movement.status;
    rejection_ = motion.movement.rejection;
    const auto consumed = status == p::CharacterStepStatus::advanced ? input.yaw : committed_.consumed;
    requests_ = motion.pushes;
    committed_ = p::capture(actor_, motion, world_, consumed);
    walked_ += arcDistance(committed_.previous.foot, current().foot, definition_.radius);
    publish();
    return status;
}
} // namespace omg::planet
