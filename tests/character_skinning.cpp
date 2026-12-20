#include "engine/rhi/scene_data.hpp"
#include "game/character/model.hpp"

#include <gtest/gtest.h>
#include <iomanip>
#include <iostream>
#include <limits>

namespace {
using namespace omg;
namespace c = omg::character;

// The Planet driver always supplies MotionPose, including standing. The
// legacy preview path without motion recentres the sole after deformation.
TEST(CharacterSkinning, PaletteMatchesEveryVertexAcrossProfilesAndPoses) {
    c::Model model(OMG_TEST_CHARACTER_GLB);
    std::array<c::Pose, 6> poses{};
    for (auto &pose : poses)
        pose.motion.emplace();
    const glm::vec3 x(1, 0, 0), z(0, 0, 1);
    poses[1].gait_phase = .83f;
    poses[1].gait_weight = .92f;
    poses[1].motion->legs[0].hip = glm::angleAxis(-.38f, x);
    poses[1].motion->legs[1].hip = glm::angleAxis(.29f, x);
    poses[2].motion->crouch = 1;
    poses[2].motion->pelvis = -.34f;
    for (auto &leg : poses[2].motion->legs)
        leg = {glm::angleAxis(-.86f, x), glm::angleAxis(1.72f, x), glm::angleAxis(-.86f, x)};
    poses[3].motion->swim = 1;
    poses[3].gait_phase = 1.25f;
    poses[4].motion->climb = 1;
    // Asymmetric hip, knee and rolled ankle rotations from a two-foot IK pose.
    poses[5].motion->pelvis = -.082f;
    poses[5].motion->legs[0] = {glm::angleAxis(-.45f, x), glm::angleAxis(.9f, x),
                                glm::angleAxis(.22f, z) * glm::angleAxis(-.45f, x)};
    poses[5].motion->legs[1] = {glm::angleAxis(-.61f, x), glm::angleAxis(1.22f, x),
                                glm::angleAxis(-.13f, z) * glm::angleAxis(-.61f, x)};

    float maxPosition{}, minNormal = 1, minTangent = 1;
    std::size_t compared{};
    for (const auto &profile : {c::Profile{}, c::randomize(6841)}) {
        const auto bind = model.bind(profile);
        ASSERT_FALSE(bind.empty());
        const auto *storage = model.joints(profile, poses.front()).data();
        for (const auto &pose : poses) {
            SCOPED_TRACE(&pose - poses.data());
            const auto cpu = model.evaluate(profile, pose);
            const auto palette = model.joints(profile, pose);
            ASSERT_EQ(palette.size(), 45u);
            EXPECT_EQ(palette.data(), storage);
            ASSERT_EQ(cpu.size(), bind.size());
            for (std::size_t p = 0; p < bind.size(); ++p) {
                SCOPED_TRACE(bind[p].group);
                ASSERT_EQ(cpu[p].group, bind[p].group);
                const auto &mesh = bind[p].mesh;
                ASSERT_EQ(mesh.jointCount, palette.size());
                ASSERT_EQ(mesh.skin.size(), mesh.vertices.size());
                ASSERT_EQ(cpu[p].mesh.vertices.size(), mesh.vertices.size());
                for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
                    const auto &v = mesh.vertices[i];
                    const auto &[j, w] = mesh.skin[i];
                    const auto skin = w.x * palette[j.x] + w.y * palette[j.y] +
                                      w.z * palette[j.z] + w.w * palette[j.w];
                    const glm::mat3 linear(skin);
                    const glm::vec3 position(skin * glm::vec4(v.position, 1));
                    const auto normal = glm::normalize(glm::transpose(glm::inverse(linear)) * v.normal);
                    const auto tangent = glm::normalize(linear * glm::vec3(v.tangent));
                    const auto &ref = cpu[p].mesh.vertices[i];
                    const float delta = glm::distance(position, ref.position);
                    const float n = glm::dot(normal, ref.normal);
                    const float t = glm::dot(tangent, glm::vec3(ref.tangent));
                    if (!std::isfinite(delta + n + t) ||
                        ref.tangent.w != v.tangent.w * glm::sign(glm::determinant(linear)))
                        FAIL() << "non-finite frame or incorrect handedness at vertex " << i;
                    maxPosition = std::max(maxPosition, delta);
                    minNormal = std::min(minNormal, n);
                    minTangent = std::min(minTangent, t);
                    ++compared;
                }
            }
        }
    }
    std::cout << std::setprecision(9) << "CharacterSkinning vertices=" << compared << " max_position_m=" << maxPosition
              << " min_normal_dot=" << minNormal << " min_tangent_dot=" << minTangent << '\n';
    EXPECT_GT(compared, 0u);
    EXPECT_LT(maxPosition, 1.e-4f);
    EXPECT_GT(minNormal, .9999f);
    EXPECT_GT(minTangent, .9999f);
}

