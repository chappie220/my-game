#include "engine/physics/physics_space.hpp"
#include "engine/physics/rigid_internal.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace omg::physics::rigid {
using namespace runtime;
using namespace solver;
namespace {
template <class T> bool finite(T p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

bool unit(glm::quat q) {
    return std::abs(glm::length(q) - 1.f) < 1.e-5f;
}

Properties assemble(Body &body, V offsetFromCentroid = {}) {
    const auto &m = body.material;
    if (body.parts.empty() || body.parts.size() > UINT32_MAX || !finite(body.pose.center) ||
        !unit(body.pose.rotation) || !finite(body.velocity) || !finite(body.spin) ||
        (body.motion == Motion::fixed && (body.velocity != V(0) || body.spin != V(0))) ||
        !(m.staticFriction >= m.dynamicFriction && m.dynamicFriction >= 0 &&
          std::isfinite(m.staticFriction) && m.restitution >= 0 && m.restitution <= 1 &&
          m.angularDamping >= 0 && m.linearDamping >= 0 && std::isfinite(m.angularDamping) &&
          std::isfinite(m.linearDamping)))
        throw std::invalid_argument("invalid rigid body");

    std::vector<MassProperties> masses;
    double total = 0;
    D first(0);
    for (const auto &part : body.parts) {
        if (!(part.density > 0 && std::isfinite(part.density)) || !finite(part.offset) ||
            !unit(part.rotation))
            throw std::invalid_argument("invalid rigid part");
        const auto p = massProperties(part.shape);
        const M axes = glm::mat3_cast(part.rotation);
        const auto center = part.offset + axes * p.center;
        const float mass = p.mass * part.density;
        masses.push_back({mass, center, part.density * axes * p.inertia * glm::transpose(axes)});
        first += double(mass) * D(center);
        total += mass;
    }
    if (!(total > 0 && total <= std::numeric_limits<float>::max()))
        throw std::invalid_argument("invalid assembly mass");

    const D com = first / total + D(offsetFromCentroid);
    glm::dmat3 tensor(0);
    Properties result{};
    auto pieces = std::make_shared<std::vector<Piece>>();
    pieces->reserve(masses.size());
    result.continuous = body.continuous;
    result.allowSleep = body.allowSleep;
    result.halfThickness = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < masses.size(); ++i) {
        const auto &p = masses[i];
        const D d = D(p.center) - com;
        tensor +=
            glm::dmat3(p.inertia) + double(p.mass) * (glm::dmat3(glm::dot(d, d)) - glm::outerProduct(d, d));
        auto &part = body.parts[i];
        const M axes = glm::mat3_cast(part.rotation);
        const V offset = V(D(part.offset) - com);
        const auto box = bounds(part.shape, axes);
        const V extent = glm::max(glm::abs(box.lo + offset), glm::abs(box.hi + offset));
        const float thickness = std::visit(
            [](const auto &shape) -> float {
                using T = std::decay_t<decltype(shape)>;
                if constexpr (std::is_same_v<T, Box>)
                    return std::min({shape.half.x, shape.half.y, shape.half.z});
                else if constexpr (std::is_same_v<T, ConvexHull>) {
                    float width = std::numeric_limits<float>::max();
                    for (V n : shape.normals()) {
                        float lo = glm::dot(n, shape.vertices()[0]), hi = lo;
                        for (V v : shape.vertices()) {
                            lo = std::min(lo, glm::dot(n, v));
                            hi = std::max(hi, glm::dot(n, v));
                        }
                        width = std::min(width, hi - lo);
                    }
                    return width * .5f;
                } else
                    return shape.radius;
            },
            part.shape);
        result.halfThickness = std::min(result.halfThickness, thickness);
        result.radius = std::max(result.radius, glm::length(extent));
        pieces->push_back({std::move(part.shape), offset, axes});
    }
    if (!(glm::determinant(tensor) > 0 && std::isfinite(result.radius)))
        throw std::invalid_argument("singular assembly inertia");
    result.geometry = std::move(pieces);
    result.pieces = *result.geometry;
    result.id = body.id;
    result.motion = body.motion;
    result.material = m;
    result.filter = body.filter;
    const bool dynamic = body.motion == Motion::dynamic;
    result.mass = dynamic ? float(1. / total) : 0.f;
    result.inverse = dynamic ? M(glm::inverse(tensor)) : M(0);
    if (!std::isfinite(result.mass) || !finite(result.inverse[0]) || !finite(result.inverse[1]) ||
        !finite(result.inverse[2]))
        throw std::invalid_argument("inverse inertia outside solver range");
    return result;
}

} // namespace

void Snapshot::interpolate(double alpha, std::span<Pose> dst) const {
    if (!(alpha >= 0 && alpha <= 1) || dst.size() != bodies.size())
        throw std::invalid_argument("invalid physics snapshot request");
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        const auto &a = bodies[i].previous;
        const auto &b = bodies[i].current;
        dst[i] = {a.center + alpha * (b.center - a.center),
                  a.rotation == b.rotation
                      ? b.rotation
                      : glm::normalize(glm::slerp(a.rotation, b.rotation, float(alpha)))};
    }
}

