#include "engine/rhi/vulkan/scene_gpu.hpp"
#include "engine/rhi/vulkan/scene_pipeline.hpp"
#include "mesh_buffers.hpp"
#include "scene_textures.hpp"
#include "overlay_gpu.hpp"
#include "transient_images.hpp"
#include <algorithm>
#include <chrono>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/vec4.hpp>
#include <ranges>
#include <unordered_map>

namespace omg {
namespace {
using namespace scene_detail;

// Fully opaque furniture and walls can reject hidden fragments before
// evaluating the room lights. Only fades and glass need the coverage test.
Variant interiorVariant(const Draw &draw, bool reverse) {
    if (draw.material.blended())
        return reverse ? Variant::GlassReverse : Variant::Glass;
    return draw.coverage.full() ? Variant::Interior : Variant::InteriorTransition;
}

constexpr VkExtent2D tileExtent{32, 32};
constexpr VkPipelineStageFlags depthStages =
    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
struct Access {
    VkImageLayout layout;
    VkPipelineStageFlags2 stage;
    VkAccessFlags2 mask;
};
Access accessFor(GraphAccess usage, bool depth) {
    switch (usage) {
    case GraphAccess::Undefined:
        return {VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, 0};
    case GraphAccess::DepthWrite:
        return {VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, depthStages,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
    case GraphAccess::ColorWrite:
        return {VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
    case GraphAccess::Sampled:
        return {depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                      : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
    }
    throw std::logic_error("unknown graph access");
}
VkSampler sampler(VkDevice device, VkFilter filter, VkSamplerAddressMode address,
                  float anisotropy = 0.f) {
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    if (filter == VK_FILTER_LINEAR) {
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.maxLod = VK_LOD_CLAMP_NONE;
        info.anisotropyEnable = anisotropy > 0.f;
        info.maxAnisotropy = anisotropy;
    }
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
} // namespace

struct SceneGpu::Impl {
    VkPhysicalDevice adapter;
    VkDevice device;
    VkExtent2D extent;
    TransientImages images;
    Image albedo, normal, orm;
    SceneTextures textures;
    Buffer uniforms;
    std::unique_ptr<Buffer> palette;
    VkDeviceSize paletteCapacity{};
    OverlayGpu overlay;
    std::unique_ptr<Buffer> staging;
    MeshUpload transfers;
    WalkingGeometry walking;
    std::vector<std::unique_ptr<MeshBuffers>> freePages;
    std::vector<std::unique_ptr<Buffer>> uploadPages;
    std::unique_ptr<Buffer> instanceBuffer;
    std::vector<glm::mat4> instanceTransforms;
    std::vector<std::uint32_t> instanceOffsets;
    std::size_t instanceCapacity{};
    std::unordered_map<const Mesh *, std::unique_ptr<MeshBuffers>> meshes;
    VkSampler tileSampler{}, repeatSampler{}, clampSampler{}, shadowSampler{};
    VkFormat format;
    Bindings bindings;
    Pipelines pipelines;
    bool textureReady{};

    Impl(VkPhysicalDevice a, VkDevice dev, VkExtent2D size, VkFormat color)
        : adapter(a), device(dev), extent(size), format(color), bindings(dev), pipelines(dev) {}
    ~Impl() {
        vkDestroySampler(device, clampSampler, nullptr);
        vkDestroySampler(device, repeatSampler, nullptr);
        vkDestroySampler(device, tileSampler, nullptr);
        vkDestroySampler(device, shadowSampler, nullptr);
    }

    void barrier(VkCommandBuffer cmd, GraphTransition t) {
        if (t.resource == Color)
            return; // swapchain acquire and export belong to Device.
        const bool z = t.resource == ShadowMap || t.resource == Depth;
        const auto &image = images.get(t.resource);
        auto from = accessFor(t.before, z), to = accessFor(t.after, z);
        transition(cmd, image.handle, z ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
                   from.layout, to.layout, from.stage, from.mask, to.stage, to.mask);
    }
    static constexpr unsigned tileBytes = tileExtent.width * tileExtent.height * 4;
    void createResources(float anisotropy) {
        normal.create(adapter, device, VK_FORMAT_R8G8B8A8_UNORM, tileExtent,
                      VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                      VK_IMAGE_ASPECT_COLOR_BIT);
        albedo.create(adapter, device, VK_FORMAT_R8G8B8A8_SRGB, tileExtent,
                      VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                      VK_IMAGE_ASPECT_COLOR_BIT);
        orm.create(adapter, device, VK_FORMAT_R8G8B8A8_UNORM, {1, 1},
                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        std::array<std::uint8_t, tileBytes * 2 + 4> pixels{};
        std::fill_n(pixels.begin() + tileBytes * 2, 3, 255);
        for (std::uint32_t y = 0; y < tileExtent.height; ++y) {
            for (std::uint32_t x = 0; x < tileExtent.width; ++x) {
                auto offset = 4 * (y * tileExtent.width + x);
                auto value = static_cast<std::uint8_t>(x == 0 || y == 0 ? 190 : 252);
                pixels[offset] = pixels[offset + 1] = pixels[offset + 2] = value;
                pixels[offset + 3] = 255;
                offset += tileBytes;
                pixels[offset] = x == 1 ? 96 : x == 31 ? 160 : 128;
                pixels[offset + 1] = y == 1 ? 96 : y == 31 ? 160 : 128;
                pixels[offset + 2] = pixels[offset + 3] = 255;
            }
        }
        staging = std::make_unique<Buffer>();
        staging->create(adapter, device, pixels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, pixels.data());
        uniforms.create(adapter, device, sizeof(Uniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        tileSampler = sampler(device, VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT);
        repeatSampler = sampler(device, VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, anisotropy);
        clampSampler = sampler(device, VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, anisotropy);
        shadowSampler = sampler(device, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER);
    }

    MaterialImages defaults() const {
        constexpr auto layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        return {{{tileSampler, albedo.view, layout}, {tileSampler, normal.view, layout},
                 {tileSampler, orm.view, layout}}};
    }
    void update(VkDescriptorSet set, const MaterialImages &maps) {
        bindings.update(set, uniforms, shadowSampler, clampSampler, maps, images.get(ShadowMap), images.get(Hdr),
                        images.get(Depth), images.get(SkinSpecular));
    }

    // The fence covers shader reads of this coherent buffer and descriptor sets.
    // The default set serves untextured meshes and the opaque shadow pass.
    void preparePalette(const Frame &frame, RenderStats &stats) {
        const VkDeviceSize bytes = frame.joints.size() * sizeof(glm::mat4);
        const bool replaced = bytes > paletteCapacity;
        if (replaced) {
            VkPhysicalDeviceProperties properties;
            vkGetPhysicalDeviceProperties(adapter, &properties);
            if (bytes > properties.limits.maxStorageBufferRange)
                throw std::length_error("skin palette exceeds Vulkan storage buffer range");
            const auto capacity = std::min<VkDeviceSize>(std::bit_ceil(bytes), properties.limits.maxStorageBufferRange);
            auto next = std::make_unique<Buffer>();
            next->create(adapter, device, capacity, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
            bindings.storage(bindings.descriptor, 9, *next, capacity);
            palette = std::move(next);
            paletteCapacity = capacity;
        }
        std::memcpy(palette->mapped, frame.joints.data(), bytes);
        textures.palette(bindings, *palette, paletteCapacity, replaced);
        stats.paletteBytes = bytes;
    }

    void renderPass(VkCommandBuffer cmd, PassId pass, VkImageView target, const Frame &frame,
                    RenderStats &stats) {
        const bool shadowPass = pass == PassId::Shadow;
        const bool useDepth = shadowPass || pass == PassId::Opaque;
        auto size = shadowPass ? shadowExtent : extent;
        auto &z = images.get(shadowPass ? ShadowMap : Depth);

        VkRenderingAttachmentInfo depthInfo{};
        depthInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depthInfo.imageView = z.view;
        depthInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthInfo.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthInfo.storeOp = (shadowPass || frame.depthPost()) ? VK_ATTACHMENT_STORE_OP_STORE
                                                               : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depthInfo.clearValue.depthStencil = {(!shadowPass && frame.reverseNear > 0) ? 0.f : 1.f, 0};
        VkRenderingAttachmentInfo colorInfo{};
        colorInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        colorInfo.imageView = pass == PassId::Opaque ? images.get(Hdr).view : target;
        colorInfo.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colorInfo.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        colorInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colorInfo.clearValue.color = {{frame.clear.x, frame.clear.y, frame.clear.z,
                                      frame.atmosphere.windPlanet.w > 0.f || frame.fog.w > 0.f ? 0.f : 1.f}};
        // Clear to transparent black for atmospheric sky compositing behind glass.
        if (frame.depthPost() && !frame.orthographic)
            colorInfo.clearValue.color = {};
        std::array colors{colorInfo, colorInfo};
        if (pass == PassId::Opaque) {
            colors[1].imageView = images.get(SkinSpecular).view;
            colors[1].clearValue.color = {};
            if (!frame.depthPost()) colors[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        }
        VkRenderingInfo info{};
        info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        info.renderArea = {{0, 0}, size};
        info.layerCount = 1;
        info.colorAttachmentCount = shadowPass ? 0u : pass == PassId::Opaque ? 2u : 1u;
        info.pColorAttachments = colors.data();
        info.pDepthAttachment = useDepth ? &depthInfo : nullptr;
        vkCmdBeginRendering(cmd, &info);
        const VkViewport viewport{0, 0, static_cast<float>(size.width), static_cast<float>(size.height),
                                  0, 1};
        const VkRect2D scissor{{0, 0}, size};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        auto selected = shadowPass ? pipelines.shadow
                        : useDepth ? (frame.reverseNear > 0 ? pipelines.reversed : pipelines.opaque)
                        : pass == PassId::Triangle ? pipelines.triangle
                        : frame.depthPost() ? pipelines.walkTone : pipelines.tone;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, selected);
        if (pass != PassId::Triangle)
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bindings.layout, 0, 1,
                                    &bindings.descriptor, 0, nullptr);
        if (useDepth) {
            auto bound = selected;
            auto descriptor = bindings.descriptor;
            const auto transition = shadowPass ? pipelines.transitionShadow
                : frame.reverseNear > 0 ? pipelines.transitionReverse : pipelines.transition;
            const VkDeviceSize identityOffset = 0;
            vkCmdBindVertexBuffers(cmd, 1, 1, &instanceBuffer->handle, &identityOffset);
            for (const auto &draw : frame.draws) {
                if (shadowPass ? (!draw.castsShadow || !frame.shadows) : !draw.visible)
                    continue;
                auto pipeline = draw.coverage.full() ? selected : transition;
                const auto &m = draw.material;
                const bool cutout = m.alphaCutoff > 0.f;
                if (draw.jointCount) {
                    auto variant = Variant::Standard;
                    if (cutout)
                        variant = shadowPass ? Variant::CutoutShadow
                            : draw.strandFringe ? Variant::StrandFringe : Variant::Cutout;
                    else if (!shadowPass && m.model != Material::Model::Standard)
                        variant = interiorVariant(draw, frame.reverseNear > 0);
                    pipeline = pipelines.skinPipeline(bindings.layout, format,
                        {pass, !shadowPass && frame.reverseNear > 0, !draw.coverage.full(), variant});
                } else if (cutout)
                    pipeline = draw.strandFringe ? pipelines.strandFringe
                               : shadowPass ? pipelines.cutoutShadow
                               : frame.reverseNear > 0 ? pipelines.cutoutReverse : pipelines.cutout;
                else if (!shadowPass && m.model != Material::Model::Standard)
                    pipeline = pipelines.optionalPipeline(interiorVariant(draw, frame.reverseNear > 0));
                if (bound != pipeline) {
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                    bound = pipeline;
                }
                const auto set = (!shadowPass || cutout) && m.textured()
                                     ? textures.descriptor(m) : bindings.descriptor;
                if (set != descriptor) {
                    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bindings.layout, 0, 1,
                                            &set, 0, nullptr);
                    descriptor = set;
                }
                auto &mesh = *meshes.at(draw.mesh.get());
                const auto data = objectData(draw);
                vkCmdPushConstants(cmd, bindings.layout, objectStages, 0, sizeof(data), &data);
                auto geometry = mesh.handle();
                vkCmdBindVertexBuffers(cmd, 0, 1, &geometry, &mesh.offset);
                if (draw.jointCount) {
                    const auto offset = mesh.skinOffset();
                    vkCmdBindVertexBuffers(cmd, 2, 1, &geometry, &offset);
                }
                vkCmdBindIndexBuffer(cmd, geometry, mesh.offset + mesh.indexOffset, VK_INDEX_TYPE_UINT32);
                const auto instances = draw.instances ? static_cast<std::uint32_t>(draw.instances->size()) : 1u;
                const auto firstInstance = draw.instances ? instanceOffsets[&draw - frame.draws.data()] : 0u;
                vkCmdDrawIndexed(cmd, draw.count, instances, draw.first, 0, firstInstance);
                ++stats.draws;
            }
        } else {
            vkCmdDraw(cmd, 3, 1, 0, 0);
            ++stats.draws;
            if (pass == PassId::Tone && frame.overlay && !frame.overlay->patches.empty())
                overlay.record(cmd, pipelines.overlay, bindings.layout, size, stats);
        }
        vkCmdEndRendering(cmd);
    }
    // The previous submission fence has signalled. Retain each immutable snapshot
    // until its last GPU use completes, even if the resource manager unloaded it.
    void prepare(VkCommandBuffer cmd, const Frame &frame, RenderStats &stats, VkQueryPool timestamps) {
        using Clock = std::chrono::steady_clock;
        if (textureReady)
            staging.reset();
        textures.beginFrame();
        transfers.beginFrame();
        if (!frame.triangle()) {
            // This host-coherent buffer is updated only after the previous frame fence.
            instanceTransforms.clear();
            instanceTransforms.emplace_back(1.f);
            instanceOffsets.resize(frame.draws.size());
            for (std::size_t i = 0; i < frame.draws.size(); ++i) {
                const auto &draw = frame.draws[i];
                if (!draw.instances || (!draw.visible && !(draw.castsShadow && frame.shadows)))
                    continue;
                const auto &models = *draw.instances;
                constexpr std::size_t limit = 1u << 20;
                if (models.empty() || models.size() > limit - instanceTransforms.size()
                    || draw.material.model == Material::Model::Glass)
                    throw std::invalid_argument("invalid mesh instance batch");
                instanceOffsets[i] = static_cast<std::uint32_t>(instanceTransforms.size());
                instanceTransforms.insert(instanceTransforms.end(), models.begin(), models.end());
            }
            if (instanceTransforms.size() > instanceCapacity) {
                auto buffer = std::make_unique<Buffer>();
                const auto capacity = std::max(instanceTransforms.size(), instanceCapacity * 2);
                buffer->create(adapter, device, capacity * sizeof(glm::mat4), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
                instanceBuffer = std::move(buffer);
                instanceCapacity = capacity;
            }
            std::memcpy(instanceBuffer->mapped, instanceTransforms.data(),
                        instanceTransforms.size() * sizeof(glm::mat4));
        }
        unsigned pagesUsed = 0;
        // The same fence protects reusable transfer sources and device-local pages.
        // Bound the number of expensive vkFreeMemory calls after a full cover switch.
        for (unsigned i = 0; i < 8 && freePages.size() > 32; ++i)
            freePages.pop_back();
        stats.uploads = 0;
        stats.skinUploadBytes = stats.paletteBytes = 0;
        stats.meshBytes = 0;
        stats.draws = 0;
        stats.visible = frame.triangle() ? 0 : frame.visible;
        stats.culled = frame.triangle() ? 0 : frame.culled;
        stats.uploadMs = 0;
        for (auto &[key, mesh] : meshes)
            mesh->used = false;
        if (!frame.triangle()) {
            if (frame.depthPost()) {
                if (frame.reverseNear > 0.f)
                    throw std::invalid_argument("depth post requires a standard camera projection");
                pipelines.ensure(bindings.layout, format, Variant::DepthPost);
            }
            auto blend = [&](VkFormat target) {
                VkFormatProperties caps{};
                vkGetPhysicalDeviceFormatProperties(adapter, target, &caps);
                if (!(caps.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT))
                    throw std::runtime_error("color blending unavailable for this attachment");
            };
            if (frame.overlay && !frame.overlay->patches.empty()) {
                if (!pipelines.overlay)
                    blend(format);
                pipelines.ensure(bindings.layout, format, Variant::Overlay);
                overlay.prepare(adapter, bindings, frame.overlay);
            }
            if (frame.lights.size() > 16)
                throw std::invalid_argument("local light capacity");
            if (!frame.volumes.empty() && frame.volumes.size() != frame.lights.size())
                throw std::invalid_argument("local light volume count");
            if (!textureReady) {
                uploadTexture(cmd, albedo, *staging, tileExtent, 1);
                uploadTexture(cmd, normal, *staging, tileExtent, 1, tileBytes);
                uploadTexture(cmd, orm, *staging, {1, 1}, 1, tileBytes * 2);
                textureReady = true;
            }
            const auto u = sceneUniforms(frame);
            std::memcpy(uniforms.mapped, &u, sizeof(u));
            if (timestamps)
                vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, timestamps, 6);
            auto pin = [&](const std::shared_ptr<const Mesh> &source) -> MeshBuffers & {
                auto &buffer = meshes[source.get()];
                if (!buffer) {
                    auto start = Clock::now();
                    const bool pooled = frame.reverseNear > 0 && source && source->skin.empty() &&
                                        source->vertices.size() * sizeof(Vertex) +
                                                source->indices.size() * sizeof(uint32_t) <=
                                            MeshBuffers::page;
                    if (pooled && !freePages.empty()) {
                        buffer = std::move(freePages.back());
                        freePages.pop_back();
                    } else
                        buffer = std::make_unique<MeshBuffers>();
                    if (pooled && pagesUsed == uploadPages.size())
                        uploadPages.push_back(std::make_unique<Buffer>());
                    auto *upload = pooled ? uploadPages[pagesUsed++].get() : nullptr;
                    buffer->write(adapter, device, cmd, source, upload, transfers,
                                  frame.depthPost() ? &walking : nullptr);
                    if (!source->skin.empty())
                        stats.skinUploadBytes += source->vertices.size() * (sizeof(Vertex) + sizeof(SkinVertex));
                    ++stats.uploads;
                    stats.uploadMs +=
                        std::chrono::duration<double, std::milli>(Clock::now() - start).count();
                }
                buffer->used = true;
                return *buffer;
            };
            for (const auto &source : frame.residentMeshes)
                pin(source);
            for (const auto &draw : frame.draws) {
                if (!draw.visible && !(draw.castsShadow && frame.shadows))
                    continue;
                if (!(draw.coverage.lower >= 0.f && draw.coverage.lower <= draw.coverage.upper &&
                      draw.coverage.upper <= 1.f))
                    throw std::invalid_argument("invalid draw coverage");
                if (draw.coverage.region != Coverage::Region::Everywhere &&
                    !(frame.blendSphere.w > 0.f && std::isfinite(glm::length(frame.blendSphere))))
                    throw std::invalid_argument("invalid coverage sphere");
                draw.material.validate();
                if (draw.material.textured())
                    textures.use(adapter, device, cmd, draw.material, draw.jointCount != 0);
                if (!draw.jointCount && draw.material.alphaCutoff > 0.f) {
                    if (draw.strandFringe) {
                        pipelines.ensure(bindings.layout, format, Variant::StrandFringe);
                    } else if (draw.visible)
                        pipelines.ensure(bindings.layout, format,
                                         frame.reverseNear > 0 ? Variant::CutoutReverse : Variant::Cutout);
                    if (draw.castsShadow && frame.shadows)
                        pipelines.ensure(bindings.layout, format, Variant::CutoutShadow);
                }
                if (draw.material.model != Material::Model::Standard) {
                    if ((frame.reverseNear > 0 && draw.material.model != Material::Model::Glass) ||
                        (draw.material.blended() && draw.castsShadow))
                        throw std::invalid_argument("unsupported interior draw");
                    if (draw.visible && !draw.jointCount)
                        pipelines.ensure(bindings.layout, format, interiorVariant(draw, frame.reverseNear > 0));
                }
                const auto *mesh = &pin(draw.mesh);
                validateSkin(draw, frame.joints.size());
                if (!draw.count || draw.count % 3 || draw.first > mesh->count ||
                    draw.count > mesh->count - draw.first)
                    throw std::invalid_argument("draw outside mesh");
            }
            if (stats.uploads) {
                VkMemoryBarrier2 barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
                barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
                barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                barrier.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
                barrier.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT;
                VkDependencyInfo deps{};
                deps.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                deps.memoryBarrierCount = 1;
                deps.pMemoryBarriers = &barrier;
                vkCmdPipelineBarrier2(cmd, &deps);
            }
            if (timestamps)
                vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, timestamps, 7);
        }
        textures.finish(bindings, defaults(), repeatSampler, clampSampler,
                        [this](auto set, const auto &maps) { update(set, maps); });
        if (!frame.triangle() && !frame.joints.empty())
            preparePalette(frame, stats);
        for (auto it = meshes.begin(); it != meshes.end();) {
            auto &mesh = it->second;
            if (mesh->used) {
                ++it;
                continue;
            }
            mesh->releaseSlice();
            if (mesh->pooled && freePages.size() < 512) {
                mesh->source.reset();
                freePages.push_back(std::move(mesh));
            }
            it = meshes.erase(it);
        }
        // All leases, including shadow-only draws, are now accounted for.
        stats.meshBytes += walking.collect();
        stats.allocatedBytes = overlay.bytes() + images.bytes() + albedo.allocated + normal.allocated + orm.allocated + uniforms.allocated +
                               (staging ? staging->allocated : 0) +
                               (instanceBuffer ? instanceBuffer->allocated : 0) +
                               (palette ? palette->allocated : 0);
        for (auto &[key, mesh] : meshes)
            stats.meshBytes += mesh->geometry.allocated;
        for (const auto &mesh : freePages)
            stats.meshBytes += mesh->geometry.allocated;
        stats.deviceLocalBytes = images.bytes() + albedo.allocated + normal.allocated + orm.allocated + stats.meshBytes;
        textures.account(stats.deviceLocalBytes, stats.allocatedBytes);
        for (const auto &upload : uploadPages)
            stats.meshBytes += upload->allocated;
        // As with dedicated transfers, temporary staging is scene memory.
        stats.allocatedBytes += stats.meshBytes + transfers.allocated();
    }
};

SceneGpu::SceneGpu(VkPhysicalDevice adapter, VkDevice device, VkFormat color, VkExtent2D extent,
                   float textureAnisotropy)
    : impl_(std::make_unique<Impl>(adapter, device, extent, color)) {
    impl_->createResources(textureAnisotropy);
    impl_->bindings.create();
    resize(extent);
    impl_->pipelines.rebuild(impl_->bindings.layout, color);
}
SceneGpu::~SceneGpu() = default;

void SceneGpu::resize(VkExtent2D extent) {
    auto &gpu = *impl_;
    if (gpu.images.bytes() && gpu.extent.width == extent.width && gpu.extent.height == extent.height)
        return;
    gpu.images.resize(gpu.adapter, gpu.device, extent);
    gpu.textures.invalidate(gpu.bindings);
    gpu.update(gpu.bindings.descriptor, gpu.defaults());
    gpu.extent = extent;
}

void SceneGpu::record(VkCommandBuffer cmd, VkImageView target, const Frame &frame, VkQueryPool timestamps,
                      RenderStats &stats) {
    auto &gpu = *impl_;
#ifdef OMG_SHADER_RELOAD
    gpu.pipelines.poll(gpu.bindings.layout, gpu.format);
#endif
    gpu.prepare(cmd, frame, stats, timestamps);
    for (auto pass : frame.graph().executionOrder()) {
        const unsigned query = pass == PassId::Shadow ? 2 : pass == PassId::Opaque ? 4 : 0;
        if (timestamps && query)
            vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, timestamps, query);
        for (auto t : frame.graph().transitions(pass))
            gpu.barrier(cmd, t);
        gpu.renderPass(cmd, pass, target, frame, stats);
        if (timestamps && query)
            vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, timestamps, query + 1);
    }
}
} // namespace omg
