#include "engine/physics/character_controller.hpp"
#include "engine/physics/interior_motion.hpp"

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
using namespace omg::physics;
using namespace omg::physics::rigid;
using D = glm::dvec3;
using V = glm::vec3;
constexpr auto advanced = CharacterStepStatus::advanced;
constexpr double radius = omg::city::home::bodyRadius;
static_assert(CharacterConfig{}.radius == float(radius));
static_assert(CharacterConfig{}.standingHeight == float(omg::city::home::bodyHeight));
const Gravity gravity(V(0, 0, -9.81f));

struct Mesh {
    std::vector<WorldTriangle> facets;

    void quad(D a, D b, D c, D d) {
        facets.push_back({a, b, c, facets.size() + 1});
        facets.push_back({a, c, d, facets.size() + 1});
    }
    void strip(double x0, double z0, double x1, double z1) {
        quad({x0, -2, z0}, {x1, -2, z1}, {x1, 2, z1}, {x0, 2, z0});
    }
};

void mount(StaticTable &table, const Mesh &mesh, unsigned slot = 0, D origin = {}) {
    PagePair pages(1);
    const auto tick = slot + 1;
    Command cmd = Mount{{slot, 1}, cook({1, tick, 0, 0, slot, 0, 0}, 1, {origin}, mesh.facets)};
    ASSERT_EQ(seal(pages, {tick, tick, {&cmd, 1}}), Publish::accepted);
    ASSERT_EQ(commit(table, pages, tick), Commit::applied);
}

Grid cell(D origin = {}) { return {origin - D(64), 128, {1, 1, 1}}; }

void samePose(const CharacterPose &a, const CharacterPose &b) {
    EXPECT_EQ(a.foot, b.foot);
    EXPECT_EQ(a.up, b.up);
    EXPECT_EQ(a.forward, b.forward);
    EXPECT_EQ(a.stance, b.stance);
}

TEST(CharacterKernel, AcuteWedgesSlideAlongCreaseAndSettleWithoutJitter) {
    for (double opening : {30., 60., 90.}) {
        SCOPED_TRACE(opening);
        const double angle = glm::radians(opening * .5);
        const double s = std::sin(angle), c = std::cos(angle);
        Mesh mesh;
        mesh.strip(-2, 0, 10, 0);
        for (double sign : {-1., 1.}) {
            D edge = D(c, sign * s, 0) * 9., height(0, 0, 12);
            mesh.quad({}, edge, edge + height, height);
        }
        StaticTable table(cell(), 1);
        mount(table, mesh);
        const auto view = table.view();
        CharacterController player({{3, .12, 8}});
        D settled{};
        for (int i = 0; i != 1000; ++i) {
            ASSERT_EQ(player.step(view, gravity, {{-4, .3f, 0}}).status, advanced) << i;
            const auto p = player.current().foot;
            ASSERT_GE(s * p.x - c * std::abs(p.y), radius - 1.e-5) << i;
            ASSERT_GE(p.z, -1.e-5);
            if (i == 60) {
                EXPECT_NEAR(s * p.x, radius, .002);
                EXPECT_NEAR(p.z, 8 - 9.81 * 61 * 62 / 7200, .01);
            }
            if (i == 150)
                settled = p;
            if (i > 150)
                ASSERT_LT(glm::length(p - settled), .0001) << i;
        }
        EXPECT_EQ(player.support(), Support::grounded);
        EXPECT_NEAR(settled.x * s, radius, .002);
        EXPECT_NEAR(settled.y, 0, .002);
        EXPECT_NEAR(settled.z, 0, .002);
        ASSERT_EQ(player.step(view, gravity, {{3, 0, 0}}).status, advanced);
        EXPECT_GT(player.current().foot.x - settled.x, .049);
    }
}