Gravity::Gravity(V acceleration) : acceleration_(acceleration) {
    if (!finite(acceleration))
        throw std::invalid_argument("invalid acceleration");
}
Gravity::Gravity(D center, float magnitude) : center_(center), acceleration_(magnitude) {
    if (!finite(center) || !(magnitude > 0 && std::isfinite(magnitude)))
        throw std::invalid_argument("invalid radial field");
}
Gravity::Gravity(const LocalGrid &grid, D acceleration) : Gravity(V(acceleration)) {
    grid_ = &grid;
}
V Gravity::at(D position, V velocity) const {
    if (grid_)
        return V(grid_->acceleration(position, D(velocity), D(acceleration_)));
    if (!center_)
        return acceleration_;
    const D delta = *center_ - position;
    const double length = glm::length(delta);
    if (length == 0)
        throw std::domain_error("radial gravity undefined at the center");
    return V(delta / length) * acceleration_.x;
}

World::World(std::size_t capacity, Budget b, LocalFrame frame, std::pmr::memory_resource &r)
    : impl_(std::make_unique<Impl>(capacity, b, r)) {
    configure({});
    reframe(frame);
}
World::~World() = default;

Schedule World::schedule() const { return impl_->timing; }
glm::mat3 World::inverseInertia(BodyHandle h) const {
    return impl_->properties[impl_->states[impl_->lookup(h)].handle.slot].inverse;
}

BodyHandle World::create(Body body) {
    return create(std::move(body), {});
}

BodyHandle World::create(Body body, V centerOffset) {
    auto &x = *impl_;
    const auto pos = std::ranges::lower_bound(x.states, body.id, {}, &State::id);
    if (!body.id || (pos != x.states.end() && pos->id == body.id))
        throw std::invalid_argument("invalid or duplicate body ID");
    if (!finite(centerOffset))
        throw std::invalid_argument("invalid center of mass");
    if (x.states.size() == x.properties.size())
        throw std::length_error("body capacity exceeded");
    auto properties = assemble(body, centerOffset);
    const auto handle = x.handles.emplace(body.id);
    if (handle.slot >= x.properties.size()) {
        x.handles.erase(handle);
        throw std::length_error("retired rigid body slots exhausted capacity");
    }
    x.properties[handle.slot] = std::move(properties);
    x.dirty = true;
    x.islands[handle.slot] = {body.id};
    if (x.states.empty())
        x.queryOrigin = body.pose.center;
    const auto added =
        x.states.insert(pos, State{body.id, handle, body.pose, body.pose, body.velocity, body.spin});
    x.indexPublished(*added);
    return handle;
}

bool World::alive(BodyHandle handle) const {
    return impl_->handles.get(handle) != nullptr;
}
void World::destroy(BodyHandle handle) {
    auto &x = *impl_;
    const auto *key = x.handles.get(handle);
    if (!key)
        throw std::invalid_argument("stale rigid body handle");
    const BodyId id = *key;
    x.wakeSupport(handle.slot);
    x.dirty = true;
    x.states.erase(std::ranges::lower_bound(x.states, id, {}, &State::id));
    x.handles.erase(handle);
    x.committed.erase(handle.slot);
    auto &retired = x.properties[handle.slot];
    if (retired.indexed)
        x.tree.erase(handle.slot);
    retired.pieces = {};
    retired.geometry.reset();
    x.invalidate(id);
}

void World::Impl::invalidate(BodyId id) {
    auto remove = [id](auto &items, std::size_t count) {
        return std::size_t(std::remove_if(items.begin(), items.begin() + count,
                                          [id](const auto &c) { return c.a == id || c.b == id; }) -
                           items.begin());
    };
    cached = remove(history, cached);
    published = remove(events, published);
}

Index World::Impl::lookup(BodyHandle handle) const {
    const auto *id = handles.get(handle);
    if (!id)
        throw std::invalid_argument("stale rigid body handle");
    return Index(std::ranges::lower_bound(states, *id, {}, &State::id) - states.begin());
}

bool World::sleeping(BodyHandle handle) const {
    return impl_->islands[impl_->states[impl_->lookup(handle)].handle.slot].sleeping;
}
BodyId World::island(BodyHandle handle) const {
    return impl_->islands[impl_->states[impl_->lookup(handle)].handle.slot].root;
}
float World::radius(Body body) {
    return assemble(body).radius;
}
void World::execution(Execution policy) {
    if ((policy.workers != 1 && policy.workers != 2 && policy.workers != 4) || !policy.colorThreshold)
        throw std::invalid_argument("invalid island policy");
    auto &x = *impl_;
    x.workers.resize(policy.workers);
    if (!policy.sleeping && x.sleepers) {
        for (auto &node : x.islands) {
            node.sleeping = false;
            node.quiet = 0;
        }
        x.sleepers = 0;
        x.dirty = true;
    }
    x.policy = policy;
}
void World::setVelocity(BodyHandle handle, V linear, V angular) {
    auto &x = *impl_;
    auto &s = x.states[x.lookup(handle)];
    if (!finite(linear) || !finite(angular) || x.properties[handle.slot].motion == Motion::fixed)
        throw std::invalid_argument("invalid velocity edit");
    x.wakeSupport(handle.slot);
    s.velocity = linear;
    s.spin = angular;
}
void World::impulse(BodyHandle handle, V value) {
    auto &x = *impl_;
    auto &s = x.states[x.lookup(handle)];
    const auto &p = x.properties[handle.slot];
    if (!finite(value) || !p.mass)
        throw std::invalid_argument("invalid impulse");
    x.wakeSupport(handle.slot);
    s.velocity += value * p.mass;
}

