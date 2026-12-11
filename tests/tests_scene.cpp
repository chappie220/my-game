#include "engine/scene/scene.hpp"

#include <gtest/gtest.h>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>

namespace omg {
namespace {
TEST(RegistryOwnership, ComponentsFollowEntityAndMutationDuringIterationIsRejected) {
    Registry<std::shared_ptr<int>, int> world, other;
    const auto entity = world.create();
    std::weak_ptr<int> lifetime = world.add<std::shared_ptr<int>>(entity, std::make_shared<int>(5));
    world.add<int>(entity, 3);
    int visits = 0;
    world.each<int, std::shared_ptr<int>>([&](Entity id, int &value, const std::shared_ptr<int> &shared) {
        ++visits;
        EXPECT_EQ(id, entity);
        value += *shared;
        EXPECT_THROW(world.destroy(id), std::logic_error);
        EXPECT_THROW(world.remove<int>(id), std::logic_error);
        EXPECT_THROW(world.add<int>(id), std::logic_error);
        EXPECT_THROW(world.create(), std::logic_error);
        EXPECT_FALSE(other.alive(id));
    });
    EXPECT_EQ(visits, 1);
    EXPECT_EQ(*world.get<int>(entity), 8);
    EXPECT_THROW(world.each<int>([](Entity, int &) { throw std::runtime_error("stop"); }), std::runtime_error);
    EXPECT_TRUE(world.destroy(entity));
    EXPECT_TRUE(lifetime.expired());
    const auto recycled = world.create();
    EXPECT_EQ(recycled.slot, entity.slot);
    EXPECT_NE(recycled.generation, entity.generation);
    EXPECT_FALSE(world.alive(entity));
    EXPECT_TRUE(world.alive(recycled));
    EXPECT_EQ(world.get<int>(entity), nullptr);
}

TEST(SceneHierarchy, PropagatesRetainedLocalEditsReparentingAndOrphaning) {
    Scene scene;
    Scene other;
    const auto a = scene.create({{10, 0, 0}});
    const auto b = scene.create({{0, 2, 0}});
    const auto c = scene.create({{0, 0, 3}});
    const auto d = scene.create({{-10, 0, 0}});
    scene.setParent(b, a);
    scene.setParent(c, b);
    auto &edit = scene.transform(a);
    EXPECT_EQ(glm::vec3(scene.worldMatrix(c)[3]), glm::vec3(10, 2, 3));
    edit.position.x += 1;
    EXPECT_EQ(glm::vec3(scene.worldMatrix(c)[3]), glm::vec3(11, 2, 3));
    EXPECT_THROW(scene.setParent(a, c), std::invalid_argument);
    EXPECT_THROW(scene.setParent(a, other.create()), std::out_of_range);
    EXPECT_THROW(scene.setParent(c, c), std::invalid_argument);
    scene.setParent(b, d);
    EXPECT_EQ(glm::vec3(scene.worldMatrix(c)[3]), glm::vec3(-10, 2, 3));
    EXPECT_TRUE(scene.entities().destroy(d));
    const auto replacement = scene.create({{100, 0, 0}});
    EXPECT_EQ(replacement.slot, d.slot);
    EXPECT_EQ(scene.parent(b), Entity{});
    EXPECT_EQ(glm::vec3(scene.worldMatrix(c)[3]), glm::vec3(0, 2, 3));
    EXPECT_EQ(scene.within({0, 2, 3}, 0), std::vector<Entity>{c});
    scene.setParent(c);
    EXPECT_EQ(glm::vec3(scene.worldMatrix(c)[3]), glm::vec3(0, 0, 3));
}

TEST(SceneCamera, ParentedRotationScaleAndLargeWorldOrigin) {
    Scene scene;
    const glm::dvec3 origin{1e12, 0, 0};
    const auto root = scene.create({origin, glm::angleAxis(glm::radians(90.f), glm::vec3(0, 1, 0)),
                                    glm::vec3(2, 3, 4)});
    const auto camera = scene.createCamera({0, 0, 1}, {0, 0, 0});
    scene.setParent(camera, root);
    const auto world = scene.worldMatrix(camera, origin);
    EXPECT_NEAR(world[3].x, 4, 1e-5);
    EXPECT_NEAR(world[3].z, 0, 1e-5);
    const auto point = scene.cameraView(camera, origin) * glm::vec4(0, 0, 0, 1);
    EXPECT_NEAR(point.z, -4, 1e-5);
    EXPECT_NEAR(point.x, 0, 1e-5);
}

TEST(SceneCamera, BothProjectionModesMapVulkanDepthAndResize) {
    Camera camera;
    for (const auto mode : {Projection::Perspective, Projection::Orthographic}) {
        camera.mode = mode;
        const auto projection = camera.projection(2.f);
        const auto near = projection * glm::vec4(0, 1, -camera.nearPlane, 1);
        const auto far = projection * glm::vec4(0, 1, -camera.farPlane, 1);
        EXPECT_NEAR(near.z / near.w, 0, 1e-6);
        EXPECT_NEAR(far.z / far.w, 1, 1e-6);
        EXPECT_LT(near.y, 0);
        EXPECT_NEAR(camera.projection(1.f)[0][0], projection[0][0] * 2, 1e-6);
    }
    camera.orthographicHeight = 0;
    EXPECT_THROW(camera.projection(1.f), std::invalid_argument);
}

TEST(SceneSwitch, IndependentWorldsAndActiveDestruction) {
    SceneManager manager;
    const auto first = manager.create();
    const auto second = manager.create();
    EXPECT_EQ(manager.activeId(), first);
    const auto entity = manager.active()->create();
    EXPECT_TRUE(manager.activate(second));
    EXPECT_FALSE(manager.active()->entities().alive(entity));
    EXPECT_TRUE(manager.get(first)->entities().alive(entity));
    EXPECT_TRUE(manager.destroy(second));
    EXPECT_EQ(manager.active(), nullptr);
    EXPECT_FALSE(manager.activate(second));
    EXPECT_TRUE(manager.activate(first));
    EXPECT_TRUE(manager.destroy(first));
    EXPECT_FALSE(manager.destroy(first));
}
} // namespace
} // namespace omg