TEST(CharacterKernel, ThinWallStopsFastCapsuleAndPreservesTangentialMotion) {
    Mesh mesh;
    mesh.strip(0, -1, 0, 3);
    StaticTable table(cell(), 1);
    mount(table, mesh);
    CharacterController player({{-1, 0, 0}});
    ASSERT_EQ(player.step(table.view(), gravity, {{180, 12, 0}}).status, advanced);
    EXPECT_NEAR(player.current().foot.x, -radius, .002);
    EXPECT_LE(player.current().foot.x, -radius + 1.e-5);
    EXPECT_NEAR(player.current().foot.y, .2, .002);
}

TEST(CharacterKernel, DenseSharedEdgesAndChunkSeamsDoNotDeflectOrTrip) {
    StaticTable table(Grid{{-16, -4, -4}, 8, {4, 1, 1}}, 4);
    for (unsigned slot = 0; slot != 4; ++slot) {
        Mesh mesh;
        for (int i = 0; i != 64; ++i) {
            for (int j = -8; j != 8; ++j) {
                D p(-16. + slot * 8 + i * .125, j * .125, 0);
                mesh.quad(p, p + D(.125, 0, 0), p + D(.125, .125, 0), p + D(0, .125, 0));
            }
        }
        mount(table, mesh, slot);
    }
    const auto view = table.view();
    CharacterController player({{-15, .031, 0}});
    double error = 0;
    for (int i = 1; i <= 1000; ++i) {
        ASSERT_EQ(player.step(view, gravity, {{1.8f, 0, 0}}).status, advanced);
        ASSERT_EQ(player.support(), Support::grounded) << i;
        const auto p = player.current().foot;
        ASSERT_NEAR(p.x, -15 + i * .03, .0001) << i;
        ASSERT_NEAR(p.z, 0, .002);
        error = std::max(error, std::abs(p.y - .031));
    }
    EXPECT_LT(error, .0001);
    RecordProperty("max_lateral_um", std::to_string(error * 1.e6));
}

TEST(CharacterKernel, AscendAndDescendTwentyTightStairsWithContinuousSupport) {
    Mesh mesh;
    mesh.strip(-2, 0, 0, 0);
    for (int i = 0; i != 20; ++i) {
        mesh.strip(i * .28, i * .18, i * .28, (i + 1) * .18);
        mesh.strip(i * .28, (i + 1) * .18, (i + 1) * .28, (i + 1) * .18);
    }
    mesh.strip(5.6, 3.6, 10, 3.6);
    StaticTable table(cell(), 1);
    mount(table, mesh);
    const auto view = table.view();
    CharacterController player({{-.6, 0, 0}});
    for (int sign : {1, -1}) {
        SCOPED_TRACE(sign);
        for (int i = 0; i != 340; ++i) {
            const auto last = player.current().foot;
            ASSERT_EQ(player.step(view, gravity, {{sign * 1.2f, 0, 0}}).status, advanced) << i;
            const auto p = player.current().foot;
            SCOPED_TRACE(testing::Message() << i << " x=" << p.x << " z=" << p.z);
            ASSERT_EQ(player.support(), Support::grounded);
            ASSERT_GT(sign * (p.x - last.x), 1.e-5);
            ASSERT_GE(sign * (p.z - last.z), -.002);
            ASSERT_LE(sign * (p.z - last.z), .182);
            // Analytic centre height over the rounded contact arc of each stair nosing.
            double minimum = 0;
            for (int n = 0; n != 20; ++n) {
                const double d = std::max(0., n * .28 - p.x);
                if (d < radius)
                    minimum = std::max(minimum, (n + 1) * .18 - radius + std::sqrt(radius * radius - d * d));
            }
            ASSERT_GE(p.z, minimum - .0001);
            ASSERT_LE(p.z, minimum + .008);
        }
        EXPECT_NEAR(player.current().foot.z, sign == 1 ? 3.6 : 0, .002);
    }
}

