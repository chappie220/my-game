#include "engine/physics/rigid_geometry.hpp"
#include <cmath>
#include <glm/gtc/quaternion.hpp>
#include <gtest/gtest.h>
#include <numbers>
#include <random>
#include <set>

namespace {
using namespace omg::physics::rigid;
using V = glm::vec3;
constexpr glm::mat3 identity(1.f);
constexpr glm::vec3 up{0, 0, 1};
constexpr Box unit{{.5f, .5f, .5f}};
ConvexHull cube(V offset = V(0)) {
    std::vector<V> vertices;
    for (int i = 0; i < 8; ++i)
        vertices.push_back(offset + V(i & 1 ? .5f : -.5f, i & 2 ? .5f : -.5f, i & 4 ? .5f : -.5f));
    return {vertices, {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}}};
}

TEST(PhysicsRigid, IntegratedHullAndPrimitiveInertia) {
    const auto hull = massProperties(cube({20, -35, 14}));
    const auto box = massProperties(unit);
    EXPECT_EQ(hull.center, V(20, -35, 14));
    EXPECT_EQ(hull.mass, 1.f);
    for (int i = 0; i < 3; ++i) {
        EXPECT_NEAR(hull.inertia[i][i], 1.f / 6, 1.e-6);
        EXPECT_NEAR(glm::length(hull.inertia[i] - box.inertia[i]), 0, 1.e-6);
    }
    const auto tetra = massProperties(
        ConvexHull({V(0), {1, 0, 0}, {0, 1, 0}, up}, {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 3}}));
    EXPECT_NEAR(tetra.mass, 1. / 6, 1.e-7);
    EXPECT_EQ(tetra.center, V(.25f));
    EXPECT_NEAR(tetra.inertia[0][0], 1. / 80, 1.e-7);
    EXPECT_NEAR(tetra.inertia[1][2], 1. / 480, 1.e-7);
    constexpr double pi = std::numbers::pi;
    const auto sphere = massProperties(Ball{1});
    EXPECT_NEAR(sphere.mass, 4 * pi / 3, 1.e-6);
    EXPECT_NEAR(sphere.inertia[0][0], 8 * pi / 15, 1.e-6);
    const auto capsule = massProperties(Capsule{1, 1});
    EXPECT_NEAR(capsule.mass, 10 * pi / 3, 1.e-6);
    EXPECT_NEAR(capsule.inertia[2][2], pi + 8 * pi / 15, 1.e-6);
    EXPECT_NEAR(capsule.inertia[0][0], 2 * pi * 7 / 12 + 4 * pi * 2.15 / 3, 1.e-6);
}

TEST(PhysicsRigid, GeometryBoundaryRejectsDegenerateInputs) {
    EXPECT_THROW(massProperties(Box{{.5f, 0, .5f}}), std::invalid_argument);
    EXPECT_THROW(massProperties(Capsule{1, -2}), std::invalid_argument);
    EXPECT_THROW(massProperties(Ball{-1}), std::invalid_argument);
    std::vector<V> tetra{V(0), {1, 0, 0}, {0, 1, 0}, up};
    EXPECT_THROW(ConvexHull(tetra, {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 7}}), std::invalid_argument);
    EXPECT_THROW(ConvexHull(tetra, {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {0, 2, 3}}), std::invalid_argument);
    tetra.back() = V(.2f, .2f, 0);
    EXPECT_THROW(ConvexHull(tetra, {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 3}}), std::invalid_argument);
}

TEST(PhysicsRigid, BallInsideAcuteTetrahedronHasExitContact) {
    const ConvexHull wedge({V(0), {3, 0, 0}, {.4f, .25f, 0}, {.1f, .1f, 2}},
                           {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 3}});
    for (V p : {V(.47f, .075f, .45f), V(.1f, .05f, 1.f), V(.1f, .1f, 2.f)}) {
        const auto hit = collide(wedge, {}, identity, Ball{.3f}, p, identity, 0);
        ASSERT_TRUE(hit);
        EXPECT_NEAR(glm::length(hit->normal), 1, 1.e-5);
        EXPECT_LT(glm::dot(hit->points[0].b - hit->points[0].a, hit->normal), -.29f);
    }
}

TEST(PhysicsRigid, RoundedFaceAndCornerContacts) {
    const auto horizontal = glm::mat3_cast(glm::angleAxis(std::numbers::pi_v<float> / 2, V(0, 1, 0)));
    const Capsule capsule{.1f, .35f};
    const auto extent = bounds(capsule, horizontal);
    EXPECT_NEAR(extent.hi.x, .45, 1.e-6);
    EXPECT_NEAR(extent.lo.z, -.1, 1.e-6);
    const auto face = collide(unit, V(0), identity, capsule, .599f * up, horizontal, 0);
    ASSERT_TRUE(face);
    ASSERT_EQ(face->count, 2u);
    EXPECT_EQ(face->normal, up);
    EXPECT_NE(face->points[0].feature, face->points[1].feature);
    EXPECT_NEAR(face->points[0].a.z, .5, 1.e-6);
    EXPECT_NEAR(face->points[0].b.z, .499, 1.e-6);
    const auto corner = collide(Ball{.2f}, V(.6f), identity, unit, V(0), identity, 0);
    ASSERT_TRUE(corner);
    EXPECT_NEAR(glm::length(corner->normal + glm::normalize(V(1))), 0, 1.e-6);
    EXPECT_EQ(corner->points[0].b, V(.5f));
    EXPECT_FALSE(collide(Ball{.2f}, V(.63f), identity, unit, V(0), identity, 0));
    const auto embedded = collide(unit, V(0), identity, Ball{.1f}, .4f * up, identity, 0);
    ASSERT_TRUE(embedded);
    EXPECT_NEAR(embedded->points[0].b.z - embedded->points[0].a.z, -.2, 1.e-6);
}

