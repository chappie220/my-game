#pragma once
#include "engine/renderer/render_graph.hpp"
#include "scene_pipeline.hpp"
#include <memory>

namespace omg::scene_detail {
constexpr VkExtent2D shadowExtent{OMG_SHADOW_SIZE, OMG_SHADOW_SIZE};

// One allocation per compiled slot. The device waits for all previous uses
// before resize. Keep fixed-size images across window changes.
class TransientImages {
    const RenderGraph plan = makeSceneGraph(false);
    std::vector<std::unique_ptr<Image>> slots;

  public:
    const Image &get(RenderResource id) const { return *slots.at(plan.lifetime(id).slot); }
    VkDeviceSize bytes() const {
        VkDeviceSize result{};
        for (const auto &image : slots)
            if (image)
                result += image->allocated;
        return result;
    }
    void resize(VkPhysicalDevice adapter, VkDevice device, VkExtent2D extent) {
        std::vector<std::unique_ptr<Image>> next(sceneResources.size());
        for (auto desc : sceneResources) {
            if (desc.image == GraphImage::Display)
                continue;
            const auto slot = plan.lifetime(desc.resource).slot;
            if (next.at(slot))
                continue;
            const bool shadow = desc.image == GraphImage::ShadowDepth;
            const bool hdr = desc.image == GraphImage::WindowHdr;
            if (shadow && !slots.empty())
                continue;
            auto &image = next[slot];
            image = std::make_unique<Image>();
            VkImageUsageFlags usage =
                hdr ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
            // D32 is also read by the optional depth-aware tone pass.
            usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
            image->create(adapter, device, hdr ? hdrFormat : VK_FORMAT_D32_SFLOAT,
                          shadow ? shadowExtent : extent, usage,
                          hdr ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT);
        }
        if (!slots.empty()) {
            auto slot = plan.lifetime(ShadowMap).slot;
            next[slot] = std::move(slots[slot]);
        }
        slots.swap(next);
        std::clog << "[Vulkan] HDR + skin specular MRT VK_FORMAT_R32G32B32A32_SFLOAT "
                  << extent.width << 'x' << extent.height << '\n';
    }
};
} // namespace omg::scene_detail