State *World::Impl::findPublished(BodyHandle handle) {
    if (!handle.owner || !handle.generation || handle.slot == UINT32_MAX)
        throw std::invalid_argument("malformed rigid body handle");
    const auto *id = handles.get(handle);
    if (!id)
        return nullptr;
    const auto it = std::ranges::lower_bound(states, *id, {}, &State::id);
    assert(it != states.end() && it->handle == handle);
    return &*it;
}

const State *World::state(BodyHandle handle) const {
    return impl_->findPublished(handle);
}

std::uint64_t World::revision() const {
    return impl_->revision;
}

ImpulseStatus World::impulseAt(BodyHandle handle, V impulse, D point) {
    if (!finite(impulse) || !finite(point))
        throw std::invalid_argument("invalid contact impulse");
    auto &x = *impl_;
    auto *s = x.findPublished(handle);
    if (!s)
        return ImpulseStatus::staleHandle;
    const auto &p = x.properties[handle.slot];
    if (p.motion != Motion::dynamic)
        return ImpulseStatus::immovable;

    // Rotation and inverse inertia belong to the committed body, not to
    // the most recent solver substep (which may have rolled back).
    const M axes = glm::mat3_cast(s->current.rotation);
    const V torque = glm::cross(V(point - s->current.center), impulse);
    const V angular = s->spin + axes * (p.inverse * (glm::transpose(axes) * torque));
    const V linear = s->velocity + p.mass * impulse;
    if (!finite(angular) || !finite(linear))
        throw std::overflow_error("contact impulse outside velocity range");
    x.wakeSupport(handle.slot);
    s->velocity = linear;
    s->spin = angular;
    return ImpulseStatus::applied;
}

void World::Impl::indexPublished(const State &s) {
    const auto slot = s.handle.slot;
    const auto &p = properties[slot];
    const D a = s.previous.center - queryOrigin, b = s.current.center - queryOrigin;
    // Enclose every orientation of a rotating compound. Form both ends
    // in double before rounding so a distant origin cannot shrink a bound.
    const double extent = double(p.radius) + skin;
    committed.update(slot, s.id, V(glm::min(a, b) - extent), V(glm::max(a, b) + extent),
                     glm::abs(V(b - a)) + skin);
}

void World::visitParts(D lo, D hi, void *context, PartVisitor visitor) const {
    if (!finite(lo) || !finite(hi) || glm::any(glm::greaterThan(lo, hi)) || !visitor)
        throw std::invalid_argument("invalid rigid part query");
    auto &x = *impl_;
    const auto slots = x.committed.swept(V(lo - x.queryOrigin), V(hi - x.queryOrigin), x.hits);
    for (const auto slot : slots) {
        const auto &p = x.properties[slot];
        const auto state = std::ranges::lower_bound(x.states, p.id, {}, &State::id);
        assert(state != x.states.end() && state->handle.slot == slot);
        for (const auto &part : p.pieces)
            visitor(context, {*state, part.shape, part.offset, part.axes, p.motion, p.filter, p.mass});
    }
}

Geometry World::geometry(BodyHandle handle) const {
    const auto &x = *impl_;
    if (!x.handles.get(handle))
        throw std::invalid_argument("stale geometry handle");
    return x.properties[handle.slot].geometry;
}

void World::replaceShape(BodyHandle handle, std::vector<Part> parts) {
    auto &x = *impl_;
    auto &s = x.states[x.lookup(handle)];
    auto &p = x.properties[handle.slot];
    Body replacement{s.id,     std::move(parts), s.current,  s.velocity,   s.spin,
                     p.motion, p.filter,         p.material, p.continuous, p.allowSleep};
    auto next = assemble(replacement);
    x.wakeSupport(handle.slot);
    if (p.indexed)
        x.tree.erase(handle.slot);
    p = std::move(next);
    x.indexPublished(s);
    x.invalidate(s.id);
}

void World::configure(Schedule timing, std::optional<Spring> spring) {
    if (!(timing.fixedDelta > 0 && std::isfinite(timing.fixedDelta)) || !timing.substeps ||
        !timing.iterations || !timing.toiBudget)
        throw std::invalid_argument("invalid rigid step");
    const float h = float(timing.fixedDelta / timing.substeps);
    Softness soft{0.f, .008f / h};
    if (spring) {
        const auto [k, c] = *spring;
        if (!(k > 0 && c >= 0 && std::isfinite(k) && std::isfinite(c)))
            throw std::invalid_argument("invalid contact spring");
        const double denom = c + double(h) * k;
        soft = {float(1. / (h * denom)), float(k / denom)};
    }
    if (!(h > 0 && std::isfinite(h) && std::isfinite(soft.gamma) && std::isfinite(soft.biasRate)))
        throw std::invalid_argument("step coefficients outside solver range");
    if (impl_->reports)
        impl_->reports->prepare(impl_->pages, timing);
    impl_->timing = timing;
    impl_->h = h;
    impl_->soft = soft;
}

void World::reframe(LocalFrame f) {
    const auto metric = glm::transpose(f.axes) * f.axes;
    if (!finite(f.origin) || !(glm::determinant(f.axes) > 0))
        throw std::invalid_argument("invalid local frame");
    for (int i = 0; i < 3; ++i)
        if (!(glm::length(metric[i] - glm::dmat3(1)[i]) < 1.e-9))
            throw std::invalid_argument("non-orthogonal frame");
    auto &x = *impl_;
    const M change(glm::transpose(f.axes) * x.frame.axes);
    for (auto &c : std::span(x.history).first(x.cached)) {
        const auto t = change * Basis(c.normal).expand(c.tangent);
        c.normal = glm::normalize(change * c.normal);
        c.tangent = Basis(c.normal).project(t);
    }
    x.frame = f;
    x.anchor.reset();
}

