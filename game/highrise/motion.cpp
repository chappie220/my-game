#include "game/highrise/motion.hpp"
#include "engine/persistence/world_save.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace omg::highrise {
namespace {
namespace walk = city::home;
using V = walk::Vec;
using P = city::Point;
using Sound = walk::DoorEvent::Kind;
constexpr double eyeHeight = 1.6;
V vec(Point p) { return {p.x, p.y, p.z}; }
Point point(V v) { return {v.x, v.y, v.z}; }
P xy(Point p) { return {p.x, p.y}; }
P front(double a) { return {std::cos(a), std::sin(a)}; }
P perp(P d) { return {-d.y, d.x}; }

walk::OrientedBody collider(const Box &b) {
    auto h = vec(b.half);
    if (b.pitch) {
        // Enclose sloped handrails in a vertical prism.
        const auto c = std::abs(std::cos(b.pitch)), s = std::abs(std::sin(b.pitch));
        h = {h.x, c * h.y + s * h.z, c * h.z + s * h.y};
    }
    const V z{0, 0, b.center.z};
    return {{z - h, z + h}, xy(b.center), b.yaw};
}

walk::Box bounds(const walk::OrientedBody &b) {
    auto h = b.local.size() * .5;
    const auto u = glm::abs(front(b.yaw));
    auto radius = V{glm::dot(u, P(h)), glm::dot(u, P{h.y, h.x}), h.z};
    return {{b.origin - P(radius), b.local.lo.z}, {b.origin + P(radius), b.local.hi.z}};
}

// Distance to the near point of a body, measured in fractions of the
// interaction ray. Returns infinity for a miss, including parallel rays.
double ray(const walk::OrientedBody &b, V a, V d) {
    const auto u = front(b.yaw), v = perp(u);
    const auto p = P(a) - b.origin;
    a = {glm::dot(p, u), glm::dot(p, v), a.z};
    d = {glm::dot(P(d), u), glm::dot(P(d), v), d.z};
    double lo = 0., hi = 1.;
    constexpr auto miss = std::numeric_limits<double>::infinity();
    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-10) {
            if (a[i] <= b.local.lo[i] || a[i] >= b.local.hi[i])
                return miss;
        } else {
            auto l = (b.local.lo[i] - a[i]) / d[i], h = (b.local.hi[i] - a[i]) / d[i];
            lo = std::max(lo, std::min(l, h));
            hi = std::min(hi, std::max(l, h));
            if (lo >= hi)
                return miss;
        }
    }
    return lo;
}

bool touches(const Box &a, const Box &b) {
    if (std::abs(a.center.z - b.center.z) >= a.half.z + b.half.z - 1e-7)
        return false;
    const auto delta = xy(a.center) - xy(b.center);
    auto extent = [](P t, P u, Point h) {
        return std::abs(glm::dot(t, u)) * h.x + std::abs(glm::dot(t, perp(u))) * h.y;
    };
    auto u = front(a.yaw), v = front(b.yaw);
    for (auto t : {u, perp(u), v, perp(v)})
        if (std::abs(glm::dot(t, delta)) >= extent(t, u, a.half) + extent(t, v, b.half) - 1e-7)
            return false;
    return true;
}

// A portal is one interaction even for the two glass leaves at the street.
// Door's canonical Y is the panel's long axis; its -X points into the room.
struct Gate {
    const Portal &portal;
    P u, n;
    std::array<walk::Door, 2> doors{};
    double pos{}, goal{};
    bool bolted{};
    walk::DoorTravel travel;
    std::vector<const Box *> nearby;

