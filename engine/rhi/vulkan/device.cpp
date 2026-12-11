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
        vkDestroyQueryPool(ctx.device, timestamps, nullptr);
        vkDestroyFence(ctx.device, fence, nullptr);
        vkDestroySemaphore(ctx.device, acquired, nullptr);
        vkDestroyCommandPool(ctx.device, pool, nullptr);
    }

    void initialize(SDL_Window *window, bool validation) {
        ctx.initialize(window, validation);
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
        VkSemaphoreCreateInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        vk::check(vkCreateSemaphore(ctx.device, &semaphore, nullptr, &acquired),
                  "create acquire semaphore");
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
        vk::check(vkDeviceWaitIdle(ctx.device), "wait for swapchain rebuild");
        const auto start = std::chrono::steady_clock::now();
        swap.reset();
        auto next = std::make_unique<vk::Swapchain>(ctx);
        if (!next->create())
            return false;
        if (scene && sceneFormat == next->format) {
            scene->resize(next->extent);
        } else {
            scene = std::make_unique<SceneGpu>(ctx.physical, ctx.device, next->format, next->extent);
            sceneFormat = next->format;
        }
        swap = std::move(next);
        dirty = false;
        const auto elapsed =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
        std::clog << "[Vulkan] swapchain setup CPU wall ms=" << elapsed.count() << '\n';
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

        vk::Readback readback(ctx);
        if (!capture.empty()) {
            if (!swap->readable)
                throw std::runtime_error("Surface does not support frame readback");
            readback.allocate(swap->extent);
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
        auto image = swap->images[index];
        transition(commands, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
        scene->record(commands, swap->views[index], frame, timestamps, stats);
        sceneSample = !frame.triangle();
        if (timestamps)
            vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, 1);
        if (readback.buffer) {
            transition(commands, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                       VK_ACCESS_TRANSFER_READ_BIT);
            readback.copy(commands, image, swap->extent);
            transition(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0);
        } else {
            transition(commands, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0);
        }
        vk::check(vkEndCommandBuffer(commands), "end frame");
        vk::check(vkResetFences(ctx.device, 1, &fence), "reset submission fence");
        VkSemaphoreSubmitInfo wait{};
        wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        wait.semaphore = acquired;
        wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        auto signal = wait;
        signal.semaphore = swap->finished[index];
        signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        VkCommandBufferSubmitInfo cmd{};
        cmd.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
        cmd.commandBuffer = commands;
        VkSubmitInfo2 submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
        submit.waitSemaphoreInfoCount = submit.commandBufferInfoCount = submit.signalSemaphoreInfoCount = 1;
        submit.pWaitSemaphoreInfos = &wait;
        submit.pCommandBufferInfos = &cmd;
        submit.pSignalSemaphoreInfos = &signal;
        const auto start = std::chrono::steady_clock::now();
        vk::check(vkQueueSubmit2(ctx.graphics, 1, &submit, fence), "submit frame");
        stats.submitMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        hasSample = timestamps != VK_NULL_HANDLE;
        if (readback.buffer)
            vk::check(vkWaitForFences(ctx.device, 1, &fence, VK_TRUE, UINT64_MAX), "wait for readback");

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
        if (readback.buffer) {
            readback.save(capture, swap->format, swap->extent);
            capture.clear();
        }
        return true;
    }
};

Device::Device(SDL_Window *window, bool validation) : state_(std::make_unique<State>()) {
    state_->initialize(window, validation);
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