TEST(CharacterKernel, OverheightAndLowHeadroomRejectStepUp) {
    for (double h : {.18, .40}) {
        Mesh mesh;
        mesh.strip(-3, 0, 0, 0);
        mesh.strip(0, 0, 0, h);
        mesh.strip(0, h, 3, h);
        if (h < .2)
            mesh.strip(-2, 1.85, 2, 1.85);
        StaticTable table(cell(), 1);
        mount(table, mesh);
        CharacterController player({{-1, 0, 0}});
        for (int i = 0; i != 150; ++i) {
            ASSERT_EQ(player.step(table.view(), gravity, {{2, 0, 0}}).status, advanced);
            ASSERT_LT(player.current().foot.x, -.2);
            ASSERT_LT(player.current().foot.z, .051);
        }
    }
}

TEST(CharacterKernel, StepUsesAvailableHeadroomAndRespectsCustomHeightAtRoundedLips) {
    for (double h : {.06, .18, .28}) {
        SCOPED_TRACE(h);
        Mesh mesh;
        mesh.strip(-3, 0, 0, 0);
        mesh.strip(0, 0, 0, h);
        mesh.strip(0, h, 3, h);
        mesh.strip(-2, h + 1.82, 2, h + 1.82);
        StaticTable table(cell(), 1);
        mount(table, mesh);
        CharacterConfig cfg;
        if (h == .06)
            cfg.stepHeight = .04f;
        CharacterController player({{-.8, 0, 0}}, cfg);
        for (int i = 0; i < 80; ++i) {
            ASSERT_EQ(player.step(table.view(), gravity, {{1.2f, 0, 0}}).status, advanced) << i;
            ASSERT_EQ(player.support(), Support::grounded) << i;
        }
        if (h <= cfg.stepHeight) {
            EXPECT_GT(player.current().foot.x, .4);
            EXPECT_NEAR(player.current().foot.z, h, .002);
        } else {
            EXPECT_LT(player.current().foot.x, -.1);
            EXPECT_NEAR(player.current().foot.z, 0, .002);
        }
    }
}

TEST(CharacterKernel, SlopeLimitRejectsDiagonalAndMicroStepClimbing) {
    for (double angle : {44., 45., 46., 60.}) {
        SCOPED_TRACE(angle);
        const double slope = std::tan(glm::radians(angle));
        const double z = (radius + .001) / std::cos(glm::radians(angle)) - radius;
        Mesh mesh;
        mesh.strip(-10, -10 * slope, 10, 10 * slope);
        StaticTable table(cell(), 1);
        mount(table, mesh);
        const auto view = table.view();
        for (int hz : {60, 600}) {
            SCOPED_TRACE(hz);
            CharacterConfig cfg;
            cfg.fixedDelta = 1.f / hz;
            CharacterController player({{0, 0, z}}, cfg);
            for (int i = 0; i != hz; ++i) {
                ASSERT_EQ(player.step(view, gravity, {{2, .5f, 0}}).status, advanced);
                const D p = player.current().foot;
                ASSERT_NEAR(p.z - slope * p.x, z, .003) << i;
                if (angle <= 45) {
                    ASSERT_EQ(player.support(), Support::grounded) << i;
                } else {
                    ASSERT_EQ(player.support(), Support::tooSteep) << i;
                    ASSERT_LE(p.z, z + .0001);
                }
            }
            if (angle <= 45)
                EXPECT_GT(player.current().foot.x, .9);
            else
                EXPECT_LT(player.current().foot.x, -.001);
        }
    }
}

TEST(CharacterKernel, CrouchedTunnelBlocksExpansionUntilClear) {
    Mesh mesh;
    mesh.strip(-2, 0, 5, 0);
    mesh.strip(0, 1.4, 2, 1.4);
    StaticTable table(cell(), 1);
    mount(table, mesh);
    const auto view = table.view();
    CharacterController player({{-1, 0, 0}});
    for (int i = 0; i != 80; ++i) {
        const auto r = player.step(view, gravity, {{3, 0, 0}, i < 30 ? Stance::crouching : Stance::standing});
        ASSERT_EQ(r.status, advanced);
        const auto p = player.current();
        ASSERT_NEAR(p.foot.x, -1 + (i + 1) * .05, .0001);
        if (i >= 30 && p.foot.x <= 2.25) {
            ASSERT_EQ(r.stanceChange, StanceChange::blockedByCeiling);
            ASSERT_EQ(p.stance, Stance::crouching);
            ASSERT_LT(p.foot.z + CharacterConfig{}.crouchingHeight, 1.40);
        }
        if (player.previous().foot.x > 2.27)
            ASSERT_EQ(p.stance, Stance::standing);
    }
}

