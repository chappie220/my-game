#include "engine/renderer/frame.hpp"
#include <gtest/gtest.h>

namespace {
using namespace omg;
TEST(RenderGraph, ShadowProducerRunsBeforeOpaqueReader) {
    auto graph = makeSceneGraph(false);
    ASSERT_EQ(graph.executionOrder().size(), 3u);
    EXPECT_EQ(graph.executionOrder()[0], PassId::Shadow);
    EXPECT_EQ(graph.executionOrder()[1], PassId::Opaque);
    EXPECT_EQ(graph.executionOrder()[2], PassId::Tone);
}
TEST(RenderGraph, RejectsMissingCyclicAndDuplicateWrites) {
    const std::array missing{PassDescription{PassId::Opaque, ShadowMap, Color}};
    const std::array cycle{PassDescription{PassId::Opaque, ShadowMap, Color},
                           PassDescription{PassId::Shadow, Color, ShadowMap}};
    const std::array duplicate{PassDescription{PassId::Opaque, 0, Color},
                               PassDescription{PassId::Triangle, 0, Color}};
    EXPECT_THROW((void)RenderGraph{std::span<const PassDescription>{}}, std::invalid_argument);
    EXPECT_THROW((void)RenderGraph{missing}, std::invalid_argument);
    EXPECT_THROW((void)RenderGraph{cycle}, std::invalid_argument);
    EXPECT_THROW((void)RenderGraph{duplicate}, std::invalid_argument);
}
TEST(RenderGraph, SceneTransitionsFollowProducerAndConsumer) {
    const auto graph = makeSceneGraph(false);
    auto shadow = graph.transitions(PassId::Shadow);
    ASSERT_EQ(shadow.size(), 1u);
    EXPECT_EQ(shadow[0].resource, ShadowMap);
    EXPECT_EQ(shadow[0].before, GraphAccess::Undefined);
    EXPECT_EQ(shadow[0].after, GraphAccess::DepthWrite);
    auto opaque = graph.transitions(PassId::Opaque);
    ASSERT_EQ(opaque.size(), 4u);
    EXPECT_EQ(opaque[0].resource, Depth);
    EXPECT_EQ(opaque[0].after, GraphAccess::DepthWrite);
    EXPECT_EQ(opaque[1].resource, ShadowMap);
    EXPECT_EQ(opaque[1].before, GraphAccess::DepthWrite);
    EXPECT_EQ(opaque[1].after, GraphAccess::Sampled);
    EXPECT_EQ(opaque[2].resource, Hdr);
    EXPECT_EQ(opaque[2].after, GraphAccess::ColorWrite);
    EXPECT_EQ(opaque[3].resource, SkinSpecular);
    EXPECT_EQ(opaque[3].after, GraphAccess::ColorWrite);
    EXPECT_NE(graph.lifetime(Hdr).slot, graph.lifetime(SkinSpecular).slot);
    EXPECT_EQ(graph.lifetime(SkinSpecular).last, 1u);
    auto tone = graph.transitions(PassId::Tone);
    ASSERT_EQ(tone.size(), 2u);
    EXPECT_EQ(tone[0].resource, Color);
    EXPECT_EQ(tone[1].resource, Hdr);
    EXPECT_EQ(tone[1].before, GraphAccess::ColorWrite);
    EXPECT_EQ(tone[1].after, GraphAccess::Sampled);
    EXPECT_EQ(graph.lifetime(Hdr).first, 1u);
    EXPECT_EQ(graph.lifetime(Hdr).last, 2u);
    EXPECT_NE(graph.dot().find("Opaque"), std::string::npos);
    EXPECT_NE(graph.dot().find("r8 -> p3"), std::string::npos);
    auto calibration = makeSceneGraph(true);
    ASSERT_EQ(calibration.executionOrder().size(), 1u);
    EXPECT_EQ(calibration.executionOrder()[0], PassId::Triangle);
    EXPECT_THROW((void)calibration.lifetime(Hdr), std::out_of_range);
}

TEST(RenderGraph, WalkingPostExtendsDepthWithoutChangingPhysicalSlots) {
    Frame frame;
    auto ordinary = frame.graph();
    EXPECT_FALSE(frame.depthPost());
    EXPECT_EQ(ordinary.lifetime(Depth).last, 1u);
    frame.setDepthPost(true);
    const auto &graph = frame.graph();
    ASSERT_TRUE(frame.depthPost());
    ASSERT_EQ(graph.executionOrder().size(), 3u);
    ASSERT_EQ(graph.executionOrder().back(), PassId::Tone);
    EXPECT_EQ(graph.lifetime(Depth).first, 1u);
    EXPECT_EQ(graph.lifetime(Depth).last, 2u);
    for (auto image : sceneResources)
        EXPECT_EQ(graph.lifetime(image.resource).slot, ordinary.lifetime(image.resource).slot);
    const auto tone = graph.transitions(PassId::Tone);
    ASSERT_EQ(tone.size(), 4u);
    EXPECT_EQ(tone[3].resource, SkinSpecular);
    EXPECT_EQ(tone[3].before, GraphAccess::ColorWrite);
    EXPECT_EQ(tone[3].after, GraphAccess::Sampled);
    EXPECT_EQ(graph.lifetime(SkinSpecular).last, 2u);
    EXPECT_EQ(tone[1].resource, Depth);
    EXPECT_EQ(tone[1].before, GraphAccess::DepthWrite);
    EXPECT_EQ(tone[1].after, GraphAccess::Sampled);
    EXPECT_EQ(tone[2].resource, Hdr);
    EXPECT_NE(graph.dot().find("r2 -> p3"), std::string::npos);
    frame.setDepthPost(false);
    EXPECT_EQ(frame.graph().dot(), ordinary.dot());
    frame.setDepthPost(true);
    frame.setTriangle(true);
    EXPECT_TRUE(frame.triangle());
    EXPECT_FALSE(frame.depthPost());
}

TEST(RenderGraph, ForkJoinAndRepeatedSampling) {
    const std::array passes{PassDescription{PassId::Tone, Depth | Hdr, Color},
                            PassDescription{PassId::Triangle, ShadowMap, Depth},
                            PassDescription{PassId::Opaque, ShadowMap, Hdr},
                            PassDescription{PassId::Shadow, 0, ShadowMap}};
    const RenderGraph graph{passes, sceneResources, Color};
    ASSERT_EQ(graph.executionOrder().size(), 4u);
    EXPECT_EQ(graph.executionOrder()[0], PassId::Shadow);
    EXPECT_EQ(graph.executionOrder()[1], PassId::Triangle);
    EXPECT_EQ(graph.executionOrder()[2], PassId::Opaque);
    EXPECT_EQ(graph.executionOrder()[3], PassId::Tone);
    EXPECT_EQ(graph.lifetime(ShadowMap).last, 2u);
    EXPECT_EQ(graph.transitions(PassId::Opaque).size(), 1u);
    EXPECT_EQ(graph.transitions(PassId::Tone).size(), 3u);
}

TEST(RenderGraph, ImportsPruningAndSideEffects) {
    auto resources = sceneResources;
    resources[2].imported = GraphAccess::DepthWrite;
    const std::array passes{
        PassDescription{PassId::Tone, Hdr, Color}, PassDescription{PassId::Triangle, 0, Depth},
        PassDescription{PassId::Opaque, ShadowMap, Hdr}, PassDescription{PassId::Shadow, Hdr, 0, true}};
    const RenderGraph graph{passes, resources, Color};
    EXPECT_EQ(graph.executionOrder().size(), 3u);
    EXPECT_THROW((void)graph.lifetime(Depth), std::out_of_range);
    EXPECT_EQ(graph.transitions(PassId::Opaque).front().before, GraphAccess::DepthWrite);
    EXPECT_EQ(graph.lifetime(Hdr).last, 2u);
    EXPECT_THROW((void)(RenderGraph{passes, resources, ShadowMap}), std::invalid_argument);
    EXPECT_THROW((void)(RenderGraph{passes, resources, 16}), std::invalid_argument);
}

TEST(RenderGraph, ReusesOnlyDisjointCompatibleTransientImagesAndKeepsPriorAccess) {
    constexpr auto other = static_cast<RenderResource>(32);
    const std::array resources{
        ResourceDescription{Hdr, GraphImage::WindowHdr}, ResourceDescription{Depth, GraphImage::WindowHdr},
        ResourceDescription{other, GraphImage::WindowHdr}, ResourceDescription{Color, GraphImage::Display}};
    const std::array passes{
        PassDescription{PassId::Shadow, 0, Hdr}, PassDescription{PassId::Triangle, Hdr, Depth},
        PassDescription{PassId::Opaque, Depth, other}, PassDescription{PassId::Tone, other, Color}};
    const RenderGraph graph{passes, resources, Color};
    EXPECT_NE(graph.lifetime(Hdr).slot, graph.lifetime(Depth).slot);
    EXPECT_EQ(graph.lifetime(Hdr).slot, graph.lifetime(other).slot);
    auto reuse = graph.transitions(PassId::Opaque).back();
    EXPECT_EQ(reuse.resource, other);
    EXPECT_EQ(reuse.before, GraphAccess::Sampled);
    EXPECT_EQ(reuse.after, GraphAccess::ColorWrite);
    const RenderGraph exported{passes, resources, Hdr | Color};
    EXPECT_NE(exported.lifetime(Hdr).slot, exported.lifetime(other).slot);
    auto incompatible = resources;
    incompatible[2].image = GraphImage::WindowDepth;
    const RenderGraph distinct{passes, incompatible, Color};
    EXPECT_NE(distinct.lifetime(Hdr).slot, distinct.lifetime(other).slot);
}

TEST(RenderGraph, RejectsConflictsAndUndeclaredImages) {
    const std::array alias{PassDescription{PassId::Triangle, Color, Color}};
    const std::array missing{PassDescription{PassId::Tone, 0, 32}};
    const std::array duplicate{PassDescription{PassId::Tone, 0, Hdr},
                               PassDescription{PassId::Tone, Hdr, Color}};
    EXPECT_THROW((void)RenderGraph{alias}, std::invalid_argument);
    EXPECT_THROW((void)RenderGraph{missing}, std::invalid_argument);
    EXPECT_THROW((void)RenderGraph{duplicate}, std::invalid_argument);
    auto resources = sceneResources;
    resources[3].imported = GraphAccess::Sampled;
    const std::array overwrite{PassDescription{PassId::Tone, 0, Hdr}};
    EXPECT_THROW((void)(RenderGraph{overwrite, resources}), std::invalid_argument);
}
} // namespace