std::size_t World::capacity() const {
    return impl_->properties.size();
}
void World::reserve(Budget b) {
    auto &x = *impl_;
    if (b.points < x.cached || b.events < x.published)
        throw std::invalid_argument("budget cannot evict a published page");
    Pages replacement(b, x.properties.size(), x.resource);
    Array<Contact> history(b.points, &x.resource);
    Array<Event> events(b.events, &x.resource);
    std::copy_n(x.history.begin(), x.cached, history.begin());
    std::copy_n(x.events.begin(), x.published, events.begin());
    if (x.reports)
        x.reports->prepare(replacement, x.timing);
    x.history.swap(history);
    x.events.swap(events);
    x.pages = std::move(replacement);
}

Snapshot World::snapshot() const {
    return {impl_->states};
}
std::span<const Contact> World::contacts() const {
    return std::span(impl_->history).first(impl_->cached);
}
std::span<const Event> World::triggers() const {
    return std::span(impl_->events).first(impl_->published);
}

namespace {
std::size_t reportLimit(const Pages &pages, Schedule timing) {
    // Discrete budget resets each substep. TOI budget spans the entire tick.
    const auto rows = std::min(pages.rows.size(), pages.first.size());
    if (rows > (std::numeric_limits<std::size_t>::max() - timing.toiBudget) / timing.substeps)
        throw std::length_error("collision report capacity overflow");
    return rows * timing.substeps + timing.toiBudget;
}
} // namespace

void runtime::ImpactPages::prepare(const Pages &pages, Schedule timing) {
    const auto bound = reportLimit(pages, timing);
    staged.reserve(bound);
    published.reserve(bound);
    relative.resize(std::min(pages.rows.size(), pages.first.size()));
}

void World::trackImpacts(bool enabled) {
    auto &x = *impl_;
    if (!enabled) {
        x.reports.reset();
    } else if (!x.reports) {
        runtime::ImpactPages pages(x.resource);
        pages.prepare(x.pages, x.timing);
        x.reports.emplace(std::move(pages));
    }
}

std::size_t World::impactCapacity() const {
    return impl_->reports ? reportLimit(impl_->pages, impl_->timing) : 0;
}

std::span<const CollisionReport> World::impacts() const {
    if (!impl_->reports)
        return {};
    return impl_->reports->published;
}

V World::Impl::relativeVelocity(const Block &block, const Row &row) const {
    return velocity[block.a] - velocity[block.b] +
           (glm::cross(spin[block.a], row.ra) - glm::cross(spin[block.b], row.rb));
}

void World::Impl::recordImpact(const Block &block, const Row &row, BodyId other, V relative) {
    if (row.normal <= 0)
        return;
    const auto i = block.a;
    const auto &a = properties[i];
    const bool streamed = block.b == immovable();
    const auto peer = streamed ? Motion::fixed : properties[block.b].motion;
    const D point = frame.origin + frame.axes * (*anchor + D(base[i]) + D(dx[i]) + D(row.ra));
    auto &out = reports->staged;
    assert(out.size() < out.capacity());
    out.push_back({a.id, other, a.motion, peer, point, M(frame.axes) * block.normal,
                   M(frame.axes) * relative, row.normal, streamed, block.left.mass > 0, block.right.mass > 0});
}

void World::Impl::solveTracked(Solver &solver, std::size_t count, Array<Contact> &out, Result &result) {
    // Capture before any warm start. Read final rows after all worker jobs
    // join: the support cache deliberately omits restitution impulses.
    const auto blocks = std::span(pages.blocks).first(count);
    for (const auto &b : blocks)
        for (auto k = b.first; k < b.first + b.count; ++k)
            reports->relative[k] = relativeVelocity(b, pages.rows[k]);
    solve(solver, count, out, result);
    for (const auto &b : blocks)
        for (auto k = b.first; k < b.first + b.count; ++k)
            recordImpact(b, pages.rows[k], out[k].b, reports->relative[k]);
}

void World::Impl::resetTrial() {
    if (reports)
        reports->staged.clear();
    const M local(glm::transpose(frame.axes));
    // Keep the spatial index in a persistent frame. If the active group
    // outgrows it, recenter on the extent of the entire group, not one ID.
    if (!states.empty()) {
        const auto prior = anchor;
        const auto toLocal = glm::transpose(frame.axes);
        D lo = toLocal * (states.front().current.center - frame.origin), hi = lo;
        for (const auto &s : awake()) {
            const D p = toLocal * (s.current.center - frame.origin);
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
        }
        if (glm::any(glm::greaterThan(hi - lo, D(512))))
            throw std::out_of_range("rigid group exceeds 512 m local extent");
        if (!anchor || glm::any(glm::greaterThan(hi - *anchor, D(256))) ||
            glm::any(glm::greaterThan(*anchor - lo, D(256))))
            anchor = (hi + lo) * .5;
        if (sleepers && anchor != prior) {
            wakeAll();
            collectActive();
            // Recompute the bounds including all formerly sleeping proxies.
            lo = hi = toLocal * (states.front().current.center - frame.origin);
            for (const auto &s : states) {
                auto p = toLocal * (s.current.center - frame.origin);
                lo = glm::min(lo, p);
                hi = glm::max(hi, p);
            }
            if (glm::any(glm::greaterThan(hi - lo, D(512))))
                throw std::out_of_range("rigid group exceeds 512 m local extent");
            anchor = (hi + lo) * .5;
        }
    }
    for (const auto &s : awake()) {
        const Index i = s.handle.slot;
        base[i] = V(glm::transpose(frame.axes) * (s.current.center - frame.origin) - *anchor);
        dx[i] = V(0);
        velocity[i] = local * s.velocity;
        spin[i] = local * s.spin;
        initial[i] = rotations[i] = s.current.rotation;
    }
}

