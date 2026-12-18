#pragma once

#include "engine/platform/filesystem.hpp"
#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>

namespace omg::scene_detail {
inline constexpr VkFormat hdrFormat = VK_FORMAT_R32G32B32A32_SFLOAT;

inline void check(VkResult result, const char *operation) {
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + " (VkResult " + std::to_string(result) + ")");
}

inline std::uint32_t memoryType(VkPhysicalDevice adapter, std::uint32_t bits, VkMemoryPropertyFlags flags,
                                VkMemoryPropertyFlags preferred = 0) {
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(adapter, &properties);
    auto fallback = properties.memoryTypeCount;
    for (std::uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        const auto available = properties.memoryTypes[i].propertyFlags;
        if (!(bits & (1u << i)) || (available & flags) != flags)
            continue;
        if ((available & preferred) == preferred)
            return i;
        if (fallback == properties.memoryTypeCount)
            fallback = i;
    }
    if (fallback != properties.memoryTypeCount)
        return fallback;
    throw std::runtime_error("no compatible Vulkan memory type");
}

struct Buffer {
    Buffer() = default;
    Buffer(const Buffer &) = delete;
    VkDevice device{};
    VkBuffer handle{};
    VkDeviceMemory memory{};
    VkDeviceSize allocated{};
    void *mapped{};
    ~Buffer() {
        if (mapped)
            vkUnmapMemory(device, memory);
        if (handle)
            vkDestroyBuffer(device, handle, nullptr);
        if (memory)
            vkFreeMemory(device, memory, nullptr);
    }
    void create(VkPhysicalDevice adapter, VkDevice dev, VkDeviceSize bytes, VkBufferUsageFlags usage,
                const void *data = nullptr, bool local = false, VkMemoryPropertyFlags preferred = 0) {
        device = dev;
        VkBufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size = bytes;
        info.usage = usage;
        check(vkCreateBuffer(dev, &info, nullptr, &handle), "create scene buffer");
        VkMemoryRequirements requirements;
        vkGetBufferMemoryRequirements(dev, handle, &requirements);
        VkMemoryAllocateInfo alloc{};
        alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocated = alloc.allocationSize = requirements.size;
        const auto required =
            local ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
                  : VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        alloc.memoryTypeIndex = memoryType(adapter, requirements.memoryTypeBits, required, preferred);
        check(vkAllocateMemory(dev, &alloc, nullptr, &memory), "allocate scene buffer");
        check(vkBindBufferMemory(dev, handle, memory, 0), "bind scene buffer");
        if (local)
            return;
        check(vkMapMemory(dev, memory, 0, bytes, 0, &mapped), "map scene buffer");
        if (data)
            std::memcpy(mapped, data, bytes);
    }
};

struct Image {
    Image() = default;
    Image(const Image &) = delete;
    VkDevice device{};
    VkImage handle{};
    VkDeviceMemory memory{};
    VkDeviceSize allocated{};
    VkImageView view{};
    void create(VkPhysicalDevice adapter, VkDevice dev, VkFormat format, VkExtent2D size,
                VkImageUsageFlags usage, VkImageAspectFlags aspect, std::uint32_t mipLevels = 1) {
        device = dev;
        VkImageCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {size.width, size.height, 1};
        info.mipLevels = mipLevels;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = usage;
        check(vkCreateImage(dev, &info, nullptr, &handle), "create scene image");
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(dev, handle, &req);
        VkMemoryAllocateInfo alloc{};
        alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocated = alloc.allocationSize = req.size;
        alloc.memoryTypeIndex =
            memoryType(adapter, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(dev, &alloc, nullptr, &memory), "allocate scene image");
        check(vkBindImageMemory(dev, handle, memory, 0), "bind scene image");
        VkImageViewCreateInfo vi{};
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = handle;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = format;
        vi.subresourceRange = {aspect, 0, mipLevels, 0, 1};
        check(vkCreateImageView(dev, &vi, nullptr, &view), "create scene image view");
    }
    ~Image() {
        if (view)
            vkDestroyImageView(device, view, nullptr);
        if (handle)
            vkDestroyImage(device, handle, nullptr);
        if (memory)
            vkFreeMemory(device, memory, nullptr);
    }
};

inline void transition(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect,
                       VkImageLayout oldLayout, VkImageLayout newLayout, VkPipelineStageFlags2 srcStage,
                       VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess,
                       std::uint32_t baseMip = 0, std::uint32_t mipCount = 1) {
    VkImageMemoryBarrier2 b{};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    b.srcStageMask = srcStage;
    b.dstStageMask = dstStage;
    b.srcAccessMask = srcAccess;
    b.dstAccessMask = dstAccess;
    b.oldLayout = oldLayout;
    b.newLayout = newLayout;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {aspect, baseMip, mipCount, 0, 1};
    VkDependencyInfo deps{};
    deps.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    deps.imageMemoryBarrierCount = 1;
    deps.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &deps);
}

struct Shader {
    VkDevice device;
    VkShaderModule module{};
    Shader(VkDevice dev, const char *filename) : device(dev) {
        const auto path = assetPath("shaders") / filename;
        std::ifstream stream(path, std::ios::binary | std::ios::ate);
        auto size = stream.tellg();
        if (size <= 0 || size % 4)
            throw std::runtime_error("invalid SPIR-V: " + path.string());
        std::vector<std::uint32_t> code(static_cast<std::size_t>(size) / 4);
        stream.seekg(0);
        if (!stream.read(reinterpret_cast<char *>(code.data()), size))
            throw std::runtime_error("cannot read " + path.string());
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = code.size() * 4;
        info.pCode = code.data();
        check(vkCreateShaderModule(dev, &info, nullptr, &module), "create shader module");
    }
    Shader(const Shader &) = delete;
    ~Shader() { vkDestroyShaderModule(device, module, nullptr); }
};
} // namespace omg::scene_detail
