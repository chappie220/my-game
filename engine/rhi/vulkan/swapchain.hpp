#pragma once

#include "context.hpp"

namespace omg::vk {
struct Swapchain {
    explicit Swapchain(Context& owner) : ctx(owner) {}
    Swapchain(const Swapchain&) = delete;
    Swapchain& operator=(const Swapchain&) = delete;
    ~Swapchain();

    bool create();
    Context& ctx;
    VkSwapchainKHR chain{};
    VkFormat format{};
    VkExtent2D extent{};
    bool readable{};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    // A semaphore can be reused once the same presented image is acquired again.
    std::vector<VkSemaphore> finished;
};
}
