#include "engine/rhi/device.hpp"
#include "context.hpp"
#include "readback.hpp"
#include "scene_gpu.hpp"
#include "scene_resources.hpp"
#include "swapchain.hpp"

#include <array>
#include <chrono>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace omg {
namespace {
void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                VkPipelineStageFlags src, VkPipelineStageFlags dst, VkAccessFlags sourceAccess,
                VkAccessFlags destinationAccess) {
    scene_detail::transition(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, from, to, src, sourceAccess, dst,
                             destinationAccess);
}
} // namespace

struct Device::State {
    vk::Context ctx;
    std::unique_ptr<vk::Swapchain> swap;
    // With one fence-protected submission in flight a single device-local
    // attachment is sufficient when no presentation queue consumes it.
    std::unique_ptr<scene_detail::Image> offscreen;
    VkExtent2D extent{};
    std::unique_ptr<SceneGpu> scene;
    VkFormat sceneFormat = VK_FORMAT_UNDEFINED;
    VkCommandPool pool{};
    VkCommandBuffer commands{};
    VkSemaphore acquired{};
    VkFence fence{};
    VkQueryPool timestamps{};
    bool hasSample{};
    bool dirty{true};
    RenderStats stats;
    bool sceneSample{}, failed{};
    std::filesystem::path capture;

    ~State() {
        if (!ctx.device)
            return;
        vkDeviceWaitIdle(ctx.device);
        scene.reset();
        swap.reset();
        offscreen.reset();
        vkDestroyQueryPool(ctx.device, timestamps, nullptr);
        vkDestroyFence(ctx.device, fence, nullptr);
        vkDestroySemaphore(ctx.device, acquired, nullptr);
        vkDestroyCommandPool(ctx.device, pool, nullptr);
    }

    void initialize(SDL_Window *window, bool validation, Presentation output) {
        ctx.initialize(window, validation, output == Presentation::Window);
        VkCommandPoolCreateInfo commandPool{};
        commandPool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        commandPool.queueFamilyIndex = ctx.graphicsFamily;
        vk::check(vkCreateCommandPool(ctx.device, &commandPool, nullptr, &pool), "create command pool");
        VkCommandBufferAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocation.commandBufferCount = 1;
        allocation.commandPool = pool;
        allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        vk::check(vkAllocateCommandBuffers(ctx.device, &allocation, &commands), "allocate command buffer");
        if (ctx.surface) {
            VkSemaphoreCreateInfo semaphore{};
            semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            vk::check(vkCreateSemaphore(ctx.device, &semaphore, nullptr, &acquired),
                      "create acquire semaphore");
        }
        VkFenceCreateInfo sync{};
        sync.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        sync.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vk::check(vkCreateFence(ctx.device, &sync, nullptr, &fence), "create submission fence");
        if (ctx.timestampBits) {
            VkQueryPoolCreateInfo query{};
            query.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
            query.queryType = VK_QUERY_TYPE_TIMESTAMP;
            query.queryCount = 8;
            vk::check(vkCreateQueryPool(ctx.device, &query, nullptr, &timestamps), "create timestamp pool");
        }
    }

    bool rebuild() {
        vk::check(vkDeviceWaitIdle(ctx.device), "wait for output rebuild");
        const auto start = std::chrono::steady_clock::now();
        VkFormat format;
        if (ctx.surface) {
            swap.reset();
            auto next = std::make_unique<vk::Swapchain>(ctx);
            if (!next->create())
                return false;
            extent = next->extent;
            format = next->format;
            swap = std::move(next);
        } else {
            int w{}, h{};
            if (!SDL_GetWindowSizeInPixels(ctx.window, &w, &h))
                throw std::runtime_error(SDL_GetError());
            if (w <= 0 || h <= 0)
                return false;
            extent = {static_cast<uint32_t>(w), static_cast<uint32_t>(h)};
            format = VK_FORMAT_R8G8B8A8_SRGB;
            constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                                VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            VkImageFormatProperties support{};
            vk::check(vkGetPhysicalDeviceImageFormatProperties(ctx.physical, format, VK_IMAGE_TYPE_2D,
                      VK_IMAGE_TILING_OPTIMAL, usage, 0, &support), "check offscreen format");
            if (extent.width > support.maxExtent.width || extent.height > support.maxExtent.height ||
                extent.width > ctx.properties.limits.maxFramebufferWidth ||
                extent.height > ctx.properties.limits.maxFramebufferHeight)
                throw std::invalid_argument("offscreen extent exceeds device limits");
            offscreen = std::make_unique<scene_detail::Image>();
            offscreen->create(ctx.physical, ctx.device, format, extent, usage, VK_IMAGE_ASPECT_COLOR_BIT);
            std::clog << "[Vulkan] offscreen " << extent.width << 'x' << extent.height
                      << " target_bytes=" << offscreen->allocated << '\n';
        }
        if (scene && sceneFormat == format) {
            scene->resize(extent);
        } else {
            scene = std::make_unique<SceneGpu>(ctx.physical, ctx.device, format, extent, ctx.textureAnisotropy);
            sceneFormat = format;
        }
        dirty = false;
        const auto elapsed =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
        std::clog << (ctx.surface ? "[Vulkan] swapchain" : "[Vulkan] offscreen")
                  << " setup CPU wall ms=" << elapsed.count() << '\n';
        return true;
    }

