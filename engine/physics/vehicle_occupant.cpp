#include "engine/physics/vehicle_tire.hpp"
#include "engine/physics/character_obstacles.hpp"
#include <algorithm>
#include <cmath>
#include <expected>

namespace omg::physics::vehicle::detail {
namespace cd = character_detail;
namespace r = rigid;
using D = glm::dvec3;
using V = glm::vec3;
using M = glm::mat3;
using enum OccupantState;
namespace {
glm::dmat3 axes(const VehicleSnapshot &s) {
    return glm::mat3_cast(glm::normalize(glm::dquat(s.pose.rotation)));
}
D point(const Vehicle &v, V local) {
    return v.current.pose.center + axes(v.current) * D(local - v.spec.com);
}
V velocity(const VehicleSnapshot &s, D p) {
    return s.velocity + glm::cross(s.spin, V(p - s.pose.center));
}
bool tooFast(const Vehicle &v, unsigned door) {
    return glm::length(velocity(v.current, point(v, v.spec.doors[door].hinge))) > v.spec.maxSafeExitSpeed;
}
enum class Clearance { clear, blocked, pending };
Clearance arc(const DoorLeaf &door, float target, const Vehicle &v, const DoorScene &env,
              const CharacterCoupling *boarding) {
    auto &frame = door.hinge();
    const auto turn = glm::mat3_cast(glm::angleAxis(door.angle(), cd::vertical));
    const V spin = cd::vertical * (target - door.angle());
    for (auto &box : door.boxes()) {
        const r::Shape shape = r::Box{box.half};
        const V offset = turn * box.center;
        const r::MovingShape rotor{shape, offset, turn, {}, spin, offset};
        const double radius = glm::length(D(glm::abs(box.center) + box.half));
        const D lo = frame.origin - D(radius), hi = frame.origin + D(radius);
        if (env.view.coverage({frame.origin, frame.origin, float(radius)}) == Coverage::pending)
            return Clearance::pending;
        bool hit = false;
        auto facet = [&](const r::WorldTriangle &t) {
            if (hit)
                return;
            const r::Facet f{frame.point(t.a), frame.point(t.b), frame.point(t.c)};
            if (r::continuous_detail::separation(rotor, f).distance <= 0) {
                hit = true;
                return;
            }
            try {
                hit = r::sweep(rotor, f, 1).has_value();
            } catch (const r::SweepExhausted &) {
                hit = true;
            }
        };
        env.view.visit(lo, hi, &facet, [](void *arg, const r::CookedChunk &, const r::WorldTriangle &t) {
            (*static_cast<decltype(facet) *>(arg))(t);
        });
        if (hit)
            return Clearance::blocked;
        auto part = [&](const r::PartView &p) {
            if (hit || p.state.handle == v.body || p.filter.layer != r::Layer::core ||
                !(p.filter.mask & 1u) || !p.filter.group)
                return;
            const auto &pose = p.state.current;
            const M a = M(glm::transpose(frame.axes)) * glm::mat3_cast(pose.rotation);
            const r::MovingShape other{
                p.shape, frame.point(pose.center) + a * p.offset, a * p.axes, {}, {}};
            hit = r::continuous_detail::separation(rotor, other).distance <= 0 ||
                  !std::holds_alternative<std::monostate>(r::sweepMotion(rotor, other, 1, .001f));
        };
        env.world.visitParts(lo, hi, &part, [](void *arg, const r::PartView &p) {
            (*static_cast<decltype(part) *>(arg))(p);
        });
        if (hit)
            return Clearance::blocked;
    }
    auto check = [&](const CharacterCoupling &c) {
        const auto &cfg = c.config().locomotion.body;
        const auto &pose = c.controller().current();
        const cd::Motor motor{env.view,
                              cfg,
                              {pose.foot, glm::dmat3(cd::basis(pose))},
                              std::cos(glm::radians(cfg.maxSlopeDegrees)),
                              pose.stance == Stance::standing ? cfg.standingHeight : cfg.crouchingHeight};
        // turnDoor tests an actual capsule against panel and handle. It only
        // proposes an angle; publishing belongs to the vehicle transaction.
        auto copy = door;
        auto trial = cd::turnDoor(motor, {copy, target});
        if (!trial)
            return trial.error() == CharacterStepStatus::waitingForCoverage ? Clearance::pending
                                                                            : Clearance::blocked;
        return trial->status == DoorStatus::doorBlocked ? Clearance::blocked : Clearance::clear;
    };
    if (boarding) {
        auto result = check(*boarding);
        if (result != Clearance::clear)
            return result;
    }
    for (const auto &ped : env.nearby) {
        if (&ped == boarding || ped.inGrid() || ped.seated())
            continue;
        auto result = check(ped);
        if (result != Clearance::clear)
            return result;
    }
    return Clearance::clear;
}
struct Access {
    CharacterPose pose;
    float angle;
};
using Path = std::expected<Access, Clearance>;
Clearance failure(CharacterStepStatus e) {
    return e == CharacterStepStatus::waitingForCoverage ? Clearance::pending : Clearance::blocked;
}
Path access(const Vehicle &v, unsigned index, const CharacterCoupling &c, bool boarding,
            const DoorScene &env, bool finalPose = false) {
    const auto &d = v.spec.doors[index];
    auto door = leaf(v, index);
    float angle = finalPose ? door.angle() : d.angle;
    auto arcResult = arc(door, angle, v, env, boarding ? &c : nullptr);
    if (!finalPose && arcResult == Clearance::blocked && d.minimum < std::abs(angle)) {
        angle = std::copysign(d.minimum, d.angle);
        arcResult = arc(door, angle, v, env, boarding ? &c : nullptr);
    }
    if (arcResult != Clearance::clear)
        return std::unexpected(arcResult);
    const auto &cfg = c.config().locomotion.body;
    const double side = std::copysign(1., d.hinge.y);
    const D anchor = door.hinge().origin;
    const V g = env.gravity.at(anchor);
    if (g == V(0))
        throw std::domain_error("vehicle access requires gravity");
    const D up = -glm::normalize(D(g));
    auto basis = axes(v.current);
    if (glm::dot(up, basis[2]) < .7)
        return std::unexpected(Clearance::blocked);
    const D left = glm::normalize(glm::cross(up, basis[0]));
    const D forward = glm::cross(left, up);
    // Stand behind the trailing edge, clear even while the leaf closes.
    const D target = anchor - basis[0] * (d.length + cfg.radius + .07) + left * (side * (cfg.radius + .36));
    const D origin = target - up * (v.spec.half.z - .25);
    cd::Interactions ctx{env.world, c.config(), c.id(), 0, {}, cd::DoorPose{door, angle, DoorStatus::moved},
                         {}};
    cd::Motor motor{
        env.view,           cfg, {origin, {forward, left, up}}, std::cos(glm::radians(cfg.maxSlopeDegrees)),
        cfg.standingHeight, &ctx};
    auto free = motor.recover();
    if (!free)
        return std::unexpected(failure(free.error()));
    if (*free != V(0))
        return std::unexpected(Clearance::blocked);
    auto floor = motor.ground({}, 1.13f);
    if (!floor)
        return std::unexpected(failure(floor.error()));
    if (floor->support != Support::grounded)
        return std::unexpected(Clearance::blocked);
    const D foot = motor.world(floor->foot);
    for (const auto &ped : env.nearby) {
        if (&ped == &c || ped.inGrid() || ped.seated())
            continue;
        const auto delta = ped.controller().current().foot - foot;
        const auto &other = ped.config().locomotion.body;
        const double height = glm::dot(delta, up);
        if (height < cfg.standingHeight && height > -other.standingHeight &&
            glm::length(delta - up * height) < cfg.radius + other.radius)
            return std::unexpected(Clearance::blocked);
    }
    // Sweep the human through the open aperture, including thin railings
    // between the sill and the landing. Only the host chassis is excluded.
    auto clearTo = [&](D end) -> Clearance {
        const V start = floor->foot + cd::vertical * (cfg.skin * 2);
        auto hit = motor.sweep(start, motor.frame.point(end) - start);
        if (!hit)
            return failure(hit.error());
        return *hit ? Clearance::blocked : Clearance::clear;
    };
    ctx.exclude = v.body;
    const D aperture =
        anchor - basis[0] * (.72 * d.length) - left * (side * .14) - up * (v.spec.half.z - .25);
    auto passage = clearTo(aperture);
    if (passage != Clearance::clear)
        return std::unexpected(passage);
    if (boarding) {
        ctx.exclude.reset();
        const auto from = c.controller().current().foot;
        if (glm::length(from - foot) > 1.25)
            return std::unexpected(Clearance::blocked);
        auto approach = clearTo(from + up * .04);
        if (approach != Clearance::clear)
            return std::unexpected(approach);
    }
    return Access{{foot, V(up), V(forward)}, angle};
}
bool opening(OccupantState s) {
    return s == OpeningToBoard || s == OpeningToExit;
}
} // namespace

void updateGrid(VehicleSnapshot &s) {
    s.grid.emplace(r::LocalFrame{s.pose.center, axes(s)}, D(s.velocity), D(s.spin), s.acceleration,
                   s.angularAcceleration);
}
DoorLeaf leaf(const Vehicle &v, unsigned index) {
    const auto &d = v.spec.doors[index];
    const D z = glm::normalize(D(d.axis)), y = glm::normalize(glm::cross(z, D(1, 0, 0))),
            x = glm::cross(y, z);
    const auto hinge = r::LocalFrame{point(v, d.hinge), axes(v.current) * glm::dmat3(x, y, z)};
    return DoorLeaf{hinge,
                    {{-.5f * d.length, 0, 0}, {.5f * d.length, .5f * d.thickness, .5f * d.height}},
                    {{-.81f * d.length, std::copysign(.5f * d.thickness + .035f, d.hinge.y), .07f},
                     {.085f, .035f, .032f}},
                    v.current.doors[index]};
}
bool Passengers::occupied() const {
    return std::ranges::any_of(links, [](const SeatBinding &link) { return link.rider; });
}
bool Passengers::contains(BodyId id) const {
    return std::ranges::any_of(
        links, [&](const SeatBinding &link) { return link.rider && link.rider->id() == id; });
}
// The leading passenger stands just aft of the leaf. A rear leaf
// on that side can sweep through the same capsule even at full opening.
static bool reserved(const Vehicle &v, unsigned door) {
    const auto sameSide = [&](unsigned i) {
        return v.spec.doors[door].hinge.y * v.spec.doors[i].hinge.y > 0;
    };
    for (unsigned i = 0; i < v.spec.doorCount; ++i)
        if (i != door && v.current.doors[i] != 0 && sameSide(i))
            return true;
    return std::ranges::any_of(v.passengers.links, [&](const SeatBinding &link) {
        return opening(link.phase) && sameSide(link.door);
    });
}
BoardStatus board(Vehicle &v, unsigned seat, CharacterCoupling &c, const DoorScene &env) {
    const unsigned door = v.spec.seats[seat].door;
    if (reserved(v, door))
        return BoardStatus::busy;
    if (tooFast(v, door))
        return BoardStatus::movingTooFast;
    if (glm::distance(c.controller().current().foot, point(v, v.spec.doors[door].hinge)) > 2.6)
        return BoardStatus::outOfReach;
    const auto path = access(v, door, c, true, env);
    if (!path)
        return path.error() == Clearance::pending ? BoardStatus::waitingForCoverage
                                                  : BoardStatus::doorBlocked;
    v.passengers.links[seat] = {&c, OpeningToBoard, door};
    return BoardStatus::opening;
}
DisembarkStatus exit(Vehicle &v, unsigned seat, const DoorScene &env) {
    auto &link = v.passengers.links[seat];
    const unsigned preferred = v.spec.seats[seat].door;
    if (tooFast(v, preferred))
        return DisembarkStatus::movingTooFast;
    for (unsigned i = 0; i < v.spec.doorCount; ++i) {
        const auto door = (preferred + i) % v.spec.doorCount;
        if (reserved(v, door) || tooFast(v, door))
            continue;
        auto path = access(v, door, *link.rider, false, env);
        if (!path) {
            if (path.error() == Clearance::pending)
                return DisembarkStatus::waitingForCoverage;
            continue;
        }
        link.phase = OpeningToExit;
        link.door = door;
        return DisembarkStatus::opening;
    }
    return DisembarkStatus::allExitsBlocked;
}
Coverage doors(Vehicle &v, const DoorScene &env, double dt) {
    auto &out = v.trial;
    if (!v.passengers.occupied() && v.current.doors == std::array<float, maxDoors>{})
        return Coverage::ready;
    std::array<bool, maxDoors> active{};
    for (unsigned i = 0; i < v.spec.seatCount; ++i) {
        auto &link = v.passengers.links[i];
        if (!link.rider)
            continue;
        auto &s = out.seats[i];
        s = {link.rider->id(), link.phase, link.door};
        if (!opening(link.phase))
            continue;
        auto path = access(v, link.door, *link.rider, link.phase == OpeningToBoard, env);
        if (!path && path.error() == Clearance::pending)
            return Coverage::pending;
        if (!path || tooFast(v, link.door)) {
            if (link.phase == OpeningToBoard)
                s = {};
            else
                s.state = Seated;
            continue;
        }
        active[link.door] = true;
        const float increment = float(v.spec.doors[link.door].angularSpeed * dt);
        auto &angle = out.doors[link.door];
        if (std::abs(angle - path->angle) <= increment) {
            angle = path->angle;
            if (link.phase == OpeningToBoard)
                s.state = Seated;
            else
                s = {};
        } else
            angle += std::copysign(increment, path->angle - angle);
    }
    for (unsigned i = 0; i < v.spec.doorCount; ++i) {
        auto &angle = out.doors[i];
        if (active[i] || !angle)
            continue;
        const float target =
            angle -
            std::copysign(std::min(std::abs(angle), float(v.spec.doors[i].angularSpeed * dt)), angle);
        auto result = arc(leaf(v, i), target, v, env, nullptr);
        if (result == Clearance::pending)
            return Coverage::pending;
        if (result == Clearance::clear)
            angle = target;
    }
    return Coverage::ready;
}
void publishSeats(Vehicle &v, VehicleHandle h, std::vector<VehicleEvent> &events, const DoorScene &env) {
    for (unsigned i = 0; i < v.spec.seatCount; ++i) {
        auto &link = v.passengers.links[i];
        if (!link.rider)
            continue;
        auto &snapshot = v.current.seats[i];
        std::optional<CharacterPose> landing;
        // A moving obstacle may have entered the transfer path during the
        // committed rigid interval. Never bind to a stale support or angle.
        if ((snapshot.state == Outside && link.phase == OpeningToExit) ||
            (snapshot.state == Seated && link.phase == OpeningToBoard)) {
            const auto path = access(v, link.door, *link.rider, link.phase == OpeningToBoard, env, true);
            if (!path && path.error() == Clearance::pending) {
                snapshot = {link.rider->id(), link.phase, link.door};
            } else if (!path || tooFast(v, link.door)) {
                snapshot = link.phase == OpeningToBoard ? SeatState{}
                                                        : SeatState{link.rider->id(), Seated, link.door};
            } else
                landing = path->pose;
        }
        const auto state = snapshot.state;
        const auto id = link.rider->id();
        if (state == Outside) {
            if (link.phase == OpeningToExit) {
                auto speed = velocity(v.current, landing->foot);
                speed = cd::tangent(speed, landing->up);
                const auto length = glm::length(speed);
                if (length > v.spec.maxSafeExitSpeed)
                    speed *= v.spec.maxSafeExitSpeed / length;
                link.bind(*landing, speed, false);
                events.emplace_back(DisembarkEvent{h, id, i, link.door});
                if (!i)
                    v.latched = {};
            }
            link = {};
            continue;
        }
        if (state == Seated && link.phase == OpeningToBoard)
            events.emplace_back(BoardEvent{h, id, i, link.door});
        if (state != OpeningToBoard) {
            const auto a = axes(v.current);
            const auto seat = point(v, v.spec.seats[i].position);
            link.bind({seat, V(a[2]), V(a[0]), Stance::crouching}, velocity(v.current, seat), true);
        }
        link.phase = state;
    }
}
} // namespace omg::physics::vehicle::detail
