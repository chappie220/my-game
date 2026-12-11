#include "swapchain.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace omg::vk {
bool Swapchain::create() {
    int width{}, height{};
    if (!SDL_GetWindowSizeInPixels(ctx.window, &width, &height)) throw std::runtime_error(SDL_GetError());
    if (width <= 0 || height <= 0 || (SDL_GetWindowFlags(ctx.window) & SDL_WINDOW_MINIMIZED)) return false;

    VkSurfaceCapabilitiesKHR caps{};
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(ctx.physical, ctx.surface, &caps), "surface capabilities");
    extent = caps.currentExtent;
    if (extent.width == std::numeric_limits<uint32_t>::max()) {
        extent.width = std::clamp(static_cast<uint32_t>(width), caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(static_cast<uint32_t>(height), caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (!extent.width || !extent.height) return false;
    const auto formats = enumerate<VkSurfaceFormatKHR>([&](auto* count, VkSurfaceFormatKHR* out) {
        return vkGetPhysicalDeviceSurfaceFormatsKHR(ctx.physical, ctx.surface, count, out);
    }, "read surface formats");
    auto choice = std::ranges::find_if(formats, [](auto f) {
        return (f.format == VK_FORMAT_B8G8R8A8_SRGB || f.format == VK_FORMAT_R8G8B8A8_SRGB ||
                f.format == VK_FORMAT_UNDEFINED) && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    });
    if (choice == formats.end()) throw std::runtime_error("sRGB swapchain format unavailable");
    format = choice->format == VK_FORMAT_UNDEFINED ? VK_FORMAT_B8G8R8A8_SRGB : choice->format;
    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = ctx.surface;
    info.minImageCount = caps.minImageCount + 1;
    if (caps.maxImageCount) info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
    info.imageFormat = format;
    info.imageColorSpace = choice->colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    readable = caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (readable) info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    std::array families{ctx.graphicsFamily, ctx.presentFamily};
    if (ctx.graphicsFamily != ctx.presentFamily) {
        info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        info.queueFamilyIndexCount = 2;
        info.pQueueFamilyIndices = families.data();
    }
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = static_cast<VkCompositeAlphaFlagBitsKHR>(1u << std::countr_zero(caps.supportedCompositeAlpha));
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    info.clipped = VK_TRUE;
    check(vkCreateSwapchainKHR(ctx.device, &info, nullptr, &chain), "create swapchain");
    images = enumerate<VkImage>([&](auto* count, VkImage* out) {
        return vkGetSwapchainImagesKHR(ctx.device, chain, count, out);
    }, "swapchain images");
    views.resize(images.size());
    finished.resize(images.size());
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (size_t i = 0; i < images.size(); ++i) {
        view.image = images[i];
        check(vkCreateImageView(ctx.device, &view, nullptr, &views[i]), "create swapchain view");
        check(vkCreateSemaphore(ctx.device, &semaphore, nullptr, &finished[i]), "create present semaphore");
    }
    std::clog << "[Vulkan] swapchain " << extent.width << 'x' << extent.height
              << ", images " << images.size() << '\n';
    return true;
}

Swapchain::~Swapchain() {
    for (auto view : views) vkDestroyImageView(ctx.device, view, nullptr);
    for (auto semaphore : finished) vkDestroySemaphore(ctx.device, semaphore, nullptr);
    if (chain) vkDestroySwapchainKHR(ctx.device, chain, nullptr);
}
}