    explicit Gate(const Portal &p) : portal(p), u{p.inward.y, -p.inward.x}, n(xy(p.inward)) {
        for (int i = 0; i < count(); ++i) {
            auto &d = doors[i];
            const auto w = p.width / count();
            auto edge = -p.width * .5 + i * w;
            d.from = 1; // Suppress the legacy single-house sidelight width limit.
            d.closed = {{-.02, edge, p.center.z}, {.02, edge + w, p.center.z + p.height}};
        }
    }
    int count() const { return portal.kind == Kind::Entrance ? 2 : 1; }
    void pin(int sign, int into) {
        for (int i = 0; i < count(); ++i) {
            auto &d = doors[i];
            auto side = count() == 2 ? (i ? 1 : -1) : sign;
            d.hinge = {0., side * (portal.width * .5 - .044)};
            d.sweep = -side * into * std::numbers::pi * .5;
        }
    }
    Box box(int index, double fraction, bool handle = false) const {
        const auto &d = doors[index];
        const auto b = d.bodies()[handle ? 1 : 0];
        const auto h = b.size() * .5;
        const auto c = d.rotate(P(b.center()), fraction);
        auto material = portal.kind == Kind::Entrance ? "glazing" : "door";
        return {point(V{xy(portal.center) + u * c.y - n * c.x, b.center().z}),
                {h.y, h.x, h.z}, std::atan2(u.y, u.x) + d.angle(fraction), material, true};
    }
    bool safe(V feet, double next) const {
        const P p = P(feet) - xy(portal.center);
        const V local{-glm::dot(p, n), glm::dot(p, u), feet.z};
        for (int i = 0; i < count(); ++i)
            if (!walk::doorClear(doors[i], pos, next, local))
                return false;
        return true;
    }
    bool clearAt(double f, std::span<const Gate> others = {}) const {
        for (int i = 0; i < count(); ++i) {
            const auto slab = box(i, f), handle = box(i, f, true);
            auto blocks = [&](const Box &b) { return touches(slab, b) || touches(handle, b); };
            for (auto *b : nearby)
                if (blocks(*b)) return false;
            for (const auto &g : others) {
                if (&g == this || g.portal.level != portal.level ||
                    glm::distance(xy(portal.center), xy(g.portal.center)) >
                        1.3 * (portal.width + g.portal.width)) continue;
                for (int j = 0; j < g.count(); ++j)
                    if (blocks(g.box(j, g.pos)) || blocks(g.box(j, g.pos, true)))
                        return false;
            }
        }
        return true;
    }
    void choose(const Scene &scene) {
        // Per-opening handedness depends on the actual furnished unit.
        auto collect = [&](const Box &b) {
            if (!b.solid || b.walkable || b.center.z + b.half.z <= portal.center.z ||
                b.center.z - b.half.z >= portal.center.z + portal.height)
                return;
            if (glm::distance(xy(b.center), xy(portal.center)) <
                portal.width + .11 + std::hypot(b.half.x, b.half.y))
                nearby.push_back(&b);
        };
        for (const auto &p : scene.props) collect(p.box);
        for (const auto &b : scene.shell) collect(b);
        // The fire door opens onto the public side. The paired entrance has
        // its hinges at opposite jambs; the leaves share one sweep phase.
        const int prefer = portal.kind == Kind::Fire ? -1 : 1;
        for (const int into : {prefer, -prefer})
            for (const int side : {-1, 1}) {
                pin(side, into);
                bool hit = false;
                for (unsigned a = 0; a <= 90 && !hit; a += 2)
                    hit = !clearAt(walk::Door::travel(a));
                if (!hit) return;
            }
        throw std::invalid_argument("no safe swing for highrise portal at " +
                                    std::to_string(portal.center.x) + "," +
                                    std::to_string(portal.center.y) + "," +
                                    std::to_string(portal.center.z));
    }
};

struct Obstacle {
    walk::OrientedBody body;
    walk::Box aabb;
    bool support{};
    explicit Obstacle(const Box &b) : body(collider(b)), aabb(bounds(body)), support(b.walkable) {}
};

// Cache a conservative subset of the same static solids for continuous
// sweeps. Anchor margin covers 100 ms sprint (385 mm), capsule (260 mm)
// and two 210 mm risers, in addition to 0.75 m between cache refills.
struct Nearby {
    walk::Plan plan;
    std::vector<walk::OrientedBody> bodies;
    V anchor{1.e9};
    std::size_t fixed{};
    bool changed{true};

