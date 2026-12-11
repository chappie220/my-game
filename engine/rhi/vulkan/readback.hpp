#pragma once
#include "context.hpp"
#include <filesystem>

namespace omg::vk {
struct Readback {
    explicit Readback(Context& owner) : ctx(owner) {}
    Readback(const Readback&) = delete;
    Readback& operator=(const Readback&) = delete;
    ~Readback();
    void allocate(VkExtent2D extent);
    void copy(VkCommandBuffer cmd, VkImage image, VkExtent2D extent) const;
    void save(const std::filesystem::path& path, VkFormat format, VkExtent2D extent) const;
    Context& ctx;
    VkBuffer buffer{};
    VkDeviceMemory memory{};
};
}
