#include "engine/physics/character_climb.hpp"
#include "engine/physics/character_obstacles.hpp"
#include "engine/physics/character_snapshot.hpp"

namespace omg::physics::character_detail {
namespace {
using Reason = ClimbRejection;
using State = LocomotionState;

// The torso sweep already chose the wall. Probe that exact assembly so a
// nearby box or an unrelated deck cannot supply its top or far edge.
Trial<std::optional<rigid::Hit>> ray(const Motor &m, const std::optional<DeckSnapshot> &deck,
                                     V p, V direction, float length) {
    const D start = m.world(p), axis = m.frame.offset(direction);
    if (m.scene.coverage({start, start + double(length) * axis, 0}) == Coverage::pending)
        return std::unexpected(Status::waitingForCoverage);
    if (deck)
        return deck->probe({start, axis, length}, 1);
    const auto result = rigid::cast(m.scene, {start, axis, length});
    if (std::holds_alternative<rigid::Pending>(result))
        return std::unexpected(Status::waitingForCoverage);
    if (const auto *hit = std::get_if<rigid::Hit>(&result))
        return *hit;
    return std::nullopt;
}

// The same capsule follows these chords during playback. Each endpoint
// belongs to a path already swept from a known clear starting volume.
Trial<Plan> plan(Motor m, V start, const Contact &wall, V across, float crest,
                 State state, Stance stance, float maxDrop) {
    m.height = stance == Stance::standing ? m.cfg.standingHeight : m.cfg.crouchingHeight;
    const auto ledge = [&]() -> Ledge {
        if (const auto *triangle = std::get_if<TriangleSource>(&wall.source))
            return *triangle;
        const auto &s = std::get<BodySource>(wall.source).state.get();
        return BodyLedge{s.handle, s.current, m.interactions->world.geometry(s.handle)};
    };
    Traversal path{{}, 0, stance, state, ledge(), m.scene.scene(), m.scene.epoch(), m.world(wall.point)};
    V at = start;
    for (unsigned i = 0; i <= 4; ++i) {
        const float t = float(i) * .25f;
        const V end = start + across * t + vertical * (crest + .32f * t * (1 - t));
        const auto hit = m.sweep(at, end - at);
        if (!hit)
            return std::unexpected(hit.error());
        if (*hit)
            return (**hit).normal.z < 0 ? Reason::blockedCeiling : Reason::pathBlocked;
        path.waypoints[i] = m.world(end);
        at = end;
    }
    const auto landing = m.ground(at, crest + maxDrop);
    if (!landing)
        return std::unexpected(landing.error());
    if (landing->support != Support::grounded ||
        (state == State::Mantle && landing->foot.z <= start.z + m.cfg.stepHeight))
        return Reason::noLanding;
    if (state == State::Mantle) {
        if (const auto *box = std::get_if<BodyLedge>(&path.wall)) {
            const auto *body = landing->contact ? std::get_if<BodySource>(&landing->contact->source) : nullptr;
            if (!body || body->state.get().handle != box->handle)
                return Reason::noLanding;
        }
    }
    path.waypoints.back() = m.world(landing->foot);
    return path;
}

Trial<Plan> clearance(const Motor &m, V start, const Contact &wall, V across, float crest,
                      State state, float maxDrop) {
    if (m.height == m.cfg.standingHeight) {
        auto standing = plan(m, start, wall, across, crest, state, Stance::standing, maxDrop);
        if (!standing || std::holds_alternative<Traversal>(*standing) ||
            std::get<Reason>(*standing) != Reason::blockedCeiling)
            return standing;
    }
    return plan(m, start, wall, across, crest, state, Stance::crouching, maxDrop);
}

Trial<Progress> abortAt(const Motor &m, CharacterPose pose, Reason reason) {
    const auto ground = m.ground({}, 2 * m.cfg.skin);
    if (!ground)
        return std::unexpected(ground.error());
    return Progress{{pose, StanceChange::unchanged, {}, ground->support}, Action::aborted, reason};
}
} // namespace

Trial<Plan> detect(const Motor &m, V start, V direction, const LocomotionConfig &cfg, bool fromWater) {
    Motor torso = m;
    torso.height = std::min(m.height, 2 * m.cfg.radius + cfg.minClimb);
    const auto front = torso.sweep(start, direction * cfg.reach);
    if (!front)
        return std::unexpected(front.error());
    if (!*front)
        return Reason::noLedge;
    const Contact &wall = **front;
    if (std::holds_alternative<DoorSource>(wall.source))
        return Reason::pathBlocked;
    std::optional<DeckSnapshot> deck;
    if (const auto *body = std::get_if<BodySource>(&wall.source)) {
        const auto &s = body->state.get();
        if (glm::length(pointVelocity(s, m.world(wall.point))) * m.cfg.fixedDelta > m.cfg.skin)
            return Reason::targetChanged;
        deck.emplace(m.interactions->world, s.handle, Status::advanced);
    }
    const float incidence = -glm::dot(direction, wall.normal);
    if (incidence < .7f || std::abs(wall.normal.z) > .25f)
        return Reason::oblique;
    const float distance = glm::dot(start - wall.point, wall.normal) / incidence;
    // A box settled on sloped ground leans with the terrain. Follow the
    // measured wall plane to its crest instead of sampling its front side.
    const V alongWall = vertical + direction * (wall.normal.z / incidence);
    const V above = start + direction * distance + alongWall * (cfg.maxMantle + .02f);
    const auto top = ray(m, deck, above + direction * .01f, -glm::normalize(alongWall),
                         (cfg.maxMantle + .02f) * glm::length(alongWall));
    if (!top)
        return std::unexpected(top.error());
    if (!*top || m.frame.point((**top).point).z <= start.z + tolerance) {
        const auto high = ray(m, deck, above - direction * .03f, direction, .06f);
        if (!high)
            return std::unexpected(high.error());
        return *high ? Reason::tooHigh : Reason::noLedge;
    }
    const float height = m.frame.point((**top).point).z - start.z;
    if (height > cfg.maxMantle + tolerance)
        return Reason::tooHigh;
    if (height + m.cfg.skin + tolerance < cfg.minClimb)
        return Reason::noLedge;
    if (std::abs(glm::dot((**top).normal, m.frame.axes[2])) < m.limit)
        return Reason::steepTop;

    const float frontEdge = distance + height * wall.normal.z / incidence;
    const V lip = start + direction * frontEdge;
    // Sample the connected top until the first drop. Refine the far edge
    // before testing the full footprint on either side of the thickness limit.
    const float inset = (m.radius() + .1f) / incidence;
    const float span = std::max(cfg.vaultThickness, inset + m.radius()) + .01f;
    float last = .01f, level = height, highest = height;
    std::optional<float> edge;
    auto sample = [&](float offset) {
        return ray(m, deck, lip + direction * offset + vertical * (level + .1f), -vertical, .2f);
    };
    while (last < span) {
        const float x = std::min(last + .05f, span);
        auto hit = sample(x);
        if (!hit)
            return std::unexpected(hit.error());
        if (!*hit) {
            float lo = last, hi = x;
            for (int i = 0; i < 12; ++i) {
                const float mid = .5f * (lo + hi);
                auto inner = sample(mid);
                if (!inner)
                    return std::unexpected(inner.error());
                if (*inner)
                    lo = mid;
                else
                    hi = mid;
            }
            edge = lo;
            break;
        }
        if (std::abs(glm::dot((**hit).normal, m.frame.axes[2])) < m.limit)
            return Reason::steepTop;
        level = m.frame.point((**hit).point).z - start.z;
        highest = std::max(highest, level);
        last = x;
    }
    if (highest > cfg.maxMantle + tolerance)
        return Reason::tooHigh;
    const float crest = highest + .05f;
    const bool thin = edge && *edge <= cfg.vaultThickness;
    if (!fromWater && thin && highest <= cfg.maxVault) {
        auto vault = clearance(m, start, wall, direction * (frontEdge + *edge + inset), crest,
                               State::Vault, cfg.maxVault);
        if (!vault || std::holds_alternative<Traversal>(*vault) || *edge < inset + m.radius())
            return vault;
    }
    if (edge && *edge < inset + m.radius())
        return thin ? Reason::noLanding : Reason::tooThick;
    return clearance(m, start, wall, direction * (frontEdge + inset), crest, State::Mantle, 0);
}

Trial<Progress> follow(const Motor &m, CharacterPose pose, Traversal &path, float speed) {
    const auto &scene = m.scene;
    if (scene.scene() != path.scene)
        return abortAt(m, pose, Reason::targetChanged);
    const Sweep wall{path.contact, path.contact, m.cfg.skin};
    const D target = path.waypoints.back();
    const Sweep landing{target, target + m.frame.axes[2] * double(m.height), m.radius()};
    if (scene.coverage(wall) == Coverage::pending || scene.coverage(landing) == Coverage::pending)
        return std::unexpected(Status::waitingForCoverage);
    if (const auto *body = std::get_if<BodyLedge>(&path.wall)) {
        const auto &world = m.interactions->world;
        const auto *s = world.state(body->handle);
        if (!s || world.geometry(body->handle) != body->geometry)
            return abortAt(m, pose, Reason::targetChanged);
        // Compare the original material points, not per-step increments.
        // A slowly creeping or tipping box must invalidate a world-space arc.
        const auto turn = glm::dquat(s->current.rotation) * glm::inverse(glm::dquat(body->pose.rotation));
        auto changed = [&](D p) {
            const auto offset = p - body->pose.center;
            return glm::length((s->current.center - body->pose.center) + (turn * offset - offset)) >
                   m.cfg.skin;
        };
        if (changed(path.contact) || changed(target))
            return abortAt(m, pose, Reason::targetChanged);
    } else if (!scene.unchanged(wall, path.epoch)) {
        struct Source {
            const TriangleSource &triangle;
            bool found{};
        } source{std::get<TriangleSource>(path.wall)};
        scene.visit(path.contact - double(m.cfg.skin), path.contact + double(m.cfg.skin), &source,
                    [](void *ctx, const rigid::CookedChunk &chunk, const rigid::WorldTriangle &tri) {
                        auto &s = *static_cast<Source *>(ctx);
                        s.found |= chunk.key == s.triangle.chunk && tri.feature == s.triangle.feature &&
                                   chunk.geometryRevision == s.triangle.revision;
                    });
        if (!source.found)
            return abortAt(m, pose, Reason::targetChanged);
    }
    if (!scene.unchanged(landing, path.epoch)) {
        const V destination = m.frame.point(target);
        const auto floor = m.ground(destination + vertical * .01f, .02f);
        if (!floor)
            return std::unexpected(floor.error());
        if (floor->support != Support::grounded || glm::length(floor->foot - destination) > m.cfg.skin)
            return abortAt(m, pose, Reason::targetChanged);
    }
    path.epoch = scene.epoch();
    const V delta = m.frame.point(path.waypoints[path.segment]);
    const float length = glm::length(delta);
    const float stride = speed * m.cfg.fixedDelta;
    const bool reached = length <= stride;
    const V move = reached ? delta : delta * (stride / length);
    const bool last = path.segment + 1 == path.waypoints.size();
    auto contact = m.sweep({}, move);
    if (!contact)
        return std::unexpected(contact.error());
    if (*contact && !(last && reached && (**contact).normal.z >= m.limit &&
                      (1 - (**contact).fraction) * length <= m.cfg.skin))
        return abortAt(m, pose, Reason::pathBlocked);

    const V end = *contact ? move * (**contact).fraction : move;
    if (!reached && m.world(end) == pose.foot)
        return abortAt(m, pose, Reason::noProgress);
    if (reached && last) {
        auto ground = m.ground(end, 2 * m.cfg.skin);
        if (!ground)
            return std::unexpected(ground.error());
        if (ground->support != Support::grounded)
            return abortAt(m, pose, Reason::noLanding);
        pose.foot = m.world(ground->foot);
        return Progress{{pose, StanceChange::unchanged, {}, Support::grounded}, Action::completed, {}};
    }
    if (reached)
        ++path.segment;
    pose.foot = m.world(end);
    return Progress{{pose, StanceChange::unchanged, V(m.frame.offset(end)) / m.cfg.fixedDelta,
                     Support::airborne}, Action::progressing, {}};
}
} // namespace omg::physics::character_detail