TEST(CharacterKernel, RadialGravityAcrossLatitudesMatchesTranslatedSphericalStrip) {
    constexpr double earth = 6371000;
    const D shift(1.e7, -1.e7, 1.e7);
    double worst = 0;
    for (double lat : {0., 45., 89.99}) {
        SCOPED_TRACE(lat);
        const D up(std::cos(glm::radians(lat)), 0, std::sin(glm::radians(lat)));
        const D east(0, 1, 0), north = glm::cross(up, east);
        StaticTable local(cell(), 1), remote(cell(shift), 1);
        auto strip = [&](StaticTable &table, D offset) {
            Mesh mesh;
            auto point = [&](double x, double y) {
                return offset + east * x + north * y + up * (std::sqrt(earth * earth - x * x - y * y) - earth);
            };
            for (int i = -2; i < 32; ++i)
                mesh.quad(point(i, -1), point(i + 1, -1), point(i + 1, 1), point(i, 1));
            mount(table, mesh, 0, offset);
        };
        strip(local, {});
        strip(remote, shift);
        CharacterController a({{}, V(up), V(east)}), b({shift, V(up), V(east)});
        const Gravity gl(-up * earth, 9.81f), gr(shift - up * earth, 9.81f);
        const auto vl = local.view(), vr = remote.view();
        for (int i = 0; i < 1000; ++i) {
            ASSERT_EQ(a.step(vl, gl, {{0, 1.8f, 0}}).status, advanced);
            ASSERT_EQ(b.step(vr, gr, {{0, 1.8f, 0}}).status, advanced);
            ASSERT_EQ(a.support(), Support::grounded);
            ASSERT_EQ(b.support(), Support::grounded);
            const auto pose = b.current();
            const D relative = pose.foot - shift;
            ASSERT_LT(glm::length(D(pose.up) - glm::normalize(relative + up * earth)), 2.e-7);
            ASSERT_NEAR(glm::dot(pose.forward, pose.up), 0, 1.e-6);
            worst = std::max(worst, glm::length(relative - a.current().foot));
            ASSERT_LT(worst, .0001) << i;
        }
        EXPECT_NEAR(a.current().foot.y, 30, .0001);
        ASSERT_EQ(b.step(vr, gr, {{0, 1.8f, 0}, Stance::standing, 3}).status, advanced);
        EXPECT_EQ(b.support(), Support::airborne);
        EXPECT_GT(glm::dot(b.current().foot - b.previous().foot, D(b.current().up)), .04);
    }
    RecordProperty("max_translation_error_um", std::to_string(worst * 1.e6));
}