    walk::Collision get(const std::vector<Obstacle> &all, const std::vector<Gate> &gates, V p) {
        if (glm::any(glm::greaterThan(glm::abs(p - anchor), V{.75}))) {
            anchor = p;
            bodies.clear();
            plan.surfaces.clear();
            plan.barriers.clear();
            for (const auto &o : all) {
                if (glm::any(glm::greaterThan(o.aabb.lo, p + V{1.5, 1.5, 4.5})) ||
                    glm::any(glm::lessThan(o.aabb.hi, p - V{1.5, 1.5, 1.5}))) continue;
                if (o.support)
                    plan.surfaces.push_back(o.aabb);
                else if (o.body.yaw == 0.)
                    plan.barriers.push_back(o.aabb);
                else
                    bodies.push_back(o.body);
            }
            fixed = bodies.size();
            changed = true;
        }
        if (changed) {
            bodies.resize(fixed);
            for (const auto &gate : gates) {
                if (glm::distance(anchor, vec(gate.portal.center)) > 5.) continue;
                for (int i = 0; i < gate.count(); ++i) {
                    bodies.push_back(collider(gate.box(i, gate.pos)));
                    bodies.push_back(collider(gate.box(i, gate.pos, true)));
                }
            }
            changed = false;
        }
        return {plan, {}, {}, {}, bodies, 2. * height(0) / 18. + 1e-7};
    }
};
} // namespace

struct Motion::State {
    const Scene &scene;
    std::vector<Gate> gates;
    std::vector<walk::DoorEvent> events;
    std::vector<Obstacle> solids;
    mutable Nearby nearby;
    V feet{};
    double yaw{}, pitch{}, eyeZ{};
    int peek{-1};
    bool obstruction{};
    TravelStats stats;
    std::vector<bool> entered;
    bool residentAccess;

    explicit State(const Scene &s,bool resident) : scene(s),residentAccess(resident) {
        const bool tower=s.shopFrontage<0;
        const int minFloors=s.mixedUse?3:4, maxFloors=s.mixedUse?5:6;
        if (s.portals.empty() || s.portals.front().kind != Kind::Entrance ||
            (tower ? s.floors < minFloors || s.floors > maxFloors || int(s.cores.size()) != s.floors
                   : s.floors != 1 || !s.cores.empty()))
            throw std::invalid_argument("incomplete highrise");
        entered.resize(s.units.size());
        for (auto &b : s.shell) {
            if (b.walkable && (b.yaw || b.pitch))
                throw std::invalid_argument("non-axis-aligned highrise support");
            if (b.walkable || b.solid) solids.emplace_back(b);
        }
        for (auto &a : s.props)
            if (a.box.solid) solids.emplace_back(a.box);
        for (auto &p : s.portals)
            gates.emplace_back(p).choose(s);
        feet = vec(s.entry) - 2. * vec(s.portals.front().inward);
        yaw = std::atan2(gates.front().n.y, gates.front().n.x);
        eyeZ = feet.z + eyeHeight;
        if (!walk::canStand(collision(), feet))
            throw std::invalid_argument("highrise spawn obstructed");
    }

    walk::Collision collision() const { return nearby.get(solids, gates, feet); }
    V facing() const { return {front(yaw) * std::cos(pitch), std::sin(pitch)}; }
    V eye() const { return {P(feet), eyeZ}; }
    int level() const {
        int i = 0;
        while (i + 1 < scene.floors && feet.z + 1e-7 >= altitude(scene,i + 1)) ++i;
        return i;
    }

    bool visible(V target, int skip) const {
        const auto delta = target - eye();
        for (auto &o : solids)
            if (ray(o.body, eye(), delta) < .9999) return false;
        for (int i = 0; i < int(gates.size()); ++i) {
            if (i == skip) continue;
            auto &g = gates[i];
            for (int j = 0; j < g.count(); ++j)
                if (ray(collider(g.box(j, g.pos)), eye(), delta) < .9999)
                    return false;
        }
        return true;
    }