void World::Impl::predict(const Gravity &gravity, bool index) {
    const M local(glm::transpose(frame.axes));
    const V uniform = local * gravity.uniform();
    workers.batch(active.size(), [&](std::size_t begin, std::size_t end, auto &) {
        for (auto k = begin; k < end; ++k) {
            const auto &s = states[active[k]];
            const auto i = s.handle.slot;
            auto &p = properties[i];
            const auto &m = p.material;
            if (p.motion == Motion::dynamic) {
                if (!(index && selected[i])) {
                    const V g = gravity.varying()
                                    ? local * gravity.at(s.current.center + frame.offset(dx[i]),
                                                         M(frame.axes) * velocity[i])
                                    : uniform;
                    velocity[i] += h * g;
                }
                velocity[i] /= 1 + h * m.linearDamping;
                spin[i] /= 1 + h * m.angularDamping;
            }
            const M r = local * glm::mat3_cast(rotations[i]);
            axes[i] = r;
            inverse[i] = r * p.inverse * glm::transpose(r);
            if (!index)
                continue;
            V lo(std::numeric_limits<float>::max()), hi(-lo);
            for (const auto &part : p.pieces) {
                const auto box = bounds(part.shape, r * part.axes);
                const V center = r * part.offset;
                lo = glm::min(lo, center + box.lo);
                hi = glm::max(hi, center + box.hi);
            }
            // Candidate generation starts at the committed pose. Redirected
            // sweeps refit these proxies during continuous collision detection.
            const float dt = float(timing.fixedDelta);
            const V travel = velocity[i] * dt;
            const float turn = glm::length(spin[i]) * p.radius * dt;
            const V accel =
                p.motion == Motion::dynamic
                    ? glm::abs(gravity.varying() ? local * gravity.at(s.current.center, s.velocity)
                                                 : uniform) *
                          dt * (dt - h)
                    : V(0);
            const V band = V(skin + turn) + accel;
            const V margin = skin + glm::abs(travel) + turn;
            boundsPage[i] = {base[i] + lo + glm::min(travel, V(0)) - band,
                             base[i] + hi + glm::max(travel, V(0)) + band, margin};
        }
    });
    if (index) {
        for (const auto &s : awake()) {
            const auto i = s.handle.slot;
            const auto &box = boundsPage[i];
            tree.update(i, s.id, box.lo, box.hi, box.margin);
            properties[i].indexed = true;
        }
    }
}

Surface World::Impl::narrow(Index a, Index b, float band) const {
    Surface surface{};
    const auto &left = properties[a].pieces, &right = properties[b].pieces;
    const V relative = (base[b] - base[a]) + (dx[b] - dx[a]);
    for (Index i = 0; i < left.size(); ++i) {
        const auto &x = left[i];
        for (Index j = 0; j < right.size(); ++j) {
            const auto &y = right[j];
            const auto patch = collide(x.shape, axes[a] * x.offset, axes[a] * x.axes, y.shape,
                                       relative + axes[b] * y.offset, axes[b] * y.axes, band);
            if (patch)
                for (unsigned k = 0; k < patch->count; ++k)
                    surface.add({patch->points[k], patch->normal, i, j});
        }
    }
    return surface;
}

// For coherent patches retain the substep Jacobian masses. Update arms,
// separation and the friction centre from body-space anchors. If a patch
// loses coherence, build() can still reuse the other pairs independently.
bool World::Impl::refresh(std::span<const Contact> old, Array<Contact> &out, Result &result,
                          std::size_t count) {
    struct alignas(64) Stats {
        float maxDepth{};
        std::size_t warmStarts{};
        bool coherent = true;
    };
    Stats parts[4]{};
    workers.batch(policy.workers, [&](std::size_t begin, std::size_t end, auto &) {
        for (auto lane = begin; lane < end; ++lane) {
            auto &stats = parts[lane];
            const auto first = count * lane / policy.workers;
            const auto last = count * (lane + 1) / policy.workers;
            for (auto &b : std::span(pages.blocks).subspan(first, last - first)) {
                const auto a = b.a, j = b.b;
                if (glm::dot(rotations[a], initial[a]) < .99995f ||
                    glm::dot(rotations[j], initial[j]) < .99995f) {
                    stats.coherent = false;
                    return;
                }
                const V relative = base[j] - base[a] + (dx[j] - dx[a]);
                b.center = {};
                b.friction = {};
                b.twist = 0;
                for (auto k = b.first; k < b.first + b.count; ++k) {
                    const auto &c = old[k];
                    Row &r = pages.rows[k];
                    r.ra = axes[a] * c.anchorA;
                    r.rb = axes[j] * c.anchorB;
                    const V displacement = relative + (r.rb - r.ra);
                    const float gap = glm::dot(displacement, b.normal);
                    if (gap > skin || glm::dot(displacement, displacement) > .0001f) {
                        stats.coherent = false;
                        return;
                    }
                    r.momentA = glm::cross(r.ra, b.normal);
                    r.momentB = glm::cross(r.rb, b.normal);
                    if (glm::dot(velocity[j] - velocity[a], b.normal) + glm::dot(spin[j], r.momentB) -
                            glm::dot(spin[a], r.momentA) <
                        -.5f) {
                        stats.coherent = false;
                        return;
                    }
                    out[k] = c;
                    stats.maxDepth = std::max(stats.maxDepth, -gap);
                    r.target = -gap * (gap > 0 ? 1.f / h : soft.biasRate);
                    r.normal = c.support;
                    r.impact = false;
                    stats.warmStarts += c.support > 0;
                    b.friction += c.tangent;
                    b.center.ra += r.ra;
                    b.center.rb += r.rb;
                }
                b.center.ra /= float(b.count);
                b.center.rb /= float(b.count);
            }
        }
    });
    result.warmStarts = 0;
    for (const auto &part : parts) {
        if (!part.coherent)
            return false;
        result.maxDepth = std::max(result.maxDepth, part.maxDepth);
        result.warmStarts += part.warmStarts;
    }
    result.anchorRefreshes += old.size();
    return true;
}

