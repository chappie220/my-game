#include "engine/physics/rigid_solver.hpp"
#include <algorithm>
#include <cmath>

namespace omg::physics::rigid::solver {
namespace {
// J_i M^-1 J_j^T, including both angular Jacobians.
float response(const Block &b, const Arms &i, V axis, const Arms &j, V other) {
    return (b.left.mass + b.right.mass) * glm::dot(axis, other) +
           glm::dot(glm::cross(i.ra, axis), b.left.inertia * glm::cross(j.ra, other)) +
           glm::dot(glm::cross(i.rb, axis), b.right.inertia * glm::cross(j.rb, other));
}
} // namespace

V Solver::relative(const Block &b, const Arms &r) const {
    return (v[b.b] - v[b.a]) + (glm::cross(w[b.b], r.rb) - glm::cross(w[b.a], r.ra));
}

float Solver::normalSpeed(const Block &b, const Row &r) const {
    return glm::dot(v[b.b] - v[b.a], b.normal) + glm::dot(w[b.b], r.momentB) - glm::dot(w[b.a], r.momentA);
}

void Solver::push(const Block &b, const Row &r, float impulse) {
    if (b.left.mass > 0) {
        v[b.a] -= (impulse * b.left.mass) * b.normal;
        w[b.a] -= b.left.inertia * (impulse * r.momentA);
    }
    if (b.right.mass > 0) {
        v[b.b] += (impulse * b.right.mass) * b.normal;
        w[b.b] += b.right.inertia * (impulse * r.momentB);
    }
}

void Solver::apply(const Block &b, const Arms &r, V impulse) {
    if (b.left.mass > 0) {
        v[b.a] -= impulse * b.left.mass;
        w[b.a] -= b.left.inertia * glm::cross(r.ra, impulse);
    }
    if (b.right.mass > 0) {
        v[b.b] += impulse * b.right.mass;
        w[b.b] += b.right.inertia * glm::cross(r.rb, impulse);
    }
}

void Solver::prepare(Block &b, std::span<const Contact> contacts, float restitution) {
    for (unsigned i = 0; i < b.count; ++i) {
        const auto k = b.first + i;
        Row &r = rows[k];
        r.momentA = glm::cross(r.ra, b.normal);
        r.momentB = glm::cross(r.rb, b.normal);
        const float vn = normalSpeed(b, r);
        r.impact = vn < -.5f;
        // Capture approach speed before applying any cached impulses.
        if (r.impact)
            r.target = std::max(r.target, -vn * restitution);
        r.normal = r.impact ? 0.f : contacts[k].support;
        if (!r.impact)
            b.friction += contacts[k].tangent;
        b.center.ra += r.ra;
        b.center.rb += r.rb;
        r.diagonal = response(b, r, b.normal, r, b.normal) + soft.gamma;
        if (i % 2 == 1) {
            Row &s = rows[k - 1];
            s.coupling = response(b, s, b.normal, r, b.normal);
            s.determinant = s.diagonal * r.diagonal - s.coupling * s.coupling;
        }
    }
    b.center.ra /= float(b.count);
    b.center.rb /= float(b.count);
    if (b.count > 1) {
        float sum = 0;
        for (const auto &row : rows.subspan(b.first, b.count)) {
            const auto radius = glm::cross(row.ra - b.center.ra, b.normal);
            sum += glm::dot(radius, radius);
        }
        b.radius = std::sqrt(sum / float(b.count));
        b.twistMass = 1.f / glm::dot(b.normal, (b.left.inertia + b.right.inertia) * b.normal);
    }
    const auto [u, t] = b.basis;
    const auto &center = b.center;
    const float ut = response(b, center, u, center, t);
    b.tangentMass =
        glm::inverse(glm::mat2(response(b, center, u, center, u), ut, ut, response(b, center, t, center, t)));
}

void Solver::warm(const Block &b) {
    for (auto &r : rows.subspan(b.first, b.count))
        push(b, r, r.normal);
    if (b.friction != glm::vec2(0))
        apply(b, b.center, b.basis.expand(b.friction));
}

Solver::Change Solver::solve(Block &b) {
    Change changed = Change::unchanged;
    // Opposite corners form a two-row complementarity problem. Solving them
    // together avoids a spurious rocking torque on a symmetric support face.
    for (unsigned i = 0; i < b.count;) {
        Row &x = rows[b.first + i];
        const float dx = x.target - normalSpeed(b, x) - soft.gamma * x.normal;
        if (i % 2 == 1 || i + 1 == b.count ||
            x.determinant <= 1.e-6f * x.diagonal * rows[b.first + i + 1].diagonal) {
            // One point or nearly dependent rows: projected scalar Gauss-Seidel.
            const float next = std::max(0.f, x.normal + dx / x.diagonal);
            if (next != x.normal) {
                push(b, x, next - x.normal);
                changed = Change::applied;
            }
            x.normal = next;
            ++i;
            continue;
        }
        Row &y = rows[b.first + i + 1];
        const float dy = y.target - normalSpeed(b, y) - soft.gamma * y.normal;
        const float a = x.diagonal, d = y.diagonal, c = x.coupling;
        float nx = x.normal + (d * dx - c * dy) / x.determinant;
        float ny = y.normal + (a * dy - c * dx) / x.determinant;
        if (nx < 0 || ny < 0) {
            const float p = dx + a * x.normal + c * y.normal;
            const float q = dy + c * x.normal + d * y.normal;
            nx = std::max(0.f, p / a);
            ny = 0;
            if (c * nx < q) {
                nx = 0;
                ny = std::max(0.f, q / d);
            }
        }
        if (nx != x.normal || ny != y.normal) {
            push(b, x, nx - x.normal);
            push(b, y, ny - y.normal);
            changed = Change::applied;
        }
        x.normal = nx;
        y.normal = ny;
        i += 2;
    }
    // One friction budget for the supporting face. Individual corners
    // otherwise slip prematurely as the normal pressure shifts downhill.
    float total = 0;
    for (auto &r : rows.subspan(b.first, b.count))
        total += r.normal;
    auto t = b.friction - b.tangentMass * b.basis.project(relative(b, b.center));
    // Convert torque to the equivalent tangent impulse at the patch radius
    // before testing the static cone and projecting onto the kinetic cone.
    float twist = 0;
    float length2 = glm::dot(t, t);
    if (b.radius > 0) {
        const float speed = glm::dot(w[b.b] - w[b.a], b.normal);
        twist = b.twist - b.twistMass * speed;
        const float equivalent = twist / b.radius;
        length2 += equivalent * equivalent;
    }
    const float limit = b.stick * total;
    if (length2 > limit * limit) {
        const float scale = (b.slide * total) / std::sqrt(length2);
        t *= scale;
        twist *= scale;
    }
    if (t != b.friction) {
        apply(b, b.center, b.basis.expand(t - b.friction));
        b.friction = t;
        changed = Change::applied;
    }
    if (twist != b.twist) {
        const V torque = (twist - b.twist) * b.normal;
        w[b.a] -= b.left.inertia * torque;
        w[b.b] += b.right.inertia * torque;
        b.twist = twist;
        changed = Change::applied;
    }
    return changed;
}

void Solver::save(const Block &b, std::span<Contact> contacts) const {
    float total = 0;
    for (const auto &r : rows.subspan(b.first, b.count))
        total += r.normal;
    for (unsigned i = 0; i < b.count; ++i) {
        const auto k = b.first + i;
        contacts[k].support = rows[k].impact ? 0.f : rows[k].normal;
        contacts[k].tangent = total > 0 ? b.friction * (contacts[k].support / total) : glm::vec2(0);
    }
}
} // namespace omg::physics::rigid::solver