    // Accept the open aperture as well as the displaced panel for closing
    // a parked leaf. A nearer physical obstacle blocks either interaction.
    int target() const {
        int selected = -1;
        double best = 2.01;
        const auto d = facing() * 2.02;
        for (int i = 0; i < int(gates.size()); ++i) {
            auto &g = gates[i];
            if (glm::distance(P(feet), xy(g.portal.center)) > 3.4 ||
                std::abs(feet.z - g.portal.center.z) > .75) continue;
            for (int j = 0; j < g.count(); ++j)
                for (double f : {g.pos, 0.}) {
                    auto box = g.box(j, f);
                    box.half.x += .04; // Include the narrow joint between paired leaves.
                    const auto t = ray(collider(box), eye(), d);
                    if (t * 2.02 < best && visible(eye() + t * d, i)) {
                        selected = i;
                        best = t * 2.02;
                    }
                }
        }
        return selected;
    }
    int button() const {
        if(scene.cores.empty()) return -1;
        const int f = level();
        for (int i : {0, 1}) {
            const auto p = vec(scene.cores[f].lifts[i]) + V{.82, -.046, 1.15};
            auto delta = p - eye();
            double along = glm::dot(delta, facing());
            if (feet.y >= p.y || glm::length(delta) > 1.9 || along <= .0 ||
                glm::length(delta - along * facing()) > .20) continue;
            if (visible(p, -1)) return i;
        }
        return -1;
    }
    void ride(int bank, bool down) {
        const int next = (level() + (down ? scene.floors - 1 : 1)) % scene.floors;
        const V landing = vec(scene.cores[next].lifts[bank]) + V{0., -1.08, 0.};
        if (!walk::canStand(nearby.get(solids, gates, landing), landing)) {
            obstruction = true;
            return;
        }
        feet = landing;
        eyeZ = feet.z + eyeHeight;
        ++stats.rides;
    }
    int inside(bool viewer) const {
        const int i = target();
        if (i < 0) return -1;
        const auto &g = gates[i];
        if (g.portal.kind != Kind::Apartment || g.pos > 0. || g.goal > 0.) return -1;
        const auto v = vec(g.portal.center) + V{0, 0, walk::Door::viewerHeight} - eye();
        if (glm::dot(P(v), g.n) >= -.08 || glm::length(v) > (viewer ? 1.05 : 1.55))
            return -1;
        if (viewer && (std::abs(glm::dot(P(v), g.u)) > .4 ||
                       glm::dot(v, facing()) < .91 * glm::length(v))) return -1;
        return i;
    }
    void emit(const Gate &gate, Sound kind) {
        events.push_back({kind, std::uint64_t(&gate - gates.data()) + 1, gate.portal.kind == Kind::Entrance,
                          vec(gate.portal.center) + V{0, 0, gate.portal.height * .5}});
    }
    void operate(const walk::Intent &in) {
        if (in.bolt) {
            int i = inside(false);
            if (i >= 0) {
                gates[i].bolted = !gates[i].bolted;
                emit(gates[i], gates[i].bolted ? Sound::Lock : Sound::Unlock);
            }
            return;
        }
        if (in.use) {
            const auto i = button();
            if (i >= 0) {
                ride(i, in.run);
                return;
            }
        }
        int index = target();
        if (index < 0) return;
        auto &g = gates[index];
        const bool restricted=scene.mixedUse && index==0 && !residentAccess &&
            glm::dot(P(feet)-xy(g.portal.center),g.n)<0.;
        if (g.bolted || restricted) {
            obstruction = true;
            emit(g, Sound::Rattle);
        } else if (in.use) g.goal = g.goal > 0 ? 0. : 1.;
        else {
            const auto deg = std::abs(g.doors[0].angle(g.goal)) * (180. / std::numbers::pi);
            const int add = std::clamp(in.doorNotches, -9, 9) * 10;
            g.goal = walk::Door::travel(unsigned(std::clamp(int(std::lround(deg)) + add, 0, 90)));
        }
    }
    void animate(double dt) {
        for (auto &g : gates) {
            if (g.pos == g.goal) continue;
            const auto next = g.pos + std::clamp(g.goal - g.pos, -dt / .78, dt / .78);
            const auto sound = [&](Sound kind) { emit(g, kind); };
            // Player-vs-leaf is an exact swept arc (including the handle).
            // Also reject parked or moving panels that would overlap in this frame.
            if (!g.safe(feet, next) || !g.clearAt(next, gates)) {
                obstruction = true;
                g.travel.blocked(sound);
                if (next < g.pos) {
                    ++stats.blockedClosures;
                    g.goal = 1.;
                }
            } else {
                if (next == 1.) ++stats.opened;
                g.travel.moved(g.pos, next, g.goal, walk::Door::released, sound);
                g.pos = next;
                nearby.changed = true;
            }
        }
    }
    void step(walk::Intent in, double dt) {
        if (!(dt > 0. && dt <= .1) || !std::isfinite(glm::length(in.move)) ||
            !std::isfinite(in.turn) || !std::isfinite(in.tilt))
            throw std::invalid_argument("invalid highrise motion input");
        events.clear();
        ++stats.ticks;
        obstruction = false;
        peek = in.lookThrough ? inside(true) : -1;
        if (peek >= 0) return;
        yaw = std::remainder(yaw + in.turn, 2. * std::numbers::pi);
        pitch = std::clamp(pitch + in.tilt, -1.4, 1.4);
        if (in.use || in.bolt || in.doorNotches) operate(in);
        animate(dt);
        auto f = front(yaw);
        auto velocity = (f * in.move.y - perp(f) * in.move.x) / std::max(1., glm::length(in.move));
        if (glm::length(velocity) > 1e-9) {
            auto next = walk::walk(collision(), feet, velocity * (dt * (in.run ? 3.85 : 1.82)));
            auto dh = next.z - feet.z;
            stats.pathLength += glm::distance(next, feet);
            stats.maxRise = std::max(stats.maxRise, std::abs(dh));
            if (dh > 1.e-7) ++stats.climbed;
            if (dh < -1.e-7) ++stats.descended;
            feet = next;
            for (std::size_t i = 0; i < entered.size(); ++i) {
                if (entered[i]) continue;
                auto &u = scene.units[i];
                if (std::abs(feet.z - u.center.z) < 1e-6 &&
                    std::abs(feet.x - u.center.x) <= u.half.x - walk::bodyRadius &&
                    std::abs(feet.y - u.center.y) <= u.half.y - walk::bodyRadius) {
                    entered[i] = true;
                    ++stats.visited;
                }
            }
        }
        eyeZ += (feet.z + eyeHeight - eyeZ) * (-std::expm1(-14. * dt));
    }
};

