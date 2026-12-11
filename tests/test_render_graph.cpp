#include "engine/renderer/render_graph.hpp"
#include <gtest/gtest.h>

namespace {
using namespace omg;
TEST(RenderGraph, ShadowProducerRunsBeforeOpaqueReader) {
    auto graph = makeSceneGraph(false);
    ASSERT_EQ(graph.executionOrder().size(), 2u);
    EXPECT_EQ(graph.executionOrder()[0], PassId::Shadow);
    EXPECT_EQ(graph.executionOrder()[1], PassId::Opaque);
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
} // namespace
