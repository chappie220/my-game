#pragma once

#include "engine/renderer/mesh.hpp"
#include "engine/renderer/render_graph.hpp"
#include "engine/rhi/vulkan/scene_resources.hpp"
#include <map>
#include <optional>
#include <stdexcept>

namespace omg::scene_detail {
enum class Variant { Standard, Cutout, CutoutReverse, CutoutShadow, StrandFringe, Interior, InteriorTransition,
                     Glass, GlassReverse, Overlay, DepthPost };
inline VkPipeline makePipeline(VkDevice device, VkPipelineLayout layout, VkFormat color, PassId pass,
                               bool reverse = false, bool transition = false,
                               Variant variant = Variant::Standard, bool skinned = false) {
    const bool overlay = variant == Variant::Overlay;
    const bool glass = variant == Variant::Glass || variant == Variant::GlassReverse;
    const bool fringe = variant == Variant::StrandFringe;
    const bool tone = pass == PassId::Tone;
    const bool triangle = pass == PassId::Triangle || tone;
    static_assert(sizeof(Vertex) == 68 && offsetof(Vertex, tangent) == 52);
    static_assert(sizeof(glm::mat4) == 64);
    const bool shadow = pass == PassId::Shadow;
    const bool cutoutShadow = variant == Variant::CutoutShadow;
    Shader vertex(device, skinned ? (cutoutShadow ? "shadow_cutout_skin.vert.spv"
                                     : shadow ? "shadow_skin.vert.spv" : "mesh_skin.vert.spv")
                          : cutoutShadow ? "shadow_cutout.vert.spv"
                          : overlay    ? "overlay.vert.spv"
                          : tone       ? "tone.vert.spv"
                          : triangle ? "triangle.vert.spv"
                          : shadow   ? "shadow.vert.spv"
                                     : "mesh.vert.spv");
    std::optional<Shader> fragment;
    if (cutoutShadow)
        fragment.emplace(device, "shadow_cutout.frag.spv");
    else if (fringe || variant == Variant::Cutout || variant == Variant::CutoutReverse)
        fragment.emplace(device, "mesh_cutout.frag.spv");
    else if (overlay)
        fragment.emplace(device, "overlay.frag.spv");
    else if (variant == Variant::DepthPost)
        fragment.emplace(device, "walk_tone.frag.spv");
    else if (variant == Variant::Interior)
        fragment.emplace(device, "home.frag.spv");
    else if (glass || variant == Variant::InteriorTransition)
        fragment.emplace(device, "home_transition.frag.spv");
    else if (transition)
        fragment.emplace(device, shadow ? "coverage.frag.spv" : "transition.frag.spv");
    else if (!shadow)
        fragment.emplace(device, tone ? "tone.frag.spv" : triangle ? "triangle.frag.spv" : "mesh.frag.spv");
    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex.module;
    stages[0].pName = "main";
    // The same cutout module serves opaque cores and translucent tips.
    const VkBool32 enableFringe = VK_TRUE;
    const VkSpecializationMapEntry entry{0, 0, sizeof(enableFringe)};
    const VkSpecializationInfo spec{1, &entry, sizeof(enableFringe), &enableFringe};
    if (fragment) {
        stages[1] = stages[0];
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fragment->module;
        if (fringe) stages[1].pSpecializationInfo = &spec;
    }
    const std::array bindings{
        VkVertexInputBindingDescription{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX},
        VkVertexInputBindingDescription{1, sizeof(glm::mat4), VK_VERTEX_INPUT_RATE_INSTANCE},
        VkVertexInputBindingDescription{2, sizeof(SkinVertex), VK_VERTEX_INPUT_RATE_VERTEX}};
    constexpr auto instanceAttr = [](std::uint32_t column) {
        return VkVertexInputAttributeDescription{6 + column, 1, VK_FORMAT_R32G32B32A32_SFLOAT,
                                                 column * 16};
    };
    const std::array attrs{
        VkVertexInputAttributeDescription{0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
        VkVertexInputAttributeDescription{1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
        VkVertexInputAttributeDescription{2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, albedo)},
        VkVertexInputAttributeDescription{3, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, metalRough)},
        VkVertexInputAttributeDescription{4, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
        VkVertexInputAttributeDescription{5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, tangent)},
        instanceAttr(0), instanceAttr(1), instanceAttr(2), instanceAttr(3),
        VkVertexInputAttributeDescription{10, 2, VK_FORMAT_R16G16B16A16_UINT, offsetof(SkinVertex, joints)},
        VkVertexInputAttributeDescription{11, 2, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SkinVertex, weights)}};
    // Skip the first two attributes for ordinary shadow casters and the last one for opaque depth.
    const std::array shadowAttrs{attrs[10], attrs[11], attrs.front(), instanceAttr(0), instanceAttr(1),
                                instanceAttr(2), instanceAttr(3), attrs[3], attrs[4]};
    VkPipelineVertexInputStateCreateInfo input{};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    if (!triangle) {
        input.vertexBindingDescriptionCount = skinned ? 3u : 2u;
        input.pVertexBindingDescriptions = bindings.data();
        const unsigned skip = skinned ? 0u : 2u;
        input.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(shadow ? shadowAttrs.size() - !cutoutShadow : attrs.size()) - skip;
        input.pVertexAttributeDescriptions = shadow ? shadowAttrs.data() + skip : attrs.data();
    }
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = states;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1.f;
    // Cover the depth gradient across the sliding 3x3 PCF footprint.
    raster.depthBiasEnable = shadow;
    raster.depthBiasConstantFactor = 2.f;
    raster.depthBiasSlopeFactor = 2.5f;
    VkPipelineMultisampleStateCreateInfo samples{};
    samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = !triangle;
    depth.depthWriteEnable = !triangle && !glass && !fringe;
    depth.depthCompareOp = reverse ? VK_COMPARE_OP_GREATER : VK_COMPARE_OP_LESS;
    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                     VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    if (glass || overlay || fringe) {
        blendAttachment.blendEnable = VK_TRUE;
        // Keep underlying HDR material tags out of the puddle range,
        // even with overlapping wisps. Auxiliary R integrates sky coverage.
        if (fringe) blendAttachment.alphaBlendOp = VK_BLEND_OP_MAX;
        blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    }
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    // The first alpha retains material tags, the second marks hair coverage.
    const std::array blendStates{blendAttachment, blendAttachment};
    const std::array colorFormats{color, color};
    blend.attachmentCount = shadow ? 0u : pass == PassId::Opaque ? 2u : 1u;
    blend.pAttachments = blendStates.data();
    VkPipelineRenderingCreateInfo formats{};
    formats.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    formats.colorAttachmentCount = blend.attachmentCount;
    formats.pColorAttachmentFormats = colorFormats.data();
    formats.depthAttachmentFormat = triangle ? VK_FORMAT_UNDEFINED : VK_FORMAT_D32_SFLOAT;
    VkGraphicsPipelineCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline.pNext = &formats;
    pipeline.stageCount = fragment ? 2u : 1u;
    pipeline.pStages = stages.data();
    pipeline.pVertexInputState = &input;
    pipeline.pInputAssemblyState = &assembly;
    pipeline.pViewportState = &viewport;
    pipeline.pRasterizationState = &raster;
    pipeline.pMultisampleState = &samples;
    pipeline.pDepthStencilState = &depth;
    pipeline.pColorBlendState = &blend;
    pipeline.pDynamicState = &dynamic;
    pipeline.layout = layout;
    VkPipeline result{};
    check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipeline, nullptr, &result),
          "create graphics pipeline");
    return result;
}
} // namespace omg::scene_detail