Motion::Motion(const Scene &s,bool residentAccess) : state_(std::make_unique<State>(s,residentAccess)) {}
Motion::Motion(Motion &&) noexcept = default;
Motion &Motion::operator=(Motion &&) noexcept = default;
Motion::~Motion() = default;
void Motion::step(city::home::Intent in, double dt) { state_->step(in, dt); }
std::span<const walk::DoorEvent> Motion::events() const { return state_->events; }
double Motion::opening() const {
    double widest{};
    for (const auto &g : state_->gates)
        if (g.portal.kind == Kind::Entrance)
            widest = std::max(widest, std::abs(std::sin(g.doors.front().angle(g.pos))));
    return widest;
}
std::vector<planet::SavedDoor> Motion::saveDoors() const {
    std::vector<planet::SavedDoor> result;
    result.reserve(state_->gates.size());
    for (const auto &g : state_->gates)
        result.push_back({g.pos, g.goal, g.bolted});
    return result;
}
void Motion::restoreDoors(std::span<const planet::SavedDoor> doors) {
    auto &gates = state_->gates;
    if (doors.size() != gates.size())
        throw std::invalid_argument("saved door count differs from highrise");
    for (std::size_t i = 0; i < gates.size(); ++i) {
        auto &g = gates[i];
        if (doors[i].locked && g.portal.kind != Kind::Apartment)
            throw std::invalid_argument("saved lock on highrise door without bolt");
        g.pos = doors[i].progress;
        g.goal = doors[i].target;
        g.bolted = doors[i].locked;
        g.travel = {};
    }
    for (const auto &g : gates)
        if (!g.clearAt(g.pos, gates))
            throw std::invalid_argument("saved highrise door intersects solids");
    state_->nearby.changed = true;
}
Point Motion::streetAnchor() const {
    return point(vec(scene().entry)-2.*vec(scene().portals.front().inward));
}
double Motion::streetSurface(Point) const { return scene().entry.z; }
bool Motion::adopt(Point feet, Point facing) {
    const auto p=vec(feet);
    if (!walk::canStand(state_->nearby.get(state_->solids,state_->gates,p),p)) return false;
    state_->feet=p;
    state_->eyeZ=p.z+eyeHeight;
    stopPeering();
    lookAt(point(state_->eye()+vec(facing)));
    return true;
}
void Motion::lookAt(Point p) {
    const auto d = vec(p) - state_->eye();
    state_->yaw = std::atan2(d.y, d.x);
    state_->pitch = std::clamp(std::atan2(d.z, glm::length(P(d))), -1.4, 1.4);
}
Point Motion::feet() const { return point(state_->feet); }
Point Motion::eye() const {
    if (!peeking()) return point(state_->eye());
    const auto &p = scene().portals.at(state_->peek);
    return point(vec(p.center) - .13 * vec(p.inward) + V{0, 0, walk::Door::viewerHeight});
}
Point Motion::facing() const {
    return peeking() ? point(-vec(scene().portals.at(state_->peek).inward)) : point(state_->facing());
}
int Motion::floor() const { return state_->level(); }
int Motion::target() const { return state_->target(); }
int Motion::lift() const { return state_->button(); }
bool Motion::locked(std::size_t index) const { return state_->gates.at(index).bolted; }
bool Motion::peeking() const { return state_->peek >= 0; }
bool Motion::blocked() const { return state_->obstruction; }
bool Motion::standing() const { return walk::canStand(state_->collision(), state_->feet); }
double Motion::headroom() const {
    // Search above the whole disc, not just its centre. Nearby's cache
    // encompasses a full 2.05 m clearance envelope around every foot pose.
    auto collision = state_->collision();
    auto h = std::numeric_limits<double>::infinity();
    auto check = [&](const walk::Box &b, P p) {
        if (b.lo.z <= state_->feet.z + collision.shinClearance) return;
        auto d = glm::clamp(p, P(b.lo), P(b.hi)) - p;
        if (glm::length(d) < walk::bodyRadius - 1e-7)
            h = std::min(h, b.lo.z - state_->feet.z);
    };
    for (auto &b : collision.plan.surfaces) check(b, P(state_->feet));
    for (auto &b : collision.plan.barriers) check(b, P(state_->feet));
    for (auto &b : collision.oriented) {
        auto d = P(state_->feet) - b.origin, u = front(b.yaw);
        check(b.local, P{glm::dot(d, u), glm::dot(d, perp(u))});
    }
    return h;
}
void Motion::stopPeering() { state_->peek = -1; }
Box Motion::leaf(std::size_t i, bool second) const {
    auto &g = state_->gates.at(i);
    if (second && g.count() != 2) throw std::out_of_range("no second door");
    return g.box(int(second), g.pos);
}
double Motion::open(std::size_t i) const { return state_->gates.at(i).pos; }
int Motion::hingeSign(std::size_t i, bool second) const {
    const auto &g = state_->gates.at(i);
    if (second && g.count() != 2) throw std::out_of_range("no second hinge");
    return g.doors[int(second)].hinge.y < 0 ? -1 : 1;
}
const TravelStats &Motion::stats() const { return state_->stats; }
const Scene &Motion::scene() const { return state_->scene; }
} // namespace omg::highrise
