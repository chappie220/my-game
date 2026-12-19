#include "engine/physics/character_locomotion.hpp"

#include <algorithm>
#include <initializer_list>
#include <cmath>
#include <gtest/gtest.h>
#include <vector>

namespace {
using namespace omg::physics;
using namespace omg::physics::rigid;
using State = LocomotionState;
using D = glm::dvec3;
using V = glm::vec3;
constexpr auto advanced = CharacterStepStatus::advanced;
constexpr V forward{1, 0, 0};
constexpr double radius = CharacterConfig{}.radius;
const Gravity gravity(V(0, 0, -9.81f));

struct Course {
    LocalFrame frame;
    std::vector<WorldTriangle> mesh;

    D world(double x, double y, double z) const { return frame.origin + frame.axes * D(x, y, z); }
    D local(D p) const { return glm::transpose(frame.axes) * (p - frame.origin); }
    void strip(double x0, double z0, double x1, double z1) {
        const auto a = world(x0, -3, z0), b = world(x1, -3, z1);
        const auto c = world(x1, 3, z1), d = world(x0, 3, z0);
        mesh.push_back({a, b, c, mesh.size() + 1});
        mesh.push_back({a, c, d, mesh.size() + 1});
    }
    void obstacle(double h, double width, double floor = 0, bool landing = true, double slope = 0) {
        strip(-4, floor, 0, floor);
        strip(0, floor, 0, h);
        strip(0, h, width, h + width * slope);
        strip(width, h + width * slope, width, floor);
        if (landing)
            strip(width, floor, 5, floor);
    }
    Mount mount(unsigned slot = 0, unsigned generation = 1) const {
        return {{slot, generation}, cook({1, slot + 1}, generation, frame, mesh)};
    }
};

void publish(StaticTable &table, unsigned epoch, std::initializer_list<Command> commands) {
    PagePair pages(commands.size());
    ASSERT_EQ(seal(pages, {epoch, epoch, {commands.begin(), commands.size()}}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, epoch), Commit::applied);
}

enum class Crossing { lowWall, platform, pier, broadWall };

void traverse(Crossing kind, int trial) {
    const bool pier = kind == Crossing::pier;
    const bool vault = kind == Crossing::lowWall;
    const State expected = vault ? State::Vault : State::Mantle;
    const double h = pier ? 1.6 + .04 * (trial % 10)
                          : kind == Crossing::platform ? 1.4 + .06 * (trial % 10)
                                                      : .48 + .08 * (trial % 10);
    const double width = vault ? .18 + .07 * (trial % 7) : 1.8 + .08 * (trial % 7);
    const double floor = pier ? -3. : 0.;
    const double angle = trial * .47;
    const D up = trial % 2 ? D(.6, 0, .8) : D(0, 0, 1);
    const D direction = D(up.z, 0, -up.x) * std::cos(angle) + D(0, std::sin(angle), 0);
    const D origin = trial % 3 ? D(1.e7, -1.e7, 1.e7) : D(0);
    Course course{{origin, {direction, glm::cross(up, direction), up}}, {}};
    course.obstacle(h, width, floor);
    StaticTable table(Grid{origin - D(16), 32, {1, 1, 1}}, 2);
    publish(table, 1, {course.mount()});
    const auto view = table.view();
    const Gravity field(origin - 6371000. * up, 9.81f);
    LocomotionEnvironment env;
    if (pier) {
        env.water = [&](D p, V axis, std::uint64_t) -> WaterResult {
            const D local = course.local(p);
            if (local.x >= 0 || local.z >= 1.35)
                return Dry{};
            const float depth = float((1.35 - local.z) / glm::dot(D(axis), up));
            return Submerged{10, p + double(depth) * D(axis), V(up), depth,
                             std::min(1.f, depth / 1.8f), {}, 1000};
        };
    }
    CharacterLocomotion mover({course.world(-.5, 0, 0), V(up), V(direction)});
    const auto &body = mover.controller();
    ASSERT_EQ(mover.step(view, field, env, {}).status, advanced);
    const State before = pier ? State::Swimming : State::Grounded;
    ASSERT_EQ(mover.state(), before);
    const LocomotionInput press{.99f * V(direction), Gait::Jog, false, true};
    for (int i = 0; i < 150; ++i) {
        const auto previous = body.current().foot;
        const auto result = mover.step(view, field, env, i < 2 ? press : LocomotionInput{});
        ASSERT_EQ(result.status, advanced) << i;
        ASSERT_EQ(result.from, i ? expected : before);
        ASSERT_EQ(result.to, mover.state());
        const D p = course.local(body.current().foot);
        // Independent distance from the capsule segment to the extruded rectangle.
        const double gapX = std::max({-p.x, p.x - width, 0.});
        const double gapZ = std::max(0., p.z + radius - h);
        ASSERT_GE(std::hypot(gapX, gapZ), radius) << i;
        ASSERT_GE(p.z, floor);
        ASSERT_LT(std::abs(p.y), .001);
        ASSERT_LE(glm::length(body.current().foot - previous), 4. / 60 + .0001);
        if (result.action == Action::completed) {
            ASSERT_GT(i, 2);
            ASSERT_EQ(result.to, State::Grounded);
            ASSERT_EQ(body.support(), Support::grounded);
            ASSERT_NEAR(p.z, vault ? 0 : h, .002);
            if (vault)
                ASSERT_GE(p.x, width + radius);
            else {
                ASSERT_GT(p.x, 0);
                ASSERT_LT(p.x, width);
            }
            return;
        }
        ASSERT_EQ(result.action, i == 0 ? Action::started : i == 1 ? Action::rejected : Action::progressing)
            << i << " rejection " << testing::PrintToString(result.rejection);
        if (i == 1)
            ASSERT_EQ(result.rejection, ClimbRejection::wrongState);
        ASSERT_EQ(result.to, expected);
    }
    FAIL() << "Traversal stalled";
}

TEST(CharacterLocomotion, VaultMantleAndSwimmingPierCompleteOnRealGeometry) {
    for (auto kind : {Crossing::lowWall, Crossing::platform, Crossing::pier, Crossing::broadWall}) {
        SCOPED_TRACE(int(kind));
        for (int i = 0; i < 100; ++i) {
            SCOPED_TRACE(i);
            ASSERT_NO_FATAL_FAILURE(traverse(kind, i));
        }
    }
}

enum class Invalid { tall, beam, thickAndCovered, steep, gap, skew, empty };

void reject(Invalid kind, int trial) {
    Course course{};
    const double shift = .001 * trial;
    const bool thick = kind == Invalid::thickAndCovered;
    const double width = thick ? 2. : .2;
    const double h = kind == Invalid::tall ? 2.4 : 1.1;
    if (kind == Invalid::empty)
        course.strip(-4, 0, 4, 0);
    else
        course.obstacle(h, width, 0, kind != Invalid::gap, kind == Invalid::steep ? 1.4 : 0.);
    if (kind == Invalid::beam || thick)
        course.strip(-3, 1.9, -.02, 1.9);
    StaticTable table(Grid{D(-16), 32, {1, 1, 1}}, 1);
    publish(table, 1, {course.mount()});
    const auto view = table.view();
    const V dir = kind == Invalid::skew ? V(.45f, .89f, 0) : forward;
    CharacterLocomotion mover({{-.45 - shift, 0, 0}, {0, 0, 1}, glm::normalize(dir)});
    ASSERT_EQ(mover.step(view, gravity, {}, {}).status, advanced);
    const auto before = mover.controller().current().foot;
    const auto r = mover.step(view, gravity, {}, {dir, Gait::Jog, false, true});
    ASSERT_EQ(r.status, advanced);
    ASSERT_EQ(r.action, Action::rejected);
    ASSERT_EQ(r.to, State::Grounded);
    ASSERT_TRUE(r.rejection);
    switch (kind) {
    case Invalid::tall: EXPECT_EQ(*r.rejection, ClimbRejection::tooHigh); break;
    case Invalid::thickAndCovered:
        EXPECT_TRUE(*r.rejection == ClimbRejection::tooThick || *r.rejection == ClimbRejection::blockedCeiling);
        break;
    case Invalid::beam: EXPECT_EQ(*r.rejection, ClimbRejection::blockedCeiling); break;
    case Invalid::steep: EXPECT_EQ(*r.rejection, ClimbRejection::steepTop); break;
    case Invalid::gap: EXPECT_EQ(*r.rejection, ClimbRejection::noLanding); break;
    case Invalid::skew: EXPECT_EQ(*r.rejection, ClimbRejection::oblique); break;
    case Invalid::empty: EXPECT_EQ(*r.rejection, ClimbRejection::noLedge); break;
    }
    const auto end = mover.controller().current().foot;
    EXPECT_LE(glm::length(end - before), .01);
    EXPECT_LT(end.x, -radius);
}

TEST(CharacterLocomotion, IneligibleGeometryRejectsWithoutCrossing) {
    for (auto kind : {Invalid::tall, Invalid::beam, Invalid::thickAndCovered, Invalid::steep,
                      Invalid::gap, Invalid::skew, Invalid::empty}) {
        SCOPED_TRACE(int(kind));
        for (int i = 0; i < 100; ++i) {
            SCOPED_TRACE(i);
            ASSERT_NO_FATAL_FAILURE(reject(kind, i));
        }
    }
}

enum class Mutation { reload, replaceWall, addBeam };

void changeDuringTraversal(Mutation kind, int trial) {
    Course lower{}, upper{};
    const double h = 1.1 + .001 * trial;
    lower.obstacle(h, .25);
    upper.strip(-4, 9, 4, 9);
    // The beam occupies another cell so adding it does not replace the target wall.
    StaticTable table(Grid{{-8, -8, -14.1}, 16, {1, 1, 2}}, 4);
    const auto wall = lower.mount();
    publish(table, 1, {wall, upper.mount(1)});
    CharacterLocomotion mover({{-.5, 0, 0}});
    const auto &body = mover.controller();
    ASSERT_EQ(mover.step(table.view(), gravity, {}, {}).status, advanced);
    const auto start = mover.step(table.view(), gravity, {}, {forward, Gait::Jog, false, true});
    ASSERT_EQ(start.action, Action::started);
    ASSERT_EQ(start.to, State::Vault);
    ASSERT_EQ(mover.step(table.view(), gravity, {}, {}).action, Action::progressing);
    const auto previous = body.current();
    const auto speed = body.velocity();
    const auto tick = mover.tick();
    if (kind == Mutation::reload) {
        publish(table, 2, {Unmount{{0, 1}, wall.chunk->key}});
        for (int i = 0; i < 6; ++i) {
            const auto result = mover.step(table.view(), gravity, {}, {});
            ASSERT_EQ(result.status, CharacterStepStatus::waitingForCoverage);
            ASSERT_EQ(mover.tick(), tick);
            ASSERT_EQ(mover.state(), State::Vault);
            ASSERT_EQ(body.velocity(), speed);
            for (double alpha : {0., .25, .5, 1.}) {
                const auto sample = body.sample(alpha);
                ASSERT_EQ(sample.foot, previous.foot);
                ASSERT_EQ(sample.up, previous.up);
                ASSERT_EQ(sample.forward, previous.forward);
                ASSERT_EQ(sample.stance, previous.stance);
            }
        }
        publish(table, 3, {Mount{{0, 2}, wall.chunk}});
    } else if (kind == Mutation::replaceWall) {
        Course replacement{};
        replacement.obstacle(h + .2, .25);
        publish(table, 2, {Unmount{{0, 1}, wall.chunk->key}, replacement.mount(0, 2)});
    } else {
        upper.strip(-2, 2.15, 2, 2.15);
        publish(table, 2, {Unmount{{1, 1}, {1, 2}}, upper.mount(1, 2)});
    }

    for (int i = 0; i < 100; ++i) {
        const auto last = body.current().foot;
        const auto result = mover.step(table.view(), gravity, {}, {});
        ASSERT_EQ(result.status, advanced);
        const auto p = body.current().foot;
        ASSERT_LE(glm::length(p - last), 4. / 60 + .0001);
        if (kind == Mutation::addBeam) {
            const float height = body.current().stance == Stance::standing ? 1.8f : 1.15f;
            ASSERT_LE(p.z + height, 2.15);
        }
        if (result.action == Action::aborted) {
            ASSERT_NE(kind, Mutation::reload);
            ASSERT_EQ(result.rejection, kind == Mutation::replaceWall ? ClimbRejection::targetChanged
                                                                     : ClimbRejection::pathBlocked);
            ASSERT_EQ(p, last);
            ASSERT_LT(p.x, -radius);
            ASSERT_NE(mover.state(), State::Vault);
            return;
        }
        if (result.action == Action::completed) {
            ASSERT_EQ(kind, Mutation::reload);
            ASSERT_EQ(mover.state(), State::Grounded);
            ASSERT_GT(p.x, .25 + radius);
            return;
        }
        ASSERT_EQ(result.action, Action::progressing);
    }
    FAIL() << "Expected a completed or safely aborted traversal";
}

TEST(CharacterLocomotion, VaultRevalidatesWallRevisionAndIndependentCeilingCell) {
    for (auto kind : {Mutation::reload, Mutation::replaceWall, Mutation::addBeam}) {
        SCOPED_TRACE(int(kind));
        for (int i = 0; i < 100; ++i) {
            SCOPED_TRACE(i);
            ASSERT_NO_FATAL_FAILURE(changeDuringTraversal(kind, i));
        }
    }
}

TEST(CharacterLocomotion, UnrepresentableClimbIncrementAbortsAtLastSafePosition) {
    const D anchor(1.e7);
    Course course{{anchor}, {}};
    course.obstacle(1.2, 2.);
    StaticTable table(Grid{anchor - D(8), 16, {1, 1, 1}}, 1);
    publish(table, 1, {course.mount()});
    LocomotionConfig cfg;
    cfg.climbSpeed = 1.e-9f;
    CharacterLocomotion mover({anchor + D(-.5, 0, 0)}, cfg);
    const auto view = table.view();
    ASSERT_EQ(mover.step(view, gravity, {}, {}).to, State::Grounded);
    ASSERT_EQ(mover.step(view, gravity, {}, {.climb = true}).action, Action::started);
    const auto last = mover.controller().current().foot;
    const auto result = mover.step(view, gravity, {}, {});
    EXPECT_EQ(result.action, Action::aborted);
    EXPECT_EQ(result.rejection, ClimbRejection::noProgress);
    EXPECT_EQ(last, mover.controller().current().foot);
    EXPECT_EQ(result.to, State::Grounded);
}
} // namespace
