#pragma once

#include "scene_bindings.hpp"
#include <algorithm>
#include <bit>
#include <iostream>
#include <map>
#include <unordered_map>

namespace omg::scene_detail {
// The legacy path keeps its full-precision tile weight. For custom materials,
// a negative exact integer holds 3 presence bits, UNORM8 weight and UNORM13 cutoff.
inline float textureFactors(const Material &m) {
    if (!m.textured() && m.alphaCutoff == 0.f)
        return m.albedoWeight;
    const unsigned flags = (m.albedoMap ? 1u : 0u) | (m.normalMap ? 2u : 0u) | (m.ormMap ? 4u : 0u);
    const auto weight = m.albedoMap && m.albedoWeight == 0.f ? 1.f : m.albedoWeight;
    const unsigned cutoff = m.alphaCutoff > 0.f ? std::max(1u, unsigned(std::round(m.alphaCutoff * 8191))) : 0;
    return -float((flags << 21) | (unsigned(std::round(weight * 255)) << 13) | cutoff);
}

inline void uploadTexture(VkCommandBuffer cmd, const Image &image, const Buffer &staging,
                          VkExtent2D extent, unsigned levels, VkDeviceSize offset = 0) {
    constexpr auto color = VK_IMAGE_ASPECT_COLOR_BIT;
    constexpr auto dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    constexpr auto transfer = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    constexpr auto read = VK_ACCESS_2_TRANSFER_READ_BIT;
    constexpr auto write = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    transition(cmd, image.handle, color, VK_IMAGE_LAYOUT_UNDEFINED, dst, VK_PIPELINE_STAGE_2_NONE, 0,
               transfer, write, 0, levels);
    VkBufferImageCopy copy{};
    copy.bufferOffset = offset;
    copy.imageSubresource = {color, 0, 0, 1};
    copy.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyBufferToImage(cmd, staging.handle, image.handle, dst, 1, &copy);

    VkOffset3D size{int(extent.width), int(extent.height), 1};
    for (unsigned i = 1; i < levels; ++i) {
        transition(cmd, image.handle, color, dst, src, transfer, write, transfer, read, i - 1);
        VkImageBlit region{};
        region.srcSubresource = {color, i - 1, 0, 1};
        region.srcOffsets[1] = size;
        size = {std::max(1, size.x / 2), std::max(1, size.y / 2), 1};
        region.dstSubresource = {color, i, 0, 1};
        region.dstOffsets[1] = size;
        vkCmdBlitImage(cmd, image.handle, src, image.handle, dst, 1, &region, VK_FILTER_LINEAR);
    }
    constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    constexpr auto fragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    if (levels > 1)
        transition(cmd, image.handle, color, src, sampled, transfer, read | write, fragment,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, 0, levels - 1);
    transition(cmd, image.handle, color, dst, sampled, transfer, write, fragment,
               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, levels - 1);
}

class SceneTextures {
    struct Resident {
        std::shared_ptr<const TextureImage> source;
        Image image;
        std::unique_ptr<Buffer> staging;
        bool used{};
    };
    using Key = std::array<const TextureImage *, 3>;
    struct Entry {
        VkDescriptorSet set{};
        bool used{};
    };
    std::unordered_map<const TextureImage *, Resident> textures;
    std::map<Key, Entry> materials;
    unsigned usedSets{};

    static Key key(const Material &m) { return {m.albedoMap.get(), m.normalMap.get(), m.ormMap.get()}; }

    void pin(VkPhysicalDevice adapter, VkDevice device, VkCommandBuffer cmd,
             const std::shared_ptr<const TextureImage> &source) {
        auto [it, inserted] = textures.try_emplace(source.get());
        auto &item = it->second;
        item.used = true;
        if (!inserted) return;
        item.source = source;
        const VkExtent2D size{source->width, source->height};
        const auto format = source->floating() ? hdrFormat
                            : source->srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
        // Device selection requires filtered float blits for HDR skin.
        auto levels = std::bit_width(std::max(size.width, size.height));
        if (!source->floating()) {
            VkFormatProperties caps{};
            vkGetPhysicalDeviceFormatProperties(adapter, format, &caps);
            constexpr VkFormatFeatureFlags required = VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
            if ((caps.optimalTilingFeatures & required) != required) {
                levels = 1;
                std::clog << "[Vulkan] format " << format << " lacks linear blit, using one mip level\n";
            }
        }
        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(adapter, &properties);
        if (std::max(size.width, size.height) > properties.limits.maxImageDimension2D)
            throw std::invalid_argument("texture exceeds device image dimensions");
        VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (levels > 1) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        item.image.create(adapter, device, format, size, usage, VK_IMAGE_ASPECT_COLOR_BIT, levels);
        item.staging = std::make_unique<Buffer>();
        const auto pixels = source->bytes();
        item.staging->create(adapter, device, pixels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, pixels.data());
        uploadTexture(cmd, item.image, *item.staging, size, levels);
        if (source->floating())
            std::clog << "[Vulkan] texture VK_FORMAT_R32G32B32A32_SFLOAT " << size.width << 'x'
                      << size.height << " levels=" << levels << " bytes=" << pixels.size()
                      << " source_srgb=" << source->srgb << '\n';
    }

  public:
    // The previous submission has finished. Do not recycle a slot until all
    // this frame's draws (including shadow-only casters) have been seen.
    void beginFrame() {
        for (auto &[_, texture] : textures) {
            texture.staging.reset();
            texture.used = false;
        }
        for (auto &[_, entry] : materials) entry.used = false;
        usedSets = 0;
    }
    void use(VkPhysicalDevice adapter, VkDevice device, VkCommandBuffer cmd, const Material &m) {
        auto &entry = materials[key(m)];
        if (entry.used) return;
        if (++usedSets > Bindings::maxMaterials)
            throw std::length_error("too many distinct material texture sets in one frame");
        entry.used = true;
        if (m.albedoMap) pin(adapter, device, cmd, m.albedoMap);
        if (m.normalMap) pin(adapter, device, cmd, m.normalMap);
        if (m.ormMap) pin(adapter, device, cmd, m.ormMap);
    }
    void invalidate(Bindings &bindings) {
        for (auto &[_, entry] : materials) bindings.freeSets.push_back(entry.set);
        materials.clear();
    }
    template<class Update>
    void finish(Bindings &bindings, MaterialImages defaults, VkSampler repeat, VkSampler clamp, Update update) {
        std::erase_if(materials, [&](const auto &pair) {
            if (pair.second.used) return false;
            bindings.freeSets.push_back(pair.second.set);
            return true;
        });
        std::erase_if(textures, [](const auto &pair) { return !pair.second.used; });
        for (auto &[maps, entry] : materials) {
            if (entry.set) continue;
            auto images = defaults;
            for (unsigned i = 0; i < maps.size(); ++i) {
                if (auto *map = maps[i])
                    images[i] = {map->clamp ? clamp : repeat, textures.at(map).image.view,
                                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            }
            entry.set = bindings.allocate();
            update(entry.set, images);
        }
    }
    VkDescriptorSet descriptor(const Material &m) const { return materials.at(key(m)).set; }
    void account(VkDeviceSize &local, VkDeviceSize &total) const {
        for (auto &[_, item] : textures) {
            local += item.image.allocated;
            total += item.image.allocated + (item.staging ? item.staging->allocated : 0);
        }
    }
};
} // namespace omg::scene_detail
