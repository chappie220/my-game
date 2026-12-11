#include "engine/renderer/visibility.hpp"
#include <gtest/gtest.h>

TEST(Visibility, UsesVulkanDepthIntervalAndKeepsCrossingBounds) {
    const glm::mat4 vp{1.f};
    EXPECT_TRUE(omg::intersectsFrustum({{-2, -2, -1}, {2, 2, 2}}, vp));
    EXPECT_TRUE(omg::intersectsFrustum({{1, 0, 0}, {2, 1, 1}}, vp));
    EXPECT_FALSE(omg::intersectsFrustum({{-.5f, -.5f, -1}, {.5f, .5f, -.01f}}, vp));
    EXPECT_FALSE(omg::intersectsFrustum({{1.1f, 0, 0}, {2, 1, 1}}, vp));
}