Status World::Impl::build(std::span<const Contact> old, Array<Contact> &out, Solver &solver, Result &result,
                          Budget &used, std::size_t &blocks, float ratio, unsigned substep) {
    auto &required = result.required;
    used.pairs = required.pairs;
    if (used.pairs > pages.pairs.size())
        return Status::insufficientCapacity;
    result.warmStarts = 0;
    std::size_t touching = 0;
    workers.batch(used.pairs, [&](std::size_t begin, std::size_t end, auto &) {
        auto prior = old;
        if (begin < end && substep) {
            auto pair = pages.pairs[begin];
            auto key = std::pair{properties[pair.a].id, properties[pair.b].id};
            while (!prior.empty() && !prior.front().streamed &&
                   std::pair{prior.front().a, prior.front().b} < key)
                prior = prior.subspan(1);
        }
        for (auto k = begin; k < end; ++k) {
            const auto [a, b] = pages.pairs[k];
            const auto &x = properties[a], &y = properties[b];
            const auto &f = x.filter, &g = y.filter;
            if (!(f.group & g.mask) || !(g.group & f.mask))
                continue;
            const bool trigger = f.layer == Layer::trigger || g.layer == Layer::trigger;
            if (!trigger && !responds(x, y) && !responds(y, x))
                continue;
            if (substep)
                while (!prior.empty() && !prior.front().streamed &&
                       std::pair{prior.front().a, prior.front().b} < std::pair{x.id, y.id})
                    prior = prior.subspan(1);
            const V relative = (base[b] - base[a]) + (dx[b] - dx[a]);
            auto &surface = pages.surfaces[k];
            surface.count = 0;
            const bool refresh = substep && !trigger && !prior.empty() && !prior.front().streamed &&
                                 prior.front().a == x.id && prior.front().b == y.id &&
                                 glm::dot(rotations[a], initial[a]) > .99995f &&
                                 glm::dot(rotations[b], initial[b]) > .99995f;
            if (refresh) {
                for (const auto &c : prior) {
                    if (c.streamed || c.a != x.id || c.b != y.id)
                        break;
                    const V ra = axes[a] * c.anchorA;
                    const V rb = axes[b] * c.anchorB;
                    const V delta = relative + rb - ra;
                    if (glm::dot(delta, c.normal) > skin || glm::dot(delta, delta) > .0001f) {
                        surface.count = 0;
                        break;
                    }
                    surface.add({{ra, relative + rb, c.feature}, c.normal, c.partA, c.partB});
                }
            }
            surface.reused = surface.count != 0;
            if (!surface.reused)
                surface = narrow(a, b, trigger ? 0.f : skin);
        }
    });
    for (std::size_t k = 0; k < used.pairs; ++k) {
        const auto [a, b] = pages.pairs[k];
        const auto &x = properties[a], &y = properties[b];
        const auto &f = x.filter, &g = y.filter;
        if (!(f.group & g.mask) || !(g.group & f.mask))
            continue;
        const bool trigger = f.layer == Layer::trigger || g.layer == Layer::trigger;
        const bool writeA = responds(x, y), writeB = responds(y, x);
        if (!trigger && !writeA && !writeB)
            continue;
        while (!old.empty() && std::pair{old.front().a, old.front().b} < std::pair{x.id, y.id})
            old = old.subspan(1);
        const V relative = (base[b] - base[a]) + (dx[b] - dx[a]);
        auto &surface = pages.surfaces[k];
        const bool reused = surface.reused;
        if (reused)
            result.anchorRefreshes += surface.count;
        else
            ++result.narrowTests;
        if (!surface.count)
            continue;
        if (trigger) {
            if (used.events < pages.events.size())
                pages.events[used.events] = {x.id, y.id, substep};
            ++used.events;
            continue;
        }
        ++touching;
        const auto first = used.points;
        used.points += surface.count;
        used.rows += 3 * surface.count;
        if (used.points > out.size() || used.points > pages.rows.size())
            continue; // finish counting the full demand before rejecting this transaction

        const Response left = writeA ? Response{x.mass, inverse[a]} : Response{0, M(0)};
        const Response right = writeB ? Response{y.mass, inverse[b]} : Response{0, M(0)};
        auto *data = surface.data;
        for (unsigned start = 0; start < surface.count;) {
            const auto n = data[start].normal;
            unsigned end = start + 1;
            for (unsigned i = end; i < surface.count; ++i)
                if (data[i].normal == n) {
                    std::swap(data[end], data[i]);
                    ++end;
                }
            if (!reused && end - start > 2) {
                const V origin = data[start].point.a;
                auto far = std::max_element(data + start + 1, data + end, [origin](auto &u, auto &v) {
                    const V p = u.point.a - origin, q = v.point.a - origin;
                    return glm::dot(p, p) < glm::dot(q, q);
                });
                std::swap(data[start + 1], *far);
            }
            const Block block{a,
                              b,
                              left,
                              right,
                              n,
                              Basis(n),
                              std::sqrt(x.material.staticFriction * y.material.staticFriction),
                              std::sqrt(x.material.dynamicFriction * y.material.dynamicFriction),
                              end - start,
                              first + start};
            pages.blocks[blocks++] = block;
            for (unsigned i = start; i < end; ++i) {
                const auto &p = data[i];
                Row &r = pages.rows[first + i];
                r.ra = p.point.a;
                r.rb = p.point.b - relative;
                const float gap = glm::dot(p.point.b - p.point.a, n);
                result.maxDepth = std::max(result.maxDepth, -gap);
                r.target = -gap * (gap > 0 ? 1.f / h : soft.biasRate);
                Contact &c = out[first + i];
                if (reused) {
                    c = old[i];
                    continue;
                }
                c = {x.id,
                     y.id,
                     p.point.feature,
                     p.left,
                     p.right,
                     glm::transpose(axes[a]) * r.ra,
                     glm::transpose(axes[b]) * r.rb,
                     n,
                     0,
                     {}};
                for (const auto &prior : old) {
                    if (prior.streamed || prior.a != x.id || prior.b != y.id)
                        break;
                    if (prior.partA != c.partA || prior.partB != c.partB || prior.feature != c.feature ||
                        glm::dot(prior.normal, n) < .95f)
                        continue;
                    const auto shiftA = prior.anchorA - c.anchorA, shiftB = prior.anchorB - c.anchorB;
                    if (glm::dot(shiftA, shiftA) + glm::dot(shiftB, shiftB) > .01f)
                        continue;
                    c.support = ratio * prior.support;
                    c.tangent = ratio * block.basis.project(Basis(prior.normal).expand(prior.tangent));
                    break;
                }
            }
            solver.prepare(pages.blocks[blocks - 1], out,
                           std::max(x.material.restitution, y.material.restitution));
            for (unsigned i = start; i < end; ++i)
                if (pages.rows[first + i].normal > 0)
                    ++result.warmStarts;
            start = end;
        }
    }
    completePatches = touching == used.pairs;
    required.points = std::max(required.points, used.points);
    required.rows = std::max(required.rows, used.rows);
    required.events = std::max(required.events, used.events);
    if (used.points > out.size() || used.points > pages.rows.size() || used.events > pages.events.size())
        return Status::insufficientCapacity;
    result.contacts = used.points;
    return Status::advanced;
}