    void finishPrevious() {
        vk::check(vkWaitForFences(ctx.device, 1, &fence, VK_TRUE, UINT64_MAX), "wait for submission");
        if (timestamps && hasSample) {
            std::array<uint64_t, 8> times{};
            vk::check(vkGetQueryPoolResults(ctx.device, timestamps, 0, sceneSample ? 8 : 2, sizeof(times),
                                            times.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT),
                      "read GPU timestamps");
            const auto mask = UINT64_MAX >> (64 - ctx.timestampBits);
            const auto ms = [&](unsigned i) {
                return static_cast<double>((times[i + 1] - times[i]) & mask) *
                       ctx.properties.limits.timestampPeriod / 1e6;
            };
            stats.gpuMs = ms(0);
            stats.shadowMs = sceneSample ? ms(2) : -1;
            stats.opaqueMs = sceneSample ? ms(4) : -1;
            stats.transferMs = sceneSample ? ms(6) : -1;
            hasSample = false;
        }
    }

    bool draw(const Frame &frame) {
        if (SDL_GetWindowFlags(ctx.window) & SDL_WINDOW_MINIMIZED) {
            dirty = true;
            return false;
        }
        if (dirty && !rebuild())
            return false;
        finishPrevious();
        uint32_t index{};
        if (swap) {
            // A finite timeout permits the event loop to process closure on occluded surfaces.
            const auto acquire =
                vkAcquireNextImageKHR(ctx.device, swap->chain, 100'000'000, acquired, VK_NULL_HANDLE, &index);
            if (acquire == VK_ERROR_OUT_OF_DATE_KHR) {
                dirty = true;
                return false;
            }
            if (acquire == VK_TIMEOUT || acquire == VK_NOT_READY)
                return false;
            if (acquire == VK_SUBOPTIMAL_KHR)
                dirty = true;
            else
                vk::check(acquire, "acquire image");
        }

        vk::Readback readback(ctx);
        if (!capture.empty()) {
            if (swap && !swap->readable)
                throw std::runtime_error("Surface does not support frame readback");
            readback.allocate(extent);
        }
        vk::check(vkResetCommandPool(ctx.device, pool, 0), "reset command pool");
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk::check(vkBeginCommandBuffer(commands, &begin), "begin frame");
        if (timestamps) {
            vkCmdResetQueryPool(commands, timestamps, 0, 8);
            vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timestamps, 0);
        }
        auto image = swap ? swap->images[index] : offscreen->handle;
        auto view = swap ? swap->views[index] : offscreen->view;
        transition(commands, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
        scene->record(commands, view, frame, timestamps, stats);
        sceneSample = !frame.triangle();
        if (timestamps)
            vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, 1);
        if (readback.buffer) {
            transition(commands, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                       VK_ACCESS_TRANSFER_READ_BIT);
            readback.copy(commands, image, extent);
        }
        if (swap) {
            if (readback.buffer)
                transition(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0);
            else
                transition(commands, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                           VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                           VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0);
        }
        vk::check(vkEndCommandBuffer(commands), "end frame");
        vk::check(vkResetFences(ctx.device, 1, &fence), "reset submission fence");
        VkCommandBufferSubmitInfo cmd{};
        cmd.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
        cmd.commandBuffer = commands;
        VkSubmitInfo2 submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
        submit.commandBufferInfoCount = 1;
        submit.pCommandBufferInfos = &cmd;
        VkSemaphoreSubmitInfo wait{}, signal{};
        if (swap) {
            wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
            wait.semaphore = acquired;
            wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            signal.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
            signal.semaphore = swap->finished[index];
            signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            submit.waitSemaphoreInfoCount = submit.signalSemaphoreInfoCount = 1;
            submit.pWaitSemaphoreInfos = &wait;
            submit.pSignalSemaphoreInfos = &signal;
        }
        const auto start = std::chrono::steady_clock::now();
        vk::check(vkQueueSubmit2(ctx.graphics, 1, &submit, fence), "submit frame");
        stats.submitMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        hasSample = timestamps != VK_NULL_HANDLE;
        if (readback.buffer)
            vk::check(vkWaitForFences(ctx.device, 1, &fence, VK_TRUE, UINT64_MAX), "wait for readback");

        if (swap) {
            VkPresentInfoKHR present{};
            present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            present.waitSemaphoreCount = 1;
            present.pWaitSemaphores = &swap->finished[index];
            present.swapchainCount = 1;
            present.pSwapchains = &swap->chain;
            present.pImageIndices = &index;
            const auto result = vkQueuePresentKHR(ctx.present, &present);
            if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR)
                dirty = true;
            else
                vk::check(result, "present image");
            if (result == VK_ERROR_OUT_OF_DATE_KHR)
                return false;
        }
        if (readback.buffer) {
            readback.save(capture, sceneFormat, extent);
            capture.clear();
        }
        return true;
    }
};

Device::Device(SDL_Window *window, bool validation, Presentation output)
    : state_(std::make_unique<State>()) {
    state_->initialize(window, validation, output);
}
Device::~Device() = default;
bool Device::draw(const Frame &frame) {
    if (state_->failed)
        throw std::logic_error("cannot reuse a failed device");
    try {
        return state_->draw(frame);
    } catch (...) {
        // An acquired semaphore or reset fence may no longer be reusable.
        state_->failed = true;
        throw;
    }
}
void Device::resize() { state_->dirty = true; }
void Device::captureNext(std::filesystem::path path) { state_->capture = std::move(path); }
double Device::gpuMilliseconds() const { return state_->stats.gpuMs; }
RenderStats Device::stats() const { return state_->stats; }
unsigned Device::validationErrors() { return vk::validationErrorCount.load(); }
} // namespace omg
