#include "engine/physics/vehicle_cabin.hpp"
#include "engine/physics/character_obstacles.hpp"
#include <algorithm>
#include <cassert>
#include <stdexcept>

namespace omg::physics::vehicle::detail {
namespace {
using V = glm::vec3;
using D = glm::dvec3;
bool inside(const CabinBox &b, D foot) {
    return glm::all(glm::lessThanEqual(glm::abs(foot - D(b.center)), D(b.half)));
}

// Six outward-facing quads with independent stable triangle feature IDs.
void box(std::vector<rigid::WorldTriangle> &mesh, CabinBox solid) {
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned j = (i + 1) % 3, k = (i + 2) % 3;
        for (double side : {-1., 1.}) {
            D c(solid.center), a(0), b(0);
            c[i] += side * solid.half[i];
            a[j] = side * solid.half[j];
            b[k] = solid.half[k];
            mesh.push_back({c - a - b, c + a - b, c + a + b, mesh.size() + 1});
            mesh.push_back({c - a - b, c + a + b, c - a + b, mesh.size() + 1});
        }
    }
}
rigid::Grid cell(const CabinSpec &s) {
    const double width = 2. * std::max({s.bounds.half.x, s.bounds.half.y, s.bounds.half.z}) + 16.;
    return {D(s.bounds.center) - D(width * .5), width, {1, 1, 1}};
}
} // namespace

CabinSpec makeCabin(const VehicleSpec &vehicle) {
    CabinSpec s{};
    const float x = vehicle.half.x, y = vehicle.half.y;
    // The aft landing is one step below the deck. Its transfer band lies
    // outside the rigid hull even for a capsule standing on its inner edge.
    const float deck = .15f - vehicle.half.z - vehicle.com.z + (vehicle.marine ? .50f : 0.f);
    const float step = deck - .16f, wall = vehicle.marine ? 1.18f : 2.30f;
    s.bounds = {{-.60f, 0, deck + 1.30f}, {x + .60f, y, 1.65f}};
    s.entrance = {{-x - .60f, 0, step + .001f}, {.27f, .34f, .04f}};
    auto add = [&](V center, V half) { s.solids[s.count++] = {center, half}; };
    add({0, 0, deck - .055f}, {x, y, .055f});
    add({-x - .60f, 0, step - .055f}, {.60f, .74f, .055f});
    add({x - .05f, 0, deck + wall * .5f}, {.05f, y, wall * .5f});
    for (float side : {-1.f, 1.f}) {
        add({0, side * (y - .05f), deck + wall * .5f}, {x, .05f, wall * .5f});
        add({-x + .05f, side * (y + .66f) * .5f, deck + wall * .5f}, {.05f, (y - .66f) * .5f, wall * .5f});
        add({-x - .60f, side * .70f, step + .56f}, {.60f, .04f, .56f});
    }
    if (!vehicle.marine)
        add({0, 0, deck + wall + .04f}, {x, y, .04f});
    return s;
}

void validateCabin(const CabinSpec &s) {
    const auto valid = [](CabinBox b) {
        return std::isfinite(glm::length(b.center)) && std::isfinite(glm::length(b.half)) &&
               glm::all(glm::greaterThan(b.half, V(0)));
    };
    if (!valid(s.bounds) || !valid(s.entrance) || !s.count || s.count > s.solids.size())
        throw std::invalid_argument("invalid cabin bounds or solid count");
    const auto within = [&](CabinBox b) {
        return glm::all(
            glm::lessThanEqual(glm::abs(b.center - s.bounds.center) + b.half, s.bounds.half + 1.e-5f));
    };
    if (!within(s.entrance))
        throw std::invalid_argument("entrance outside cabin");
    bool floor = false;
    for (unsigned i = 0; i < s.count; ++i) {
        const auto &b = s.solids[i];
        if (!valid(b) || !within(b))
            throw std::invalid_argument("invalid cabin collision solid");
        const V delta = glm::abs(s.entrance.center - b.center);
        if (delta.x + s.entrance.half.x <= b.half.x && delta.y + s.entrance.half.y <= b.half.y &&
            std::abs(s.entrance.center.z - (b.center.z + b.half.z)) <= s.entrance.half.z)
            floor = true;
    }
    if (!floor)
        throw std::invalid_argument("unsupported cabin entrance");
}

Cabin::Cabin(const CabinSpec &s) : spec_(s), geometry_(cell(s), 1) {
    std::vector<rigid::WorldTriangle> mesh;
    mesh.reserve(s.count * 12);
    for (unsigned i = 0; i < s.count; ++i)
        box(mesh, s.solids[i]);
    rigid::PagePair pages(1);
    rigid::Command cmd = rigid::Mount{{0, 1}, rigid::cook({1, 1}, 1, {}, mesh)};
    if (rigid::seal(pages, {1, 1, {&cmd, 1}}) != rigid::Publish::accepted ||
        rigid::commit(geometry_, pages, 1) != rigid::Commit::applied)
        throw std::logic_error("cabin geometry publication failed");
}

