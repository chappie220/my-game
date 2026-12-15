#pragma once

#include "engine/renderer/frame.hpp"
#include "engine/rhi/device.hpp"
#include <memory>
#include <vulkan/vulkan.h>

namespace omg {
class SceneGpu {
  public:
    SceneGpu(VkPhysicalDevice adapter, VkDevice device, VkFormat color, VkExtent2D extent,
             float textureAnisotropy);
    ~SceneGpu();
    // The owner waits for all submissions before resizing.
    void resize(VkExtent2D extent);
    void record(VkCommandBuffer commands, VkImageView target, const Frame &frame, VkQueryPool timestamps,
                RenderStats &stats);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace omg
