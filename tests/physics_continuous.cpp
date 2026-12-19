#include "engine/physics/continuous.hpp"
#include <cmath>
#include <glm/gtc/quaternion.hpp>
#include <gtest/gtest.h>
#include <numbers>

namespace {
using namespace omg::physics::rigid;
using V = glm::vec3;
constexpr glm::mat3 id(1.f);
constexpr V up{0, 0, 1};
constexpr Facet lower{{-2, -2, 0}, {2, -2, 0}, {2, 2, 0}};
constexpr Facet upper{{-2, -2, 0}, {2, 2, 0}, {-2, 2, 0}};

TEST(PhysicsStreaming, BoxFacetOnSharedDiagonalKeepsAllCorners) {
    const Shape cube = Box{V(.5f)};
    unsigned bits = 0;
    for (const auto &f : {lower, upper}) {
        for (const float sign : {-1.f, 1.f}) {
            const auto p = collideFacet(cube, sign * .4999f * up, id, f, .0005f);
            ASSERT_TRUE(p);
            EXPECT_EQ(p->normal, -sign * up);
            EXPECT_EQ(p->count, 3u);
            for (unsigned i = 0; i < p->count; ++i) {
                const auto &[a, b, feature] = p->points[i];
                EXPECT_NEAR(std::abs(a.x), .5f, 1.e-6f);
                EXPECT_NEAR(std::abs(a.y), .5f, 1.e-6f);
                EXPECT_NEAR(b.z, 0.f, 1.e-6f);
                EXPECT_NEAR(glm::dot(b - a, p->normal), -.0001f, 1.e-6f);
                bits |= 1u << ((a.x > 0 ? 1u : 0u) | (a.y > 0 ? 2u : 0u));
            }
        }
    }
    EXPECT_EQ(bits, 15u);
    EXPECT_FALSE(collideFacet(cube, V(3, 3, 0), id, lower, .0005f));
}

TEST(PhysicsStreaming, RoundedContactAndParallelSlide) {
    const Shape ball = Ball{.01f};
    const Shape rod = Capsule{.25f, .5f};
    const auto horizontal = glm::mat3_cast(glm::angleAxis(std::numbers::pi_v<float> / 2, V(0, 1, 0)));
    const MovingShape slide{rod, {0, -1, .25f}, horizontal, {100, 0, 0}, {}};
    const auto p = collideFacet(rod, slide.center, horizontal, lower, .0005f);
    ASSERT_TRUE(p);
    EXPECT_EQ(p->count, 2u);
    EXPECT_FALSE(sweep(slide, lower, 1.f / 60));
    EXPECT_FALSE(sweep(MovingShape{ball, {0, -1, .01f}, id, {0, 0, 100}, {}}, lower, 1.f / 60));
    EXPECT_FALSE(sweep(MovingShape{ball, {0, -1, .009f}, id, {0, 0, -100}, {}}, lower, 1.f / 60));
    EXPECT_TRUE(sweep(MovingShape{ball, {0, -1, .01f}, id, {0, 0, -100}, {}}, lower, 1.f / 60));
    const auto edge = collideFacet(ball, V(0, -2.006f, .007f), id, lower, 0);
    ASSERT_TRUE(edge);
    EXPECT_GT(edge->normal.y, .5f);
    EXPECT_FALSE(collideFacet(ball, V(0, -2.008f, .008f), id, lower, 0));
}

TEST(PhysicsStreaming, SweptBallPlaneEdgeAndThinBox) {
    const Shape ball = Ball{.01f}, wall = Box{{2, 2, .01f}};
    for (float sign : {-1.f, 1.f}) {
        const MovingShape shot{ball, sign * up, id, -sign * 100.f * up, {}};
        auto hit = sweep(shot, lower, 1.f / 60);
        ASSERT_TRUE(hit);
        EXPECT_NEAR(hit->time, .0099f, 1.e-7f);
        EXPECT_NEAR(hit->a.z, 0, 2.e-6f);
        EXPECT_NEAR(hit->b.z, 0, 2.e-6f);
        EXPECT_EQ(hit->normal, -sign * up);
        const MovingShape box{wall, {}, id, {}, {}};
        hit = sweep(shot, box, 1.f / 60);
        ASSERT_TRUE(hit);
        EXPECT_NEAR(hit->time, .0098f, 1.e-7f);
        EXPECT_FALSE(sweep(shot, box, .009f));
        ASSERT_TRUE(sweep(box, shot, 1.f / 60));
        EXPECT_NEAR(sweep(box, shot, 1.f / 60)->time, hit->time, 1.e-7f);
    }
    const MovingShape grazing{ball, {0, -2.006f, 1}, id, -100.f * up, {}};
    const auto edge = sweep(grazing, lower, 1.f / 60);
    ASSERT_TRUE(edge);
    EXPECT_NEAR(edge->time, .00992f, 1.e-7f);
    EXPECT_FALSE(sweep(MovingShape{ball, {0, -2.011f, 1}, id, -100.f * up, {}}, lower, 1.f / 60));
}

TEST(PhysicsStreaming, RelativeVelocityAndRotatingOffset) {
    const Shape ball = Ball{.1f};
    const MovingShape a{ball, {0, 0, 1}, id, -30.f * up, {}}, b{ball, {0, 0, 0}, id, 20.f * up, {}};
    auto hit = sweep(a, b, 1.f / 60);
    ASSERT_TRUE(hit);
    EXPECT_NEAR(hit->time, .8f / 50.f, 1.e-7f);
    const MovingShape arc{ball, {1, -1, .6f}, id, {}, {0, 100, 0}, {1, 0, 0}};
    hit = sweep(arc, lower, 1.f / 60);
    ASSERT_TRUE(hit);
    EXPECT_NEAR(hit->time, std::asin(.5f) / 100.f, 1.e-7f);
    const Shape box = Box{{1, .04f, .04f}};
    hit = sweep(MovingShape{box, {0, -1, .6f}, id, {}, {0, 100, 0}}, lower, 1.f / 60);
    ASSERT_TRUE(hit);
    EXPECT_NEAR(std::sin(100.f * hit->time) + .04f * std::cos(100.f * hit->time), .6f, 4.e-6f);
    EXPECT_NEAR(hit->a.z, 0, 4.e-6f);
}

TEST(PhysicsStreaming, PolyhedralCastsAndCornerMiss) {
    const Shape tetra =
        ConvexHull({V(0), {1, 0, 0}, {0, 1, 0}, up}, {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 3}});
    const MovingShape falling{tetra, {0, -1, 1}, id, -100.f * up, {}};
    const auto hit = sweep(falling, lower, 1.f / 60);
    ASSERT_TRUE(hit);
    EXPECT_NEAR(hit->time, .01f, 1.e-7f);
    const Shape cube = Box{V(.25f)};
    EXPECT_FALSE(sweep(MovingShape{cube, {3, 3, 1}, id, -100.f * up, {}}, lower, 1.f / 60));
    const auto pair = sweep(falling, MovingShape{cube, {.2f, -.8f, 0}, id, {}, {}}, 1.f / 60);
    ASSERT_TRUE(pair);
    EXPECT_NEAR(pair->time, .0075f, 1.e-7f);
}