TEST(CharacterKernel, MissingDestinationFreezesEverySampleAndResumesNextTick) {
    StaticTable table(Grid{{-8, -4, -4}, 8, {2, 1, 1}}, 2);
    Mesh left, right;
    left.strip(-8, 0, 0, 0);
    right.strip(0, 0, 8, 0);
    mount(table, left);
    CharacterController player({{-1.01, 0, 0}});
    const CharacterInput run{{6, 0, 0}, Stance::standing, 0, .01f};
    for (int i = 0; i < 7; ++i)
        ASSERT_EQ(player.step(table.view(), gravity, run).status, advanced);
    const auto pose = player.current();
    const auto velocity = player.velocity();
    ASSERT_EQ(player.support(), Support::grounded);
    ASSERT_NE(player.previous().foot, pose.foot);
    for (int i = 0; i < 600; ++i) {
        ASSERT_EQ(player.step(table.view(), gravity, run).status, CharacterStepStatus::waitingForCoverage);
        samePose(player.previous(), pose);
        samePose(player.current(), pose);
        ASSERT_EQ(player.velocity(), velocity);
        ASSERT_EQ(player.support(), Support::grounded);
        for (double alpha : {0., .25, .5, 1.})
            samePose(player.sample(alpha), pose);
    }
    mount(table, right, 1);
    ASSERT_EQ(player.step(table.view(), gravity, run).status, advanced);
    samePose(player.previous(), pose);
    EXPECT_NEAR(player.current().foot.x - pose.foot.x, .1, 1.e-6);
    EXPECT_NEAR(player.current().foot.z - pose.foot.z, 0, 1.e-5);
    EXPECT_NEAR(player.velocity().z, 0, .001);
    const auto mid = player.sample(.5);
    EXPECT_NEAR(mid.foot.x - pose.foot.x, .05, 1.e-6);
    EXPECT_NEAR(mid.forward.y, std::sin(.075), 1.e-5);
}

TEST(CharacterKernel, MissingHeadroomFreezesWholeStanceTransaction) {
    StaticTable table(Grid{{-4, -4, -6.5}, 8, {1, 1, 2}}, 2);
    Mesh mesh;
    mesh.strip(-3, 0, 3, 0);
    mount(table, mesh);
    CharacterPose pose;
    pose.stance = Stance::crouching;
    CharacterController player(pose);
    ASSERT_EQ(player.step(table.view(), gravity, {{1, 0, 0}, Stance::crouching}).status, advanced);
    const auto before = player.current();
    ASSERT_EQ(player.step(table.view(), gravity, {{2, 0, 0}}).status, CharacterStepStatus::waitingForCoverage);
    samePose(player.previous(), before);
    samePose(player.current(), before);
}

TEST(CharacterKernel, MissingLiftOrDownProbeRollsBackAnOtherwiseReadyMove) {
    for (bool lift : {true, false}) {
        SCOPED_TRACE(lift);
        const double boundary = lift ? 1.95 : -.12;
        StaticTable table(Grid{{-4, -4, boundary - 8}, 8, {1, 1, 2}}, 2);
        Mesh mesh;
        mesh.strip(-3, 0, 0, 0);
        if (lift) {
            mesh.strip(0, 0, 0, .18);
            mesh.strip(0, .18, 3, .18);
        }
        mount(table, mesh, lift ? 0 : 1);
        CharacterPose pose{{-.27, 0, 0}};
        CharacterController player(pose);
        const auto r = player.step(table.view(), gravity, {{3, 0, 0}, Stance::standing, 0, .2f});
        ASSERT_EQ(r.status, CharacterStepStatus::waitingForCoverage);
        samePose(player.current(), pose);
        samePose(player.previous(), pose);
        EXPECT_EQ(player.velocity(), V(0));
        EXPECT_EQ(player.support(), Support::airborne);
    }
}

TEST(CharacterKernel, RecoveryAndTrappedRollbackAreDistinct) {
    Mesh mesh;
    mesh.strip(-3, 0, 3, 0);
    mesh.strip(1, 1.74, 3, 1.74);
    StaticTable table(cell(), 1);
    mount(table, mesh);
    CharacterController player({{0, 0, -.01}});
    ASSERT_EQ(player.step(table.view(), gravity, {}).status, advanced);
    EXPECT_NEAR(player.current().foot.z, 0, .002);
    EXPECT_GE(player.current().foot.z, -1.e-6);
    CharacterPose stuck{{2, 0, -.03}};
    CharacterController trapped(stuck);
    EXPECT_EQ(trapped.step(table.view(), gravity, {}).status, CharacterStepStatus::trapped);
    samePose(trapped.current(), stuck);
    samePose(trapped.previous(), stuck);
}

