#include "engine/renderer/visibility.hpp"
#include "engine/renderer/reference_mesh.hpp"
#include "engine/renderer/render_world.hpp"
#include <gtest/gtest.h>

TEST(Visibility, UsesVulkanDepthIntervalAndKeepsCrossingBounds) {
    const glm::mat4 vp{1.f};
    EXPECT_TRUE(omg::intersectsFrustum({{-2, -2, -1}, {2, 2, 2}}, vp));
    EXPECT_TRUE(omg::intersectsFrustum({{1, 0, 0}, {2, 1, 1}}, vp));
    EXPECT_FALSE(omg::intersectsFrustum({{-.5f, -.5f, -1}, {.5f, .5f, -.01f}}, vp));
    EXPECT_FALSE(omg::intersectsFrustum({{1.1f, 0, 0}, {2, 1, 1}}, vp));
}

TEST(Visibility, RetainsOffscreenCastersAndDropsOutOfRangeInstances) {
    omg::Frame frame;
    frame.light.shadowViewProjection = glm::translate(glm::mat4(1), glm::vec3(-2, 0, 0));
    const omg::Geometry cube{std::make_shared<omg::Mesh>(omg::cubeMesh()), {}};
    const omg::Material material;
    auto submit = [&](float x) {
        omg::submitInstance(frame, cube, glm::translate(glm::mat4(1), glm::vec3(x, 0, .5f)), {&material, 1});
    };
    submit(0);
    submit(2);
    submit(7);
    frame.shadows = false;
    submit(2);
    ASSERT_EQ(frame.draws.size(), 2u);
    EXPECT_TRUE(frame.draws[0].visible);
    EXPECT_FALSE(frame.draws[0].castsShadow);
    EXPECT_FALSE(frame.draws[1].visible);
    EXPECT_TRUE(frame.draws[1].castsShadow);
    EXPECT_EQ(frame.visible, 1u);
    EXPECT_EQ(frame.culled, 3u);
}

TEST(Visibility, ValidatesMeshAndSelectsLodAtBoundary) {
    for (auto mesh : {omg::triangleMesh(), omg::planeMesh(), omg::cubeMesh(), omg::sphereMesh()}) {
        EXPECT_EQ(mesh.subsets.front().count, mesh.indices.size());
        mesh.subsets.front().first = std::numeric_limits<unsigned>::max();
        EXPECT_THROW(mesh.finalize(), std::out_of_range);
        mesh.indices[0] = mesh.vertices.size();
        EXPECT_THROW(mesh.finalize(), std::out_of_range);
    }
    const omg::Geometry ball{std::make_shared<omg::Mesh>(omg::sphereMesh()),
                             std::make_shared<omg::Mesh>(omg::sphereMesh(12)), 12};
    EXPECT_EQ(ball.select(11.999f), ball.mesh);
    EXPECT_EQ(ball.select(12), ball.distant);
}

TEST(Visibility, MaterialChangesAreSnapshottedPerSubset) {
    auto mesh = std::make_shared<omg::Mesh>(omg::cubeMesh());
    mesh->subsets = {{0, 6, 0}, {6, 30, 1}};
    mesh->finalize();
    omg::Geometry geometry{mesh, {}};
    omg::Frame frame;
    std::array<omg::Material, 2> materials{};
    materials[1].metallic = 1;
    auto submit = [&] { omg::submitInstance(frame, geometry, glm::mat4(1), materials); };
    submit();
    materials[1].metallic = 0;
    submit();
    ASSERT_EQ(frame.draws.size(), 4u);
    EXPECT_EQ(frame.draws[1].material.metallic, 1);
    EXPECT_EQ(frame.draws[3].material.metallic, 0);
    EXPECT_EQ(frame.draws[3].first, 6u);
    materials[0].roughness = std::numeric_limits<float>::quiet_NaN();
    EXPECT_THROW(submit(), std::invalid_argument);
}