Mesh triangle() {
    Mesh mesh;
    mesh.vertices = {{{0, 0, 0}, {0, 0, 1}}, {{1, 0, 0}, {0, 0, 1}}, {{0, 1, 0}, {0, 0, 1}}};
    mesh.indices = {0, 1, 2};
    mesh.jointCount = 2;
    mesh.skin.assign(3, SkinVertex{{0, 1, 0, 0}, {.75f, .25f, 0, 0}});
    return mesh;
}

TEST(CharacterSkinning, FinalizeRejectsMalformedInfluences) {
    auto mesh = triangle();
    ASSERT_NO_THROW(mesh.finalize());
    mesh.skin.back().joints.w = 2; // Zero-weight lanes are still fetched.
    EXPECT_THROW(mesh.finalize(), std::out_of_range);
    mesh.skin.back().joints.w = 0;
    for (auto weights : {glm::vec4(0), glm::vec4(.3f), glm::vec4(1.1f, -.1f, 0, 0),
                         glm::vec4(std::numeric_limits<float>::quiet_NaN()),
                         glm::vec4(std::numeric_limits<float>::infinity())}) {
        mesh.skin.back().weights = weights;
        EXPECT_THROW(mesh.finalize(), std::invalid_argument);
    }
    mesh.skin.pop_back();
    EXPECT_THROW(mesh.finalize(), std::invalid_argument);
    mesh.skin.clear();
    EXPECT_THROW(mesh.finalize(), std::invalid_argument);
}

TEST(CharacterSkinning, DrawRejectsEmptyTruncatedAndOverflowingPalettes) {
    auto mesh = triangle();
    mesh.finalize();
    Draw draw{};
    draw.model = glm::mat4(1);
    draw.mesh = std::make_shared<Mesh>(mesh);
    EXPECT_THROW(scene_detail::validateSkin(draw, 0), std::invalid_argument);
    draw.jointCount = 2;
    EXPECT_THROW(scene_detail::validateSkin(draw, 0), std::invalid_argument);
    draw.jointOffset = 45;
    EXPECT_THROW(scene_detail::validateSkin(draw, 46), std::invalid_argument);
    EXPECT_NO_THROW(scene_detail::validateSkin(draw, 47));
    EXPECT_EQ(scene_detail::objectData(draw).climate, glm::uvec4(45, 2, 0, 0));
    draw.jointOffset = std::numeric_limits<std::uint32_t>::max();
    EXPECT_THROW(scene_detail::validateSkin(draw, 47), std::invalid_argument);

    mesh.skin.clear();
    mesh.jointCount = 0;
    mesh.finalize();
    draw.mesh = std::make_shared<Mesh>(mesh);
    draw.jointOffset = 0;
    EXPECT_THROW(scene_detail::validateSkin(draw, 2), std::invalid_argument);
    draw.jointCount = 0;
    draw.climate = {11, 22, 33, 44};
    EXPECT_NO_THROW(scene_detail::validateSkin(draw, 0));
    EXPECT_EQ(scene_detail::objectData(draw).climate, draw.climate);
}
} // namespace