TEST(CharacterKernel, JumpDetachesUntilLanding) {
    Mesh mesh;
    mesh.strip(-2, 0, 2, 0);
    StaticTable table(cell(), 1);
    mount(table, mesh);
    CharacterController player({});
    ASSERT_EQ(player.step(table.view(), gravity, {}).status, advanced);
    ASSERT_EQ(player.step(table.view(), gravity, {{}, Stance::standing, 3}).status, advanced);
    ASSERT_EQ(player.support(), Support::airborne);
    ASSERT_GT(player.current().foot.z, .04);
    for (int i = 0; i < 60; ++i)
        ASSERT_EQ(player.step(table.view(), gravity, {}).status, advanced);
    EXPECT_EQ(player.support(), Support::grounded);
    EXPECT_NEAR(player.current().foot.z, 0, .002);
}

TEST(CharacterKernel, JumpOntoThinVerticalCrestKeepsFinitePoseAndVelocity) {
    Mesh mesh;
    mesh.strip(-3, 0, 3, 0);
    mesh.strip(0, 0, 0, .5);
    StaticTable table(cell(), 1);
    mount(table, mesh);
    CharacterController player({{-.6, 0, 0}});
    const auto view = table.view();
    for (int tick = 0; tick < 90; ++tick) {
        const float vx = tick >= 18 && tick < 30 ? 3.f : 0.f;
        ASSERT_EQ(player.step(view, gravity, {{vx, 0, 0}, Stance::standing, tick == 0 ? 5.f : 0.f}).status,
                  advanced);
        const D p = player.current().foot;
        ASSERT_TRUE(std::isfinite(glm::length(p)));
        ASSERT_TRUE(std::isfinite(glm::length(player.velocity())));
        ASSERT_GE(std::hypot(p.x, std::max(0., p.z + radius - .5)), radius - 1.e-5);
    }
    EXPECT_EQ(player.support(), Support::grounded);
    EXPECT_NEAR(player.current().foot.z, .5, .002);
}

TEST(CharacterKernel, DescendingGlanceUnderSlantedOverhangRetainsFallSpeed) {
    Mesh mesh;
    mesh.strip(-2, 6, 2, 2);
    StaticTable table(cell(), 1);
    mount(table, mesh);
    CharacterController player({{-.5, 0, 2}});
    const auto view = table.view();
    for (int i = 0; i < 10; ++i)
        ASSERT_EQ(player.step(view, gravity, {}).status, advanced);
    bool deflected = false;
    for (int i = 0; i < 8; ++i) {
        const auto before = player.velocity();
        ASSERT_EQ(player.step(view, gravity, {{12, 0, 0}}).status, advanced);
        ASSERT_EQ(player.support(), Support::airborne);
        EXPECT_LT(player.velocity().z, before.z);
        deflected |= player.velocity().x < 11;
    }
    EXPECT_TRUE(deflected);
}

TEST(CharacterKernel, InvalidInputsAreNotSimulationOutcomes) {
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    CharacterConfig cfg;
    cfg.fixedDelta = nan;
    EXPECT_THROW(CharacterController({}, cfg), std::invalid_argument);
    cfg = {};
    cfg.radius = .8f;
    EXPECT_THROW(CharacterController({}, cfg), std::invalid_argument);
    cfg = {};
    cfg.maxSlopeDegrees = 90;
    EXPECT_THROW(CharacterController({}, cfg), std::invalid_argument);
    EXPECT_THROW(CharacterController({{}, {0, nan, 1}}), std::invalid_argument);
    StaticTable empty(cell(), 1);
    CharacterController player({});
    EXPECT_THROW({ [[maybe_unused]] auto r = player.step(empty.view(), gravity, {{nan, 0, 0}}); },
                 std::invalid_argument);
    EXPECT_THROW({ [[maybe_unused]] auto r = player.step(empty.view(), gravity, {{}, Stance(77)}); },
                 std::invalid_argument);
    EXPECT_THROW(player.sample(1.1), std::invalid_argument);
}
} // namespace