#include <iostream>
namespace omg::scene_detail {
struct Pipelines {
    struct SkinKey {
        PassId pass;
        bool reverse, transition;
        Variant variant;
        auto operator<=>(const SkinKey &) const = default;
    };
    std::map<SkinKey, VkPipeline> skin;
    VkDevice device;
    VkPipeline triangle{}, opaque{}, reversed{}, shadow{}, tone{};
    VkPipeline transition{}, transitionReverse{}, transitionShadow{};
    VkPipeline cutout{}, cutoutReverse{}, cutoutShadow{}, strandFringe{};
    VkPipeline interior{}, interiorTransition{}, glazing{}, glazingReverse{}, overlay{}, walkTone{};
    explicit Pipelines(VkDevice dev) : device(dev) {}
    Pipelines(const Pipelines &) = delete;
    ~Pipelines() {
        for (const auto &[_, pipeline] : skin)
            vkDestroyPipeline(device, pipeline, nullptr);
        for (auto p : {triangle, opaque, reversed, shadow, tone, transition, transitionReverse, transitionShadow,
                       cutout, cutoutReverse, cutoutShadow, strandFringe, interior, interiorTransition,
                       glazing, glazingReverse, overlay, walkTone})
            vkDestroyPipeline(device, p, nullptr);
    }
    VkPipeline skinPipeline(VkPipelineLayout layout, VkFormat format, SkinKey key) {
        auto [it, fresh] = skin.try_emplace(key);
        if (fresh)
            it->second = makePipeline(device, layout, key.pass == PassId::Opaque ? hdrFormat : format,
                                      key.pass, key.reverse, key.transition, key.variant, true);
        return it->second;
    }
    VkPipeline &optionalPipeline(Variant variant) {
        switch (variant) {
        case Variant::StrandFringe: return strandFringe;
        case Variant::Cutout: return cutout;
        case Variant::CutoutReverse: return cutoutReverse;
        case Variant::CutoutShadow: return cutoutShadow;
        case Variant::Overlay: return overlay;
        case Variant::DepthPost: return walkTone;
        case Variant::Glass: return glazing;
        case Variant::GlassReverse: return glazingReverse;
        case Variant::Interior: return interior;
        case Variant::InteriorTransition: return interiorTransition;
        case Variant::Standard: break;
        }
        throw std::logic_error("standard pipelines are created on rebuild");
    }
    // Only build the extra pipelines when a frame actually requires them.
    void ensure(VkPipelineLayout layout, VkFormat format, Variant variant) {
        auto &slot = optionalPipeline(variant);
        if (!slot) {
            bool display = variant == Variant::Overlay || variant == Variant::DepthPost;
            auto pass = display ? PassId::Tone : variant == Variant::CutoutShadow ? PassId::Shadow : PassId::Opaque;
            slot = makePipeline(device, layout, display ? format : hdrFormat, pass,
                                variant == Variant::CutoutReverse || variant == Variant::GlassReverse,
                                false, variant);
        }
    }
    void rebuild(VkPipelineLayout layout, VkFormat format) {
        Pipelines next(device);
        next.triangle = makePipeline(device, layout, format, PassId::Triangle);
        next.shadow = makePipeline(device, layout, format, PassId::Shadow);
        next.opaque = makePipeline(device, layout, hdrFormat, PassId::Opaque);
        next.reversed = makePipeline(device, layout, hdrFormat, PassId::Opaque, true);
        next.tone = makePipeline(device, layout, format, PassId::Tone);
        next.transition = makePipeline(device, layout, hdrFormat, PassId::Opaque, false, true);
        next.transitionReverse = makePipeline(device, layout, hdrFormat, PassId::Opaque, true, true);
        next.transitionShadow = makePipeline(device, layout, format, PassId::Shadow, false, true);
        for (auto variant : {Variant::Cutout, Variant::CutoutReverse, Variant::CutoutShadow, Variant::StrandFringe}) {
            if (optionalPipeline(variant)) next.ensure(layout, format, variant);
        }
        if (interior) next.ensure(layout, format, Variant::Interior);
        if (interiorTransition) next.ensure(layout, format, Variant::InteriorTransition);
        if (glazing) next.ensure(layout, format, Variant::Glass);
        if (glazingReverse) next.ensure(layout, format, Variant::GlassReverse);
        if (overlay) next.ensure(layout, format, Variant::Overlay);
        if (walkTone) next.ensure(layout, format, Variant::DepthPost);
        for (const auto &[key, _] : skin)
            next.skinPipeline(layout, format, key);
        std::swap(skin, next.skin);
        std::swap(strandFringe, next.strandFringe);
        std::swap(cutout, next.cutout);
        std::swap(cutoutReverse, next.cutoutReverse);
        std::swap(cutoutShadow, next.cutoutShadow);
        std::swap(walkTone, next.walkTone);
        std::swap(interior, next.interior);
        std::swap(interiorTransition, next.interiorTransition);
        std::swap(glazing, next.glazing);
        std::swap(glazingReverse, next.glazingReverse);
        std::swap(overlay, next.overlay);
        std::swap(transition, next.transition);
        std::swap(transitionReverse, next.transitionReverse);
        std::swap(transitionShadow, next.transitionShadow);
        std::swap(triangle, next.triangle);
        std::swap(shadow, next.shadow);
        std::swap(opaque, next.opaque);
        std::swap(reversed, next.reversed);
        std::swap(tone, next.tone);
    }
#ifdef OMG_SHADER_RELOAD
    std::filesystem::file_time_type modified{};
    void poll(VkPipelineLayout layout, VkFormat format) {
        std::error_code error;
        const auto stamp = std::filesystem::last_write_time(assetPath("shaders/manifest.json"), error);
        if (error || stamp == modified)
            return;
        const bool initial = modified == std::filesystem::file_time_type{};
        modified = stamp;
        if (initial)
            return;
        try {
            rebuild(layout, format);
            std::clog << "[Vulkan] reloaded scene pipelines\n";
        } catch (const std::exception &e) {
            std::cerr << "[Vulkan] retained previous pipelines: " << e.what() << '\n';
        }
    }
#endif
};
} // namespace omg::scene_detail
