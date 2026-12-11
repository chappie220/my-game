#include "engine/rhi/vulkan/scene_gpu.hpp"
#include "engine/rhi/vulkan/scene_pipeline.hpp"
#include <algorithm>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/vec4.hpp>
#include <ranges>

namespace omg {
namespace {
using namespace scene_detail;
constexpr VkExtent2D shadowExtent{1024, 1024};
constexpr VkExtent2D tileExtent{32, 32};
constexpr VkPipelineStageFlags depthStages =
    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
struct Uniforms {
    glm::mat4 camera, lightProjection;
    glm::vec4 eye, lightDirection;
};
static_assert(sizeof(Uniforms) == 160);

void prepareDepth(VkCommandBuffer commands, const Image &image) {
    transition(commands, image.handle, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
               depthStages,
               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
}
VkSampler sampler(VkDevice device, VkFilter filter, VkSamplerAddressMode address) {
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = filter;
    info.minFilter = filter;
    info.addressModeU = address;
    info.addressModeV = address;
    info.addressModeW = address;
    info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    VkSampler result{};
    check(vkCreateSampler(device, &info, nullptr, &result), "create sampler");
    return result;
}
struct MeshBuffers {
    Buffer vertices, indices;
    std::uint32_t count{};
    std::shared_ptr<const Mesh> source;

    MeshBuffers(VkPhysicalDevice adapter, VkDevice device, std::shared_ptr<const Mesh> mesh)
        : source(std::move(mesh)) {
        if (!source || source->vertices.empty() || source->indices.empty() ||
            source->indices.size() > std::numeric_limits<std::uint32_t>::max() ||
            std::ranges::any_of(source->indices,
                                [this](auto index) { return index >= source->vertices.size(); }))
            throw std::invalid_argument("invalid indexed mesh");
        count = static_cast<std::uint32_t>(source->indices.size());
        vertices.create(adapter, device, source->vertices.size() * sizeof(Vertex),
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, source->vertices.data());
        indices.create(adapter, device, source->indices.size() * sizeof(std::uint32_t),
                       VK_BUFFER_USAGE_INDEX_BUFFER_BIT, source->indices.data());
    }
};
} // namespace

struct SceneGpu::Impl {
    VkPhysicalDevice adapter;
    VkDevice device;
    VkExtent2D extent;
    std::unique_ptr<Image> depth;
    Image shadow, albedo;
    Buffer uniforms, staging;
    std::unique_ptr<MeshBuffers> mesh;
    VkSampler tileSampler{}, shadowSampler{};
    VkDescriptorSetLayout descriptorLayout{};
    VkDescriptorPool pool{};
    VkDescriptorSet descriptor{};
    VkPipelineLayout layout{};
    VkPipeline triangle{}, opaque{}, caster{};
    bool textureReady{};

    Impl(VkPhysicalDevice adapterHandle, VkDevice deviceHandle, VkExtent2D size)
        : adapter(adapterHandle), device(deviceHandle), extent(size) {}

    ~Impl() {
        vkDestroyPipeline(device, triangle, nullptr);
        vkDestroyPipeline(device, opaque, nullptr);
        vkDestroyPipeline(device, caster, nullptr);
        vkDestroyPipelineLayout(device, layout, nullptr);
        vkDestroyDescriptorPool(device, pool, nullptr);
        vkDestroyDescriptorSetLayout(device, descriptorLayout, nullptr);
        vkDestroySampler(device, tileSampler, nullptr);
        vkDestroySampler(device, shadowSampler, nullptr);
    }