Coverage World::Impl::drift(const StepView &coverage, float duration) {
    const M world(frame.axes);
    workers.batch(active.size(), [&](std::size_t begin, std::size_t end, auto &) {
        for (auto k = begin; k < end; ++k) {
            const auto &s = states[active[k]];
            const auto i = s.handle.slot;
            const auto &p = properties[i];
            if (p.motion == Motion::fixed)
                continue;
            boundsPage[i].lo = dx[i];
            dx[i] += duration * velocity[i];
            if (spin[i] != V(0)) {
                auto &q = rotations[i];
                const float rate = glm::length(spin[i]);
                if (rate > 0)
                    q = glm::normalize(glm::angleAxis(rate * duration, (world * spin[i]) / rate) * q);
            }
        }
    });
    // A user coverage callback may be stateful. Preserve stable owner order.
    for (const auto &s : awake()) {
        const auto i = s.handle.slot;
        const auto &p = properties[i];
        if (p.motion == Motion::fixed)
            continue;
        const D from = s.current.center + frame.offset(boundsPage[i].lo);
        const D to = s.current.center + frame.offset(dx[i]);
        if (coverage({from, to, coverage.chunks ? p.radius + skin : p.radius}) == Coverage::pending)
            return Coverage::pending;
    }
    return Coverage::ready;
}

void World::Impl::commit(Array<Contact> &last, Budget used) {
    const M world(frame.axes);
    for (auto &s : awake()) {
        const auto i = s.handle.slot;
        if (properties[i].motion == Motion::fixed)
            continue;
        const bool translated = s.previous.center != s.current.center || dx[i] != V(0);
        s.previous = s.current;
        s.current.center += frame.offset(dx[i]);
        s.current.rotation = rotations[i];
        s.velocity = world * velocity[i];
        s.spin = world * spin[i];
        if (translated)
            indexPublished(s);
    }
    ++revision;
    history.swap(last);
    cached = used.points;
    events.swap(pages.events);
    if (reports)
        reports->published.swap(reports->staged);
    published = used.events;
    lastH = h;
}

Result World::step(const Gravity &gravity, const CoverageQuery &coverage) {
    return advance(gravity, &coverage, nullptr);
}

Result World::step(const Gravity &gravity, const StaticView &view) {
    return advance(gravity, nullptr, &view);
}

void World::freeze() { impl_->freeze(); }

void World::Impl::freeze() {
    for (auto &s : states) {
        const bool translated = s.previous.center != s.current.center;
        s.previous = s.current;
        if (translated)
            indexPublished(s);
    }
}