TEST(PhysicsRigid, ClippedOctagonKeepsMaximumAreaAndFeatureIdentity) {
    const auto rotation = glm::mat3_cast(glm::angleAxis(std::numbers::pi_v<float> / 4, up));
    const Shape hull = cube();
    const auto result = collide(unit, V(0), identity, hull, .999f * up, rotation, 0);
    ASSERT_TRUE(result);
    ASSERT_EQ(result->count, 4u);
    std::set<std::uint64_t> features;
    float area = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const auto &p = result->points[i];
        EXPECT_NEAR(glm::dot(p.b - p.a, result->normal), -.001, 1.e-6);
        area += .5f * glm::cross(p.a, result->points[(i + 1) % 4].a).z;
        features.insert(p.feature);
    }
    EXPECT_EQ(features.size(), 4u);
    EXPECT_NEAR(std::abs(area), 2 - std::sqrt(2.), 1.e-6);
    const auto shifted = collide(unit, V(0), identity, hull, .998f * up, rotation, 0);
    ASSERT_TRUE(shifted);
    ASSERT_EQ(shifted->count, 4u);
    for (unsigned i = 0; i < 4; ++i)
        EXPECT_EQ(shifted->points[i].feature, result->points[i].feature);
}

TEST(PhysicsRigid, EveryConvexPairHandlesOverlapGapAndReversal) {
    const std::array<Shape, 4> shapes{Ball{.5f}, unit, Capsule{.25f, .25f}, cube()};
    for (const auto &a : shapes)
        for (const auto &b : shapes) {
            const auto result = collide(a, V(0), identity, b, .99f * up, identity, 0);
            const auto reverse = collide(b, .99f * up, identity, a, V(0), identity, 0);
            ASSERT_TRUE(result);
            ASSERT_TRUE(reverse);
            EXPECT_EQ(result->normal, up);
            EXPECT_EQ(reverse->normal, -up);
            EXPECT_NEAR(glm::dot(result->points[0].b - result->points[0].a, up), -.01, 1.e-6);
            EXPECT_FALSE(collide(a, V(0), identity, b, 1.01f * up, identity, 0));
            EXPECT_TRUE(collide(a, V(0), identity, b, 1.01f * up, identity, .02f));
        }
}

TEST(PhysicsRigid, CapsuleBoxAgainstSegmentDistance) {
    std::mt19937 rng(74821);
    std::uniform_real_distribution<float> real(-1.f, 1.f);
    const Capsule capsule{.2f, .4f};
    for (unsigned k = 0; k < 5000; ++k) {
        const V origin = V(real(rng), real(rng), real(rng)) * 100.f;
        const V p = origin + V(real(rng), real(rng), real(rng));
        const auto box = glm::mat3_cast(glm::quat(V(real(rng), real(rng), real(rng))));
        const auto rotation = glm::mat3_cast(glm::quat(V(real(rng), real(rng), real(rng))));
        const auto result = collide(unit, origin, box, capsule, p, rotation, 0);
        // Independent convex minimization of distance to the closed box.
        auto distance = [&](float t) {
            const V q = glm::transpose(box) * ((p - origin) + t * rotation[2]);
            return glm::length(q - glm::clamp(q, -unit.half, unit.half));
        };
        float lo = -capsule.halfLength, hi = capsule.halfLength;
        for (int i = 0; i < 40; ++i) {
            const float a = (2 * lo + hi) / 3, b = (lo + 2 * hi) / 3;
            if (distance(a) < distance(b))
                hi = b;
            else
                lo = a;
        }
        const float d = distance((lo + hi) / 2);
        if (std::abs(d - capsule.radius) > 1.e-5f)
            ASSERT_EQ(result.has_value(), d <= capsule.radius) << "sample " << k;
        if (result && d > .0001f) {
            float deepest = 0;
            for (unsigned i = 0; i < result->count; ++i) {
                const auto &pt = result->points[i];
                deepest = std::min(deepest, glm::dot(pt.b - pt.a, result->normal));
            }
            ASSERT_NEAR(deepest, d - capsule.radius, .0001f)
                << "sample " << k << " core " << p.x << " " << p.y << " " << p.z << " axis " << rotation[2].x
                << " " << rotation[2].y << " " << rotation[2].z;
        }
    }
}
} // namespace
