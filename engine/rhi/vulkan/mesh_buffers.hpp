#pragma once

#include "engine/rhi/mesh_ranges.hpp"
#include "mesh_upload.hpp"
#include <algorithm>
#include <memory>
#include <vector>

namespace omg::scene_detail {
inline constexpr VkBufferUsageFlags geometryUsage =
    VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;

struct GeometryPage {
    Buffer storage;
    MeshRanges ranges;
};

// A walking facade can make dozens of small immutable parts visible together.
// Keep the number of pages and the search bounded. Oversized and overflow
// meshes retain the dedicated path used by other views.
class WalkingGeometry {
    std::vector<std::unique_ptr<GeometryPage>> pages;
    static constexpr std::size_t maxPages = 128;

  public:
    GeometryPage *place(VkPhysicalDevice adapter, VkDevice device, VkDeviceSize bytes,
                        VkDeviceSize &offset) {
        if (bytes > MeshRanges::capacity / 2)
            return nullptr;
        for (auto &p : pages)
            if (auto slot = p->ranges.reserve(bytes)) {
                offset = *slot;
                return p.get();
            }
        if (pages.size() == maxPages)
            return nullptr;
        auto p = std::make_unique<GeometryPage>();
        p->storage.create(adapter, device, MeshRanges::capacity, geometryUsage, nullptr, true);
        offset = p->ranges.reserve(bytes).value();
        pages.push_back(std::move(p));
        return pages.back().get();
    }

    // Called after retiring unused slices. Never cache empty pages, and
    // count the allocation once even when many door parts share it.
    [[nodiscard]] VkDeviceSize collect() {
        std::erase_if(pages, [](const auto &p) { return p->ranges.empty(); });
        VkDeviceSize bytes = 0;
        for (const auto &p : pages)
            bytes += p->storage.allocated;
        return bytes;
    }
};

struct MeshBuffers {
    bool used{};
    Buffer geometry;
    GeometryPage *shared{}; // Stable until this mesh retires after the submission fence.
    VkDeviceSize offset{}, indexOffset{};
    std::uint32_t count{};
    std::shared_ptr<const Mesh> source;

    static constexpr VkDeviceSize page = 26 * 1024;
    bool pooled{};

    VkBuffer handle() const { return shared ? shared->storage.handle : geometry.handle; }

    VkDeviceSize skinOffset() const { return offset + indexOffset + count * sizeof(std::uint32_t); }

    void releaseSlice() {
        if (shared) {
            shared->ranges.release(static_cast<std::uint32_t>(offset));
            shared = nullptr;
            offset = 0;
        }
    }

    void write(VkPhysicalDevice adapter, VkDevice device, VkCommandBuffer cmd,
               std::shared_ptr<const Mesh> mesh, Buffer *upload, MeshUpload &transfers,
               WalkingGeometry *walking) {
        source = std::move(mesh);
        if (!source || source->vertices.empty() || source->indices.empty() ||
            source->indices.size() > std::numeric_limits<std::uint32_t>::max() ||
            std::ranges::any_of(source->indices,
                                [this](auto index) { return index >= source->vertices.size(); }))
            throw std::invalid_argument("invalid indexed mesh");
        count = static_cast<std::uint32_t>(source->indices.size());
        indexOffset = source->vertices.size() * sizeof(Vertex);
        const auto bytes = indexOffset + count * sizeof(std::uint32_t) + source->skin.size() * sizeof(SkinVertex);
        if (upload && bytes > page)
            throw std::length_error("stream page exceeded");
        pooled = upload != nullptr;
        const auto size = pooled ? page : bytes;
        if (walking && !pooled)
            shared = walking->place(adapter, device, bytes, offset);
        if (!shared && !geometry.handle)
            geometry.create(adapter, device, size, geometryUsage, nullptr, true);
        if (!pooled) {
            transfers.write(adapter, device, cmd, handle(), *source, offset);
            return;
        }
        // Only ordinary terrain meshes enter the fixed-page pool.
        if (!upload->handle)
            upload->create(adapter, device, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(upload->mapped, source->vertices.data(), indexOffset);
        std::memcpy(static_cast<std::byte *>(upload->mapped) + indexOffset, source->indices.data(),
                    count * sizeof(std::uint32_t));
        const VkBufferCopy copy{0, 0, bytes};
        vkCmdCopyBuffer(cmd, upload->handle, geometry.handle, 1, &copy);
    }
};
} // namespace omg::scene_detail