    void createResources() {
        shadow.create(adapter, device, VK_FORMAT_D32_SFLOAT, shadowExtent,
                      VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                      VK_IMAGE_ASPECT_DEPTH_BIT);
        albedo.create(adapter, device, VK_FORMAT_R8G8B8A8_UNORM, tileExtent,
                      VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                      VK_IMAGE_ASPECT_COLOR_BIT);
        std::array<std::uint8_t, tileExtent.width * tileExtent.height * 4> pixels{};
        for (std::uint32_t y = 0; y < tileExtent.height; ++y) {
            for (std::uint32_t x = 0; x < tileExtent.width; ++x) {
                auto offset = 4 * (y * tileExtent.width + x);
                auto value = static_cast<std::uint8_t>(x == 0 || y == 0 ? 190 : 252);
                pixels[offset] = pixels[offset + 1] = pixels[offset + 2] = value;
                pixels[offset + 3] = 255;
            }
        }
        staging.create(adapter, device, pixels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, pixels.data());
        uniforms.create(adapter, device, sizeof(Uniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        tileSampler = sampler(device, VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT);
        shadowSampler = sampler(device, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER);
    }

    void createDescriptors() {
        const VkDescriptorSetLayoutBinding bindings[] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
             VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo set{};
        set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        set.bindingCount = 3;
        set.pBindings = bindings;
        check(vkCreateDescriptorSetLayout(device, &set, nullptr, &descriptorLayout),
              "create descriptor set layout");
        const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
                                              {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2}};
        VkDescriptorPoolCreateInfo pi{};
        pi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pi.maxSets = 1;
        pi.poolSizeCount = 2;
        pi.pPoolSizes = sizes;
        check(vkCreateDescriptorPool(device, &pi, nullptr, &pool), "create descriptor pool");
        VkDescriptorSetAllocateInfo ai{};
        ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        ai.descriptorPool = pool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &descriptorLayout;
        check(vkAllocateDescriptorSets(device, &ai, &descriptor), "allocate scene descriptors");
        VkDescriptorBufferInfo buffer{uniforms.handle, 0, sizeof(Uniforms)};
        const VkDescriptorImageInfo images[] = {
            {tileSampler, albedo.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {shadowSampler, shadow.view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}};
        std::array<VkWriteDescriptorSet, 3> writes{};
        for (std::uint32_t i = 0; i < writes.size(); ++i) {
            auto &write = writes[i];
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = descriptor;
            write.dstBinding = i;
            write.descriptorCount = 1;
            write.descriptorType = bindings[i].descriptorType;
            if (i == 0)
                write.pBufferInfo = &buffer;
            else
                write.pImageInfo = &images[i - 1];
        }
        vkUpdateDescriptorSets(device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
        VkPipelineLayoutCreateInfo li{};
        li.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        li.setLayoutCount = 1;
        li.pSetLayouts = &descriptorLayout;
        check(vkCreatePipelineLayout(device, &li, nullptr, &layout), "create scene pipeline layout");
    }

    void uploadTexture(VkCommandBuffer cmd) {
        transition(cmd, albedo.handle, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                   VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {tileExtent.width, tileExtent.height, 1};
        vkCmdCopyBufferToImage(cmd, staging.handle, albedo.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                               &copy);
        transition(cmd, albedo.handle, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_SHADER_READ_BIT);
        textureReady = true;
    }

    void renderPass(VkCommandBuffer cmd, PassId pass, VkImageView target, bool drawMesh) {
        const bool shadowPass = pass == PassId::Shadow;
        const bool useDepth = pass != PassId::Triangle;
        auto size = shadowPass ? shadowExtent : extent;
        auto &z = shadowPass ? shadow : *depth;
        if (useDepth)
            prepareDepth(cmd, z);
        VkRenderingAttachmentInfo depthInfo{};
        depthInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depthInfo.imageView = z.view;
        depthInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthInfo.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthInfo.storeOp = shadowPass ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depthInfo.clearValue.depthStencil = {1, 0};
        VkRenderingAttachmentInfo colorInfo{};
        colorInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        colorInfo.imageView = target;
        colorInfo.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colorInfo.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        colorInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colorInfo.clearValue.color = {{.033f, .054f, .075f, 1.f}};
        VkRenderingInfo info{};
        info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        info.renderArea = {{0, 0}, size};
        info.layerCount = 1;
        info.colorAttachmentCount = shadowPass ? 0u : 1u;
        info.pColorAttachments = &colorInfo;
        info.pDepthAttachment = useDepth ? &depthInfo : nullptr;
        vkCmdBeginRendering(cmd, &info);
        const VkViewport viewport{0, 0, static_cast<float>(size.width), static_cast<float>(size.height),
                                  0, 1};
        const VkRect2D scissor{{0, 0}, size};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        auto selected = shadowPass ? caster : useDepth ? opaque : triangle;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, selected);
        if (useDepth && drawMesh) {
            constexpr VkDeviceSize offset = 0;
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &descriptor, 0,
                                    nullptr);
            vkCmdBindVertexBuffers(cmd, 0, 1, &mesh->vertices.handle, &offset);
            vkCmdBindIndexBuffer(cmd, mesh->indices.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, mesh->count, 1, 0, 0, 0);
        } else if (!useDepth) {
            vkCmdDraw(cmd, 3, 1, 0, 0);
        }
        vkCmdEndRendering(cmd);
        if (shadowPass) {
            transition(cmd, shadow.handle, VK_IMAGE_ASPECT_DEPTH_BIT,
                       VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                       VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, depthStages,
                       VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                       VK_ACCESS_SHADER_READ_BIT);
        }
    }
};

SceneGpu::SceneGpu(VkPhysicalDevice adapter, VkDevice device, VkFormat color, VkExtent2D extent)
    : impl_(std::make_unique<Impl>(adapter, device, extent)) {
    resize(extent);
    impl_->createResources();
    impl_->createDescriptors();
    impl_->triangle = makePipeline(device, impl_->layout, color, PassId::Triangle);
    impl_->opaque = makePipeline(device, impl_->layout, color, PassId::Opaque);
    impl_->caster = makePipeline(device, impl_->layout, color, PassId::Shadow);
}
SceneGpu::~SceneGpu() = default;

void SceneGpu::resize(VkExtent2D extent) {
    if (impl_->depth && impl_->extent.width == extent.width && impl_->extent.height == extent.height)
        return;
    auto depth = std::make_unique<Image>();
    depth->create(impl_->adapter, impl_->device, VK_FORMAT_D32_SFLOAT, extent,
                  VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    impl_->depth = std::move(depth);
    impl_->extent = extent;
}

void SceneGpu::record(VkCommandBuffer commands, VkImageView target, const Frame &frame) {
    auto &gpu = *impl_;
    if (!frame.triangle()) {
        if (frame.mesh && (!gpu.mesh || gpu.mesh->source != frame.mesh))
            gpu.mesh = std::make_unique<MeshBuffers>(gpu.adapter, gpu.device, frame.mesh);
        if (!gpu.textureReady)
            gpu.uploadTexture(commands);
        Uniforms u{frame.viewProjection, frame.light.shadowViewProjection,
                   glm::vec4(frame.eyeWorld, frame.shadows ? 1.f : 0.f),
                   glm::vec4(frame.light.direction, 0.f)};
        std::memcpy(gpu.uniforms.mapped, &u, sizeof(u));
    }
    for (auto pass : frame.graph.executionOrder())
        gpu.renderPass(commands, pass, target, static_cast<bool>(frame.mesh));
}
} // namespace omg
