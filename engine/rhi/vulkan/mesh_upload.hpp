#pragma once

#include "engine/renderer/mesh.hpp"
#include "scene_resources.hpp"
#include <algorithm>
#include <memory>
#include <span>

namespace omg::scene_detail {
// Staging for meshes which do not use the small terrain page pool.
// SceneGpu has one submission in flight. Chunks stay mapped and each
// recorded copy consumes a distinct slice until that submission completes.
class MeshUpload {
    static constexpr VkDeviceSize chunkSize = 4 * 1024 * 1024;
    static constexpr std::size_t hotChunks = 4;
    static constexpr std::size_t releasePerFrame = 8;
    std::vector<std::unique_ptr<Buffer>> chunks;
    VkDeviceSize cursor{};
    unsigned idle{};

  public:
    void beginFrame() {
        // Called only after the previous graphics fence. Amortize a cold
        // cover's frees and retire even the hot pages after a quiet interval.
        idle = cursor ? 0 : std::min(idle + 1, 30u);
        const auto keep = idle < 30 ? hotChunks : 0;
        if (chunks.size() > keep)
            chunks.resize(chunks.size() - std::min(chunks.size() - keep, releasePerFrame));
        cursor = 0;
    }

    void write(VkPhysicalDevice adapter, VkDevice device, VkCommandBuffer cmd, VkBuffer geometry,
               const Mesh &mesh, VkDeviceSize destination = 0) {
        static_assert(sizeof(Vertex) % 4 == 0);
        auto vertices = std::as_bytes(std::span(mesh.vertices));
        auto indices = std::as_bytes(std::span(mesh.indices));
        auto skin = std::as_bytes(std::span(mesh.skin));
        while (!vertices.empty() || !indices.empty() || !skin.empty()) {
            const auto index = cursor / chunkSize;
            const auto offset = cursor % chunkSize;
            if (index == chunks.size()) {
                auto buffer = std::make_unique<Buffer>();
                buffer->create(adapter, device, chunkSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                               nullptr, false, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
                chunks.push_back(std::move(buffer));
            }
            const auto &chunk = *chunks[index];
            auto *out = static_cast<std::byte *>(chunk.mapped) + offset;
            // A single resident slice stores vertices, indices, then the optional skin.
            VkDeviceSize size = 0;
            auto append = [&](auto &stream) {
                const auto n = std::min<VkDeviceSize>(stream.size(), chunkSize - offset - size);
                if (n) {
                    std::memcpy(out + size, stream.data(), n);
                    stream = stream.subspan(n);
                    size += n;
                }
            };
            append(vertices);
            append(indices);
            append(skin);
            const VkBufferCopy copy{offset, destination, size};
            vkCmdCopyBuffer(cmd, chunk.handle, geometry, 1, &copy);
            cursor += size;
            destination += size;
        }
    }

    [[nodiscard]] VkDeviceSize allocated() const {
        VkDeviceSize bytes = 0;
        for (const auto &chunk : chunks)
            bytes += chunk->allocated;
        return bytes;
    }
};
} // namespace omg::scene_detail