TEST(PhysicsStreaming, RecedingCapsuleRecontactsThroughRotation) {
    const Shape rod = Capsule{.1f, 1.f}, wall = Box{{.1f, 4, 4}};
    const float pi = std::numbers::pi_v<float>;
    const auto rotation = glm::mat3_cast(glm::angleAxis(pi / 6, V(0, 1, 0)));
    const MovingShape turning{rod, {}, rotation, {}, {0, -30 * pi, 0}};
    const MovingShape box{wall, {.7f, 0, 0}, id, {}, {}};
    const Facet face{{.6f, -4, -4}, {.6f, 4, -4}, {.6f, 0, 4}};
    const MovingShape embedded{wall, {.6999f,0,0}, id, {}, {}};
    const Facet inset{{.5999f,-4,-4},{.5999f,4,-4},{.5999f,0,4}};
    for (auto hit : {sweep(turning,inset,1.f/60),sweep(turning,embedded,1.f/60),
                     sweep(embedded,turning,1.f/60)}) {
        ASSERT_TRUE(hit);
        EXPECT_NEAR(hit->time,(pi/6+std::asin(.4999f))/(30*pi),1.e-7f);
    }
    EXPECT_FALSE(sweep(turning, face, 1.f / 120));
    for (auto hit :
         {sweep(turning, face, 1.f / 60), sweep(turning, box, 1.f / 60), sweep(box, turning, 1.f / 60)}) {
        ASSERT_TRUE(hit);
        EXPECT_NEAR(hit->time, 1.f / 90, 1.e-7f);
        EXPECT_NEAR(hit->a.x, .6f, 2.e-6f);
        EXPECT_NEAR(hit->b.x, .6f, 2.e-6f);
        EXPECT_NEAR(hit->a.z, -std::sqrt(.75f), 2.e-6f);
    }
}
TEST(PhysicsStreaming, ResidualApproachAndTangentSeamDoNotConsumeEvents) {
    const Shape ball = Ball{.01f}, wall = Box{{2, 2, .1f}};
    const MovingShape resting{ball, {0, 0, .01f}, id, {0, 0, -1.e-8f}, {}};
    const MovingShape box{wall, {0, 0, -.1f}, id, {}, {}};
    EXPECT_FALSE(sweep(resting, lower, 1.f / 60));
    EXPECT_FALSE(sweep(resting, box, 1.f / 60));
    EXPECT_FALSE(sweep(box, resting, 1.f / 60));
    const MovingShape slide{ball, {-.5f, 0, .01f}, id, {90, 0, 0}, {}};
    EXPECT_FALSE(sweep(slide, lower, 1.f / 60));
    EXPECT_FALSE(sweep(slide, upper, 1.f / 60));
    const MovingShape incoming{ball, {0, 0, .01f}, id, {0, 0, -.01f}, {}};
    ASSERT_TRUE(sweep(incoming, lower, 1.f / 60));
}
} // namespace