Result World::step(const Gravity &g, const StaticView &view, std::span<const TrialMotion> motions) {
    for (const auto &m : motions) {
        const auto slot = impl_->states[impl_->lookup(m.body)].handle.slot;
        if (!finite(m.velocity) || !finite(m.spin) || impl_->properties[slot].motion != Motion::dynamic ||
            impl_->asleep(slot))
            throw std::invalid_argument("trial motion requires an active dynamic body and finite velocities");
    }
    return advance(g, nullptr, &view, motions);
}

Result World::advance(const Gravity &gravity, const CoverageQuery *custom, const StaticView *chunks,
                      std::span<const TrialMotion> motions) {
    const StepView view{custom, chunks};
    auto &x = *impl_;
    auto &p = x.pages;
    const auto epoch = chunks ? std::optional(chunks->epoch()) : std::nullopt;
    x.collectActive();
    struct Trial {
        Impl &impl;
        bool committed{};
        ~Trial() {
            if (!committed)
                impl.rollback();
        }
    } trial{x};
    const auto scene = chunks ? chunks->scene() : 0;
    if (x.sleepers) {
        if (x.priorGravity != gravity || x.scene != scene)
            x.wakeAll();
        else if (chunks && x.staticEpoch != epoch) {
            for (const auto &s : x.states) {
                const auto i = s.handle.slot;
                if (x.asleep(i) &&
                    !chunks->unchanged({s.current.center, s.current.center, x.properties[i].radius + skin},
                                       *x.staticEpoch))
                    x.wake(i);
            }
        }
    }
    // Each additional trial strictly increases the active set. A CCD
    // redirection may hit a sleeping island after the discrete solve.
    for (;;) {
        x.restart = false;
        x.collectActive();
        x.resetTrial();
        // Before the first prediction this scratch mask identifies bodies
        // whose external solve already integrated gravity. CCD takes it over
        // immediately afterwards, retaining its selections across substeps.
        std::ranges::fill(x.selected, 0);
        const M local(glm::transpose(x.frame.axes));
        for (const auto &m : motions) {
            const auto i = m.body.slot;
            x.selected[i] = 1;
            x.velocity[i] = local * m.velocity;
            x.spin[i] = local * m.spin;
        }
        Solver solver{x.velocity, x.spin, p.rows, x.soft};
        Result result{Status::advanced, {}, 0, 0, 0};
        auto old = contacts();
        const auto dynamicCount = std::size_t(std::ranges::find(old, true, &Contact::streamed) - old.begin());
        if (x.scene != scene || x.staticEpoch != epoch)
            old = old.first(dynamicCount);
        if (chunks) {
            const double dt = x.timing.fixedDelta;
            for (const auto &s : x.awake()) {
                const auto &body = x.properties[s.handle.slot];
                if (body.motion == Motion::fixed)
                    continue;
                const D start = s.current.center;
                const double accel =
                    body.motion == Motion::dynamic ? glm::length(D(gravity.at(start, s.velocity))) : 0.;
                const D velocity = motions.empty() ? D(s.velocity) : x.frame.offset(x.velocity[s.handle.slot]);
                if (chunks->coverage({start, start + dt * velocity,
                                      body.radius + skin + float(dt * dt * accel)}) == Coverage::pending) {
                    x.freeze();
                    x.cached = dynamicCount;
                    result.status = Status::waitingForCoverage;
                    return result;
                }
            }
        }
        auto *next = &p.first;
        float ratio = x.cached ? x.h / x.lastH : 1.f;
        Budget used{};
        std::size_t count = 0;
        x.completePatches = false;
        for (unsigned step = 0; step < x.timing.substeps; ++step) {
            const auto before = x.tree.reinsertions();
            x.predict(gravity, step == 0);
            if (step == 0) {
                for (const auto &m : motions)
                    x.selected[m.body.slot] = 0;
                result.reinsertions = x.tree.reinsertions() - before;
                try {
                    result.required.pairs = x.pairs(x.restart);
                } catch (const SweepExhausted &) {
                    result.status = Status::ccdBudgetExhausted;
                    return result;
                }
                if (x.restart)
                    break;
            }
            if (!x.completePatches || !x.refresh(old, *next, result, count)) {
                count = 0;
                used = {};
                used.events = result.required.events;
                result.status = x.build(old, *next, solver, result, used, count, ratio, step);
                if (result.status == Status::insufficientCapacity)
                    return result;
            }
            if (chunks) {
                result.status = x.appendStatic(*chunks, old, *next, solver, result, used, count, ratio, step);
                if (result.status == Status::insufficientCapacity)
                    return result;
                x.completePatches = false;
            }
            if (x.reports)
                x.solveTracked(solver, count, *next, result);
            else
                x.solve(solver, count, *next, result);
            result.status = x.integrate(view, result);
            if (x.restart)
                break;
            if (result.status == Status::waitingForCoverage) {
                x.freeze();
                if (x.scene != scene || x.staticEpoch != epoch)
                    x.cached = dynamicCount;
                return result;
            }
            if (result.status == Status::ccdBudgetExhausted)
                return result;
            if (step + 1 == x.timing.substeps) {
                x.commit(*next, used);
                x.rest(result, count, gravity);
                x.staticEpoch = epoch;
                x.scene = scene;
                trial.committed = true;
            } else {
                old = std::span(*next).first(used.points);
                next = next == &p.first ? &p.second : &p.first;
                ratio = 1.f;
            }
        }
        if (!x.restart)
            return result;
    }
}
} // namespace omg::physics::rigid
