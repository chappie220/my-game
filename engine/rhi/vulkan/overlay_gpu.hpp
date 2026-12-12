#pragma once
#include "engine/rhi/device.hpp"
#include "scene_bindings.hpp"
#include <bit>

namespace omg::scene_detail {
class OverlayGpu {
    std::unique_ptr<Buffer> storage_;
    std::shared_ptr<const Overlay> cached_;
    std::size_t capacity_{};
  public:
    VkDeviceSize bytes() const { return storage_ ? storage_->allocated : 0; }

    // Called only after the preceding frame's fence. The new descriptor
    // and coherent storage remain immutable until the next such fence.
    void prepare(VkPhysicalDevice adapter, Bindings &bindings, const std::shared_ptr<const Overlay> &src) {
        if (!src || src == cached_)
            return;
        std::size_t count{};
        for (auto &q : src->patches) {
            if (!q.width || !q.height || std::uint64_t(q.width) * q.height != q.pixels.size() ||
                q.pixels.size() > Overlay::maxPixels - count)
                throw std::invalid_argument("invalid overlay footprint");
            count += q.pixels.size();
        }
        if (count > capacity_) {
            auto next = std::make_unique<Buffer>();
            auto capacity = std::bit_ceil(count);
            auto size = capacity * sizeof(std::uint32_t);
            next->create(adapter, bindings.device, size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
            bindings.overlay(*next, size);
            capacity_ = capacity;
            storage_ = std::move(next);
        }
        std::size_t start{};
        for (auto &q : src->patches) {
            std::memcpy(static_cast<std::uint32_t *>(storage_->mapped) + start, q.pixels.data(),
                        q.pixels.size() * sizeof(std::uint32_t));
            start += q.pixels.size();
        }
        cached_ = src;
    }

    void record(VkCommandBuffer cmd, VkPipeline pipeline, VkPipelineLayout layout,
                VkExtent2D extent, RenderStats &stats) const {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        ObjectData data{};
        glm::vec2 size{extent.width, extent.height};
        unsigned start{};
        for (auto &q : cached_->patches) {
            if (q.x < extent.width && q.y < extent.height) {
                data.baseMetal = {glm::vec2(q.x, q.y) / size, glm::vec2(q.width, q.height) / size};
                // Pixel dimensions are exact below Overlay::maxPixels.
                data.factors.x = float(q.height);
                data.climate = {q.x, q.y, q.width, start};
                vkCmdPushConstants(cmd, layout, objectStages, 0, sizeof(data), &data);
                vkCmdDraw(cmd, 6, 1, 0, 0);
                ++stats.draws;
            }
            start += unsigned(q.pixels.size());
        }
    }
};
} // namespace omg::scene_detail
