#include "readback.hpp"
#include <fstream>
#include <stdexcept>

namespace omg::vk {
void Readback::allocate(VkExtent2D extent) {
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = VkDeviceSize{extent.width} * extent.height * 4;
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    check(vkCreateBuffer(ctx.device, &info, nullptr, &buffer), "create readback buffer");
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(ctx.device, buffer, &requirements);
    VkPhysicalDeviceMemoryProperties types{};
    vkGetPhysicalDeviceMemoryProperties(ctx.physical, &types);
    // Prefer a CPU-cached mapping for repeated reads of tightly packed pixels.
    // Invalidation in save() also covers non-coherent memory types.
    uint32_t index = types.memoryTypeCount;
    for (uint32_t i = 0; i < types.memoryTypeCount; ++i) {
        auto flags = types.memoryTypes[i].propertyFlags;
        if (!(requirements.memoryTypeBits & (1u << i)) || !(flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
            continue;
        if (index == types.memoryTypeCount) index = i;
        if (flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) {
            index = i;
            break;
        }
    }
    if (index == types.memoryTypeCount) throw std::runtime_error("No host-visible memory for readback");
    VkMemoryAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = index;
    check(vkAllocateMemory(ctx.device, &allocation, nullptr, &memory), "allocate readback");
    check(vkBindBufferMemory(ctx.device, buffer, memory, 0), "bind readback");
}

void Readback::copy(VkCommandBuffer cmd, VkImage image, VkExtent2D extent) const {
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
    VkBufferMemoryBarrier host{};
    host.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    host.srcQueueFamilyIndex = host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    host.buffer = buffer;
    host.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 0, nullptr, 1, &host, 0, nullptr);
}

void Readback::save(const std::filesystem::path& path, VkFormat format, VkExtent2D extent) const {
    std::vector<char> row(size_t{extent.width} * 3);
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("Cannot open capture: " + path.string());
    out << "P6\n" << extent.width << ' ' << extent.height << "\n255\n";
    void* mapped{};
    check(vkMapMemory(ctx.device, memory, 0, VK_WHOLE_SIZE, 0, &mapped), "map readback");
    VkMappedMemoryRange range{};
    range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    range.memory = memory;
    range.size = VK_WHOLE_SIZE;
    auto result = vkInvalidateMappedMemoryRanges(ctx.device, 1, &range);
    if (result == VK_SUCCESS) {
        auto input = static_cast<const char*>(mapped);
        const size_t r = format == VK_FORMAT_B8G8R8A8_SRGB ? 2 : 0;
        for (uint32_t y = 0; y < extent.height; ++y) {
            for (size_t x = 0; x < extent.width; ++x, input += 4) {
                row[x * 3] = input[r];
                row[x * 3 + 1] = input[1];
                row[x * 3 + 2] = input[2 - r];
            }
            out.write(row.data(), static_cast<std::streamsize>(row.size()));
        }
    }
    vkUnmapMemory(ctx.device, memory);
    check(result, "invalidate readback memory");
    out.close();
    if (!out) throw std::runtime_error("Cannot write capture: " + path.string());
}
Readback::~Readback() {
    if (buffer) vkDestroyBuffer(ctx.device, buffer, nullptr);
    if (memory) vkFreeMemory(ctx.device, memory, nullptr);
}
}