TEST(SceneHierarchy, IntermediateReadPreservesLinksAcrossComponentRemoval) {
    omg::Scene scene;
    auto root = scene.create({{10, 0, 0}});
    auto middle = scene.create({{5, 0, 0}});
    auto leaf = scene.create();
    scene.setParent(middle, root);
    scene.setParent(leaf, middle);
    EXPECT_EQ(scene.worldMatrix(leaf)[3].x, 15);
    scene.entities().remove<omg::Transform>(middle);
    EXPECT_EQ(scene.worldMatrix(leaf)[3].x, 0);
    EXPECT_THROW(scene.setParent(root, leaf), std::invalid_argument);
    scene.entities().add<omg::Transform>(middle, glm::dvec3{3,0,0});
    EXPECT_EQ(scene.worldMatrix(leaf)[3].x, 13);
}
TEST(SceneSwitch, PublishesSwitchWithBothIdentities) {
    omg::SceneManager scenes;
    std::vector<omg::SceneEvent> seen;
    auto token = scenes.events().subscribe(&seen, [&](auto event) { seen.push_back(event); });
    auto one = scenes.create();
    auto two = scenes.create();
    scenes.activate(two);
    scenes.destroy(two);
    scenes.events().dispatch();
    ASSERT_EQ(seen.size(), 3u);
    EXPECT_EQ(seen[0].active, one);
    EXPECT_EQ(seen[1].previous, one);
    EXPECT_EQ(seen[1].active, two);
    EXPECT_EQ(seen[2].active, omg::SceneId{});
}
