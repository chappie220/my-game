#include "engine/physics/rigid_solver.hpp"
#include "engine/physics/dynamic_tree.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace omg::physics::rigid {
namespace {
using namespace solver;
using Index = std::uint32_t;
using D = glm::dvec3;
template <class T> using Array = std::pmr::vector<T>;
constexpr float skin = .0005f;

template <class T> bool finite(T p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

bool unit(glm::quat q) {
    return std::abs(glm::length(q) - 1.f) < 1.e-5f;
}

struct Piece {
    Shape shape;
    V offset;
    M axes;
};
struct Properties {
    BodyId id;
    bool indexed;
    std::vector<Piece> pieces;
    M inverse;
    float mass, radius;
    Motion motion;
    Filter filter;
    Material material;
};

Properties assemble(Body &body) {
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

    const D com = first / total;
    glm::dmat3 tensor(0);
    Properties result{};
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
        result.radius = std::max(result.radius, glm::length(extent));
        result.pieces.push_back({std::move(part.shape), offset, axes});
    }
    if (!(glm::determinant(tensor) > 0 && std::isfinite(result.radius)))
        throw std::invalid_argument("singular assembly inertia");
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

// Buffers are sized once, indexed by count and reset by moving the cursors.
// Contact history and event publication have separate committed pages.
struct Pages {
    Array<Pair> pairs;
    Array<Contact> first, second;
    Array<Row> rows;
    Array<Block> blocks;
    Array<Event> events;
    Pages(Budget b, std::pmr::memory_resource &r)
        : pairs(b.pairs, &r), first(b.points, &r), second(b.points, &r), rows(b.rows / 3, &r),
          blocks(b.rows / 3, &r), events(b.events, &r) {}
};

struct Candidate {
    Point point;
    V normal;
    Index left, right;
};

// A compound may expose several child manifolds. Retain the deepest point,
// then maximize the covered area when a fifth candidate joins the set.
struct Surface {
    Candidate data[5];
    unsigned count{};
    void add(Candidate point) {
        data[count] = point;
        if (count < 4) {
            ++count;
            return;
        }
        auto gap = [](const Candidate &p) { return glm::dot(p.normal, p.point.b - p.point.a); };
        const auto deepest = std::ranges::min_element(data, {}, gap);
        float best = -1;
        unsigned discard = 0;
        for (unsigned i = 0; i < 5; ++i) {
            if (&data[i] == deepest)
                continue;
            V p[4];
            unsigned k = 0;
            for (unsigned j = 0; j < 5; ++j)
                if (j != i)
                    p[k++] = data[j].point.a;
            float area = 0;
            for (unsigned j = 0; j < 4; ++j)
                area += glm::length(glm::cross(p[(j + 1) % 4] - p[j], p[(j + 2) % 4] - p[j]));
            if (area > best) {
                best = area;
                discard = i;
            }
        }
        data[discard] = point;
    }
};
} // namespace

void Snapshot::interpolate(double alpha, std::span<Pose> dst) const {
    if (!(alpha >= 0 && alpha <= 1) || dst.size() != bodies.size())
        throw std::invalid_argument("invalid physics snapshot request");
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        const auto &a = bodies[i].previous;
        const auto &b = bodies[i].current;
        dst[i] = {a.center + alpha * (b.center - a.center),
                  glm::normalize(glm::slerp(a.rotation, b.rotation, float(alpha)))};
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
V Gravity::at(D position) const {
    if (!center_)
        return acceleration_;
    const D delta = *center_ - position;
    const double length = glm::length(delta);
    if (length == 0)
        throw std::domain_error("radial gravity undefined at the center");
    return V(delta / length) * acceleration_.x;
}

struct World::Impl {
    std::pmr::memory_resource &resource;
    ResourceStore<BodyId, RigidTag> handles;
    Array<Properties> properties;
    Array<State> states;
    Array<V> base, dx, velocity, spin;
    Array<glm::quat> rotations, initial;
    Array<M> axes, inverse;
    Array<unsigned char> incident;
    Array<Contact> history;
    Array<Event> events;
    DynamicTree tree;
    Pages pages;
    LocalFrame frame;
    std::optional<D> anchor;
    Schedule timing;
    Softness soft{};
    float h{}, lastH{};
    std::size_t cached{}, published{};
    bool completePatches{}, independent{};

    Impl(std::size_t n, Budget b, std::pmr::memory_resource &r)
        : resource(r), properties(n, &r), states(&r), base(n, &r), dx(n, &r), velocity(n, &r), spin(n, &r),
          rotations(n, &r), initial(n,&r), axes(n, &r), inverse(n, &r), incident(n,&r), history(b.points, &r), events(b.events, &r),
          tree(n, r), pages(b, r) {
        states.reserve(n);
    }

    void resetTrial();
    void predict(const Gravity &, bool index);
    bool refresh(std::span<const Contact>, Array<Contact>&, Result&, std::size_t);
    Surface narrow(Index a, Index b, float band) const;
    Status build(std::span<const Contact> old, Array<Contact> &out, Solver &solver, Result &result,
                 Budget &used, std::size_t &blocks, float ratio, unsigned substep);
    Coverage integrate(const CoverageQuery &);
    void commit(Array<Contact> &last, Budget used);
};

World::World(std::size_t capacity, Budget b, LocalFrame frame, std::pmr::memory_resource &r)
    : impl_(std::make_unique<Impl>(capacity, b, r)) {
    configure({});
    reframe(frame);
}
World::~World() = default;

BodyHandle World::create(Body body) {
    auto &x = *impl_;
    const auto pos = std::ranges::lower_bound(x.states, body.id, {}, &State::id);
    if (!body.id || (pos != x.states.end() && pos->id == body.id))
        throw std::invalid_argument("invalid or duplicate body ID");
    if (x.states.size() == x.properties.size())
        throw std::length_error("body capacity exceeded");
    auto properties = assemble(body);
    const auto handle = x.handles.emplace(body.id);
    if (handle.slot >= x.properties.size()) {
        x.handles.erase(handle);
        throw std::length_error("retired rigid body slots exhausted capacity");
    }
    x.properties[handle.slot] = std::move(properties);
    x.states.insert(pos, State{body.id, handle, body.pose, body.pose, body.velocity, body.spin});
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
    x.states.erase(std::ranges::lower_bound(x.states, id, {}, &State::id));
    x.handles.erase(handle);
    auto &retired = x.properties[handle.slot];
    if (retired.indexed)
        x.tree.erase(handle.slot);
    retired.pieces.clear();
    auto remove = [id](auto &items, std::size_t count) {
        return std::size_t(std::remove_if(items.begin(), items.begin() + count,
                                          [id](const auto &c) { return c.a == id || c.b == id; }) -
                           items.begin());
    };
    x.cached = remove(x.history, x.cached);
    x.published = remove(x.events, x.published);
}

void World::configure(Schedule timing, std::optional<Spring> spring) {
    if (!(timing.fixedDelta > 0 && std::isfinite(timing.fixedDelta)) || !timing.substeps ||
        !timing.iterations)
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

void World::reserve(Budget b) {
    auto &x = *impl_;
    if (b.points < x.cached || b.events < x.published)
        throw std::invalid_argument("budget cannot evict a published page");
    Pages replacement(b, x.resource);
    Array<Contact> history(b.points, &x.resource);
    Array<Event> events(b.events, &x.resource);
    std::copy_n(x.history.begin(), x.cached, history.begin());
    std::copy_n(x.events.begin(), x.published, events.begin());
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

void World::Impl::resetTrial() {
    const M local(glm::transpose(frame.axes));
    // Keep the spatial index in a persistent frame. If the active group
    // outgrows it, recenter on the extent of the entire group, not one ID.
    if (!states.empty()) {
        const auto toLocal = glm::transpose(frame.axes);
        D lo = toLocal * (states.front().current.center-frame.origin), hi = lo;
        for (const auto &s : states) {
            const D p = toLocal * (s.current.center-frame.origin);
            lo = glm::min(lo,p);
            hi = glm::max(hi,p);
        }
        if (glm::any(glm::greaterThan(hi-lo,D(512))))
            throw std::out_of_range("rigid group exceeds 512 m local extent");
        if (!anchor || glm::any(glm::greaterThan(hi-*anchor,D(256))) ||
            glm::any(glm::greaterThan(*anchor-lo,D(256))))
            anchor = (hi+lo)*.5;
    }
    for (const auto &s : states) {
        const Index i = s.handle.slot;
        base[i] = V(glm::transpose(frame.axes)*(s.current.center-frame.origin) - *anchor);
        dx[i] = V(0);
        velocity[i] = local * s.velocity;
        spin[i] = local * s.spin;
        initial[i] = rotations[i] = s.current.rotation;
    }
}

void World::Impl::predict(const Gravity &gravity, bool index) {
    const M local(glm::transpose(frame.axes));
    const V uniform = local * gravity.uniform();
    for (const auto &s : states) {
        const auto i = s.handle.slot;
        auto &p = properties[i];
        const auto &m = p.material;
        if (p.motion == Motion::dynamic) {
            const V g =
                gravity.radial() ? local * gravity.at(s.current.center + frame.offset(dx[i])) : uniform;
            velocity[i] = (velocity[i] + h * g) / (1 + h * m.linearDamping);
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
        // Index only the interval starting at the committed state. No
        // speculative substep pose is ever written to the persistent tree.
        const float dt = float(timing.fixedDelta);
        const V travel = velocity[i]*dt;
        const float turn = glm::length(spin[i])*p.radius*dt;
        const V accel = p.motion == Motion::dynamic ?
            glm::abs(gravity.radial() ? local*gravity.at(s.current.center) : uniform)*dt*(dt-h) : V(0);
        const V band = V(skin+turn) + accel;
        const V margin = skin + glm::abs(travel) + turn;
        tree.update(i,s.id,base[i]+lo+glm::min(travel,V(0))-band,
                    base[i]+hi+glm::max(travel,V(0))+band,margin);
        p.indexed = true;
    }
}

Surface World::Impl::narrow(Index a, Index b, float band) const {
    Surface surface;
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
    result.warmStarts = 0;
    for (auto &b : std::span(pages.blocks).first(count)) {
        const auto a = b.a, j = b.b;
        if (glm::dot(rotations[a], initial[a]) < .99995f ||
            glm::dot(rotations[j], initial[j]) < .99995f)
            return false;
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
            const float gap = glm::dot(displacement,b.normal);
            if (gap > skin || glm::dot(displacement,displacement) > .0001f)
                return false;
            r.momentA = glm::cross(r.ra,b.normal);
            r.momentB = glm::cross(r.rb,b.normal);
            if (glm::dot(velocity[j]-velocity[a],b.normal)+glm::dot(spin[j],r.momentB)-
                glm::dot(spin[a],r.momentA) < -.5f)
                return false;
            out[k] = c;
            result.maxDepth = std::max(result.maxDepth,-gap);
            r.target = -gap * (gap > 0 ? 1.f/h : soft.biasRate);
            r.normal = c.support;
            r.impact = false;
            result.warmStarts += c.support > 0;
            b.friction += c.tangent;
            b.center.ra += r.ra;
            b.center.rb += r.rb;
        }
        b.center.ra /= float(b.count);
        b.center.rb /= float(b.count);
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
    for (const auto [a, b] : std::span(pages.pairs).first(used.pairs)) {
        const auto &x = properties[a], &y = properties[b];
        const auto &f = x.filter, &g = y.filter;
        if (!(f.group & g.mask) || !(g.group & f.mask))
            continue;
        const bool trigger = f.layer == Layer::trigger || g.layer == Layer::trigger;
        const bool writeA = x.mass > 0 && (g.layer != Layer::debris || f.layer == Layer::debris);
        const bool writeB = y.mass > 0 && (f.layer != Layer::debris || g.layer == Layer::debris);
        if (!trigger && !writeA && !writeB)
            continue;
        while (!old.empty() && std::pair{old.front().a, old.front().b} < std::pair{x.id, y.id})
            old = old.subspan(1);
        const V relative = (base[b] - base[a]) + (dx[b] - dx[a]);
        Surface surface;
        const bool refresh = substep && !trigger && !old.empty() &&
            old.front().a == x.id && old.front().b == y.id &&
            glm::dot(rotations[a],initial[a]) > .99995f &&
            glm::dot(rotations[b],initial[b]) > .99995f;
        if (refresh) {
            for (const auto &c : old) {
                if (c.a != x.id || c.b != y.id)
                    break;
                const V ra = axes[a]*c.anchorA;
                const V rb = axes[b]*c.anchorB;
                const V delta = relative + rb - ra;
                if (glm::dot(delta,c.normal) > skin || glm::dot(delta,delta) > .0001f) {
                    surface.count = 0;
                    break;
                }
                surface.add({{ra,relative+rb,c.feature},c.normal,c.partA,c.partB});
            }
        }
        const bool reused = surface.count != 0;
        if (reused)
            result.anchorRefreshes += surface.count;
        else {
            surface = narrow(a,b,trigger ? 0.f : skin);
            ++result.narrowTests;
        }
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
                    if (prior.a != x.id || prior.b != y.id)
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
    // Fuse warm start, iterations and writeback when no mutable body is
    // shared. Count read-only dynamic endpoints too (one-way debris).
    independent = true;
    std::ranges::fill(incident,0);
    for (const auto &b : std::span(pages.blocks).first(blocks)) {
        if ((properties[b.a].mass && incident[b.a]++) ||
            (properties[b.b].mass && incident[b.b]++)) {
            independent = false;
            break;
        }
    }
    required.points = std::max(required.points, used.points);
    required.rows = std::max(required.rows, used.rows);
    required.events = std::max(required.events, used.events);
    if (used.points > out.size() || used.points > pages.rows.size() || used.events > pages.events.size())
        return Status::insufficientCapacity;
    result.contacts = used.points;
    return Status::advanced;
}

Coverage World::Impl::integrate(const CoverageQuery &coverage) {
    const M world(frame.axes);
    for (const auto &s : states) {
        const auto i = s.handle.slot;
        const auto &p = properties[i];
        if (p.motion == Motion::fixed)
            continue;
        const D from = s.current.center + frame.offset(dx[i]);
        dx[i] += h * velocity[i];
        const D to = s.current.center + frame.offset(dx[i]);
        if (coverage({from, to, p.radius}) == Coverage::pending)
            return Coverage::pending;
        if (spin[i] != V(0)) {
            auto &q = rotations[i];
            q = glm::normalize(q + (.5f * h) * glm::quat(0.f, world * spin[i]) * q);
        }
    }
    return Coverage::ready;
}

void World::Impl::commit(Array<Contact> &last, Budget used) {
    const M world(frame.axes);
    for (auto &s : states) {
        const auto i = s.handle.slot;
        if (properties[i].motion == Motion::fixed)
            continue;
        s.previous = s.current;
        s.current.center += frame.offset(dx[i]);
        s.current.rotation = rotations[i];
        s.velocity = world * velocity[i];
        s.spin = world * spin[i];
    }
    history.swap(last);
    cached = used.points;
    events.swap(pages.events);
    published = used.events;
    lastH = h;
}

Result World::step(const Gravity &gravity, const CoverageQuery &coverage) {
    auto &x = *impl_;
    auto &p = x.pages;
    x.resetTrial();
    Solver solver{x.velocity, x.spin, p.rows, x.soft};
    Result result{Status::advanced, {}, 0, 0, 0};
    auto old = contacts();
    auto *next = &p.first;
    float ratio = x.cached ? x.h / x.lastH : 1.f;
    Budget used{};
    std::size_t count = 0;
    x.completePatches = false;
    for (unsigned step = 0; step < x.timing.substeps; ++step) {
        const auto before = x.tree.reinsertions();
        x.predict(gravity,step == 0);
        if (step == 0) {
            result.reinsertions = x.tree.reinsertions()-before;
            result.required.pairs = x.tree.pairs(p.pairs);
        }
        if (!x.completePatches || !x.refresh(old,*next,result,count)) {
            count = 0;
            used = {};
            used.events = result.required.events;
            result.status = x.build(old, *next, solver, result, used, count, ratio, step);
            if (result.status == Status::insufficientCapacity)
                return result;
        }
        const auto blocks = std::span(p.blocks).first(count);
        if (x.independent) {
            for (auto &block : blocks) {
                solver.warm(block);
                for (unsigned iteration = 0; iteration < x.timing.iterations; ++iteration)
                    if (solver.solve(block) == Solver::Change::unchanged)
                        break;
                solver.save(block,*next);
            }
        } else {
            for (const auto &block : blocks)
                solver.warm(block);
            for (unsigned iteration = 0; iteration < x.timing.iterations; ++iteration) {
                bool changed = false;
                for (auto &block : blocks)
                    changed |= solver.solve(block) == Solver::Change::applied;
                if (!changed)
                    break;
            }
            for (const auto &block : blocks)
                solver.save(block, *next);
        }
        if (x.integrate(coverage) == Coverage::pending) {
            for (auto &s : x.states)
                s.previous = s.current;
            result.status = Status::waitingForCoverage;
            return result;
        }
        if (step + 1 == x.timing.substeps)
            x.commit(*next, used);
        else {
            old = std::span(*next).first(used.points);
            next = next == &p.first ? &p.second : &p.first;
            ratio = 1.f;
        }
    }
    return result;
}
} // namespace omg::physics::rigid