bool Cabin::occupied() const {
    return std::ranges::any_of(riders_, [](const Rider &r) { return r.person != nullptr; });
}
bool Cabin::contains(BodyId id) const {
    return std::ranges::any_of(riders_, [id](const Rider &r) { return r.person && r.person->id() == id; });
}
CabinStatus Cabin::enter(CharacterCoupling &person, const rigid::LocalGrid &grid) {
    assert(!person.inGrid() && !person.seated());
    auto slot = std::ranges::find(riders_, nullptr, &Rider::person);
    if (slot == riders_.end())
        return CabinStatus::busy;
    auto next = person;
    next.enter(grid);
    const auto &pose = next.controller().current();
    if (!inside(spec_.entrance, pose.foot))
        return CabinStatus::outsideEntrance;
    const auto &c = person.config().locomotion.body;
    const auto view = geometry_.view();
    character_detail::Motor motor{view,
                                  c,
                                  {pose.foot, glm::dmat3(character_detail::basis(pose))},
                                  std::cos(glm::radians(c.maxSlopeDegrees)),
                                  pose.stance == Stance::standing ? c.standingHeight : c.crouchingHeight};
    const auto correction = motor.recover();
    if (!correction || glm::length(*correction) > c.skin + character_detail::tolerance)
        return CabinStatus::blocked;
    const auto support = motor.ground(*correction, spec_.entrance.half.z + 2 * c.skin);
    if (!support || support->support != Support::grounded)
        return CabinStatus::blocked;
    for (const auto &r : riders_)
        if (r.person && glm::distance(r.person->controller().current().foot, pose.foot) <
                            c.radius + r.person->config().locomotion.body.radius)
            return CabinStatus::blocked;
    person = next;
    slot->person = &person;
    return CabinStatus::entered;
}

CabinStatus Cabin::leave(CharacterCoupling &person, const rigid::LocalGrid &grid, const rigid::World &world,
                         const rigid::StaticView *exterior) {
    auto slot = std::ranges::find(riders_, &person, &Rider::person);
    if (slot == riders_.end())
        return CabinStatus::notAboard;
    const auto &pose = person.controller().current();
    if (!inside(spec_.entrance, pose.foot))
        return CabinStatus::outsideEntrance;
    auto next = person;
    next.leave(grid);
    if (exterior) {
        const auto &c = person.config().locomotion.body;
        const auto &out = next.controller().current();
        character_detail::Interactions ctx{world, person.config(), person.id(), 0, {}, {}, {}};
        character_detail::Motor motor{*exterior,
                                      c,
                                      {out.foot, glm::dmat3(character_detail::basis(out))},
                                      std::cos(glm::radians(c.maxSlopeDegrees)),
                                      out.stance == Stance::standing ? c.standingHeight : c.crouchingHeight,
                                      &ctx};
        const auto fail = [](CharacterStepStatus error) {
            return error == CharacterStepStatus::waitingForCoverage ? CabinStatus::waitingForCoverage
                                                                    : CabinStatus::blocked;
        };
        const auto correction = motor.recover();
        if (!correction)
            return fail(correction.error());
        if (glm::length(*correction) > c.skin + character_detail::tolerance)
            return CabinStatus::blocked;
        const auto ground = motor.ground(*correction, c.stepDownHeight);
        if (!ground)
            return fail(ground.error());
        if (ground->support != Support::grounded)
            return CabinStatus::blocked;
    }
    person = next;
    *slot = {};
    return CabinStatus::left;
}
CabinStatus Cabin::input(CharacterCoupling &person, LocomotionInput input) {
    auto slot = std::ranges::find(riders_, &person, &Rider::person);
    if (slot == riders_.end())
        return CabinStatus::notAboard;
    slot->input = input;
    return slot->result;
}

Coverage Cabin::trial(const rigid::LocalGrid &grid, V worldGravity) {
    const auto view = geometry_.view();
    const rigid::Gravity field(grid, D(worldGravity));
    for (auto &r : riders_) {
        if (!r.person)
            continue;
        r.next = *r.person;
        const auto step = r.next->step(view, local_, field, environment_, r.input);
        if (step.movement.status == CharacterStepStatus::waitingForCoverage)
            return Coverage::pending;
        // Transfers are explicit at the step barrier. A proposed departure
        // beyond the gangway without permission retains the last safe pose.
        r.trialResult = step.movement.status == CharacterStepStatus::advanced &&
                                inside(spec_.bounds, r.next->controller().current().foot)
                            ? CabinStatus::accepted
                            : CabinStatus::blocked;
    }
    return Coverage::ready;
}
void Cabin::freeze() {
    for (auto &r : riders_)
        if (r.person)
            r.person->freeze();
}
void Cabin::commit() {
    for (auto &r : riders_) {
        if (!r.person)
            continue;
        assert(r.next.has_value());
        r.result = r.trialResult;
        if (r.result == CabinStatus::accepted)
            *r.person = *r.next;
        else
            r.person->freeze();
        r.input = {};
        r.next.reset();
    }
}
} // namespace omg::physics::vehicle::detail
