#pragma once
#include "engine/renderer/frame.hpp"
#include "scene_resources.hpp"

namespace omg::scene_detail {
struct Uniforms {
    glm::mat4 camera, lightProjection;
    glm::vec4 eye, lightDirection, sunColor, settings, fog, sky, blendSphere;
    Atmosphere atmosphere;
    LocalLight lights[16];
    LightVolume volumes[16];
};
struct ObjectData {
    glm::mat4 model;
    glm::vec4 baseMetal, emissiveRough, factors;
    glm::uvec4 climate;
};
static_assert(offsetof(Uniforms, atmosphere) == 240 && sizeof(Atmosphere) == 128 &&
              offsetof(Atmosphere, moonDirection) == 0 && offsetof(Atmosphere, cloudParams) == 16 &&
              offsetof(Atmosphere, windPlanet) == 32 && offsetof(Atmosphere, weatherSurface) == 48 &&
              offsetof(Atmosphere, fogLightning) == 64 && offsetof(Atmosphere, weatherMotion) == 80 &&
              offsetof(Atmosphere, starBasis) == 96 && offsetof(Atmosphere, cockpitWeather) == 112);
static_assert(offsetof(Uniforms, lights) == 368 && sizeof(LocalLight) == 64);
static_assert(offsetof(Uniforms, volumes) == 1392 && sizeof(LightVolume) == 208 &&
              offsetof(LightVolume, heights) == 112 && offsetof(LightVolume, doorway) == 144 &&
              offsetof(LightVolume, leaf) == 160 && offsetof(LightVolume, reveal) == 176 &&
              offsetof(LightVolume, adjacent) == 192 && sizeof(Uniforms) == 4720);
static_assert(sizeof(ObjectData) == 128 && offsetof(ObjectData, climate) == 112);
constexpr auto objectStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

using MaterialImages = std::array<VkDescriptorImageInfo, 3>;

struct Bindings {
    static constexpr unsigned maxMaterials = 128;
    std::vector<VkDescriptorSet> freeSets;
    VkDevice device;
    VkDescriptorSetLayout descriptorLayout{};
    VkDescriptorPool pool{};
    VkDescriptorSet descriptor{};
    VkPipelineLayout layout{};

    explicit Bindings(VkDevice dev) : device(dev) {}
    Bindings(const Bindings &) = delete;
    ~Bindings() {
        vkDestroyPipelineLayout(device, layout, nullptr);
        vkDestroyDescriptorPool(device, pool, nullptr);
        vkDestroyDescriptorSetLayout(device, descriptorLayout, nullptr);
    }
    void create() {
        std::array<VkDescriptorSetLayoutBinding, 9> bindings{};
        bindings[0] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, objectStages, nullptr};
        for (unsigned i = 1; i < 5; ++i)
            bindings[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
                           nullptr};
        bindings[5] = {5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        for (unsigned i = 6; i < bindings.size(); ++i)
            bindings[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
                           nullptr};
        VkDescriptorSetLayoutCreateInfo set{};
        set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        set.bindingCount = bindings.size();
        set.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(device, &set, nullptr, &descriptorLayout),
              "create descriptor set layout");
        constexpr unsigned count = 1 + maxMaterials;
        const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, count},
                                              {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 7 * count},
                                              {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, count}};
        VkDescriptorPoolCreateInfo pi{};
        pi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pi.maxSets = count;
        pi.poolSizeCount = 3;
        pi.pPoolSizes = sizes;
        check(vkCreateDescriptorPool(device, &pi, nullptr, &pool), "create descriptor pool");
        descriptor = allocate();
        VkPushConstantRange range{objectStages, 0, sizeof(ObjectData)};
        VkPipelineLayoutCreateInfo li{};
        li.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        li.setLayoutCount = 1;
        li.pSetLayouts = &descriptorLayout;
        li.pushConstantRangeCount = 1;
        li.pPushConstantRanges = &range;
        check(vkCreatePipelineLayout(device, &li, nullptr, &layout), "create scene pipeline layout");
    }
    VkDescriptorSet allocate() {
        if (!freeSets.empty()) {
            auto result = freeSets.back();
            freeSets.pop_back();
            return result;
        }
        VkDescriptorSetAllocateInfo ai{};
        ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        ai.descriptorPool = pool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &descriptorLayout;
        VkDescriptorSet result{};
        check(vkAllocateDescriptorSets(device, &ai, &result), "allocate scene descriptors");
        return result;
    }
    void overlay(const Buffer &pixels, VkDeviceSize bytes) {
        VkDescriptorBufferInfo storage{pixels.handle, 0, bytes};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = descriptor;
        write.dstBinding = 5;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.descriptorCount = 1;
        write.pBufferInfo = &storage;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }
    void update(VkDescriptorSet dst, const Buffer &uniforms, VkSampler nearest, VkSampler linear,
                const MaterialImages &maps,
                const Image &shadow, const Image &hdr, const Image &depth, const Image &specular) {
        VkDescriptorBufferInfo buffer{uniforms.handle, 0, sizeof(Uniforms)};
        const VkDescriptorImageInfo images[] = {
            maps[0],
            {nearest, shadow.view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
            maps[1],
            {linear, hdr.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {nearest, depth.view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}, maps[2],
            {nearest, specular.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        constexpr std::array<unsigned, 8> slots{0, 1, 2, 3, 4, 6, 7, 8}; // 5 belongs to the sparse overlay
        std::array<VkWriteDescriptorSet, slots.size()> writes{};
        for (unsigned i = 0; i < writes.size(); ++i) {
            auto &w = writes[i];
            w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet = dst;
            w.dstBinding = slots[i];
            w.descriptorCount = 1;
            w.descriptorType =
                i ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            if (i)
                w.pImageInfo = &images[i - 1];
            else
                w.pBufferInfo = &buffer;
        }
        vkUpdateDescriptorSets(device, writes.size(), writes.data(), 0, nullptr);
    }
};
} // namespace omg::scene_detail
