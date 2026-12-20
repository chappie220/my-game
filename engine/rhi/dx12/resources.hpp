#pragma once
#include "backend.hpp"
#include "engine/rhi/mesh_ranges.hpp"
#include <unordered_map>
#include <bit>
#include "mip.hpp"

namespace omg::dx {
struct Uploads {
    ID3D12Device *device;
    std::vector<Resource> staging;
    Resource &next(UINT64 size) {
        return staging.emplace_back(buffer(device, size, D3D12_HEAP_TYPE_UPLOAD));
    }
    Resource texture(Commands *cmd, const TextureImage &src) {
        const auto format = src.floating() ? hdr : src.srgb ? display : DXGI_FORMAT_R8G8B8A8_UNORM;
        const auto levels = UINT16(std::bit_width(std::max(src.width, src.height)));
        D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, src.width, src.height,
                                 1, levels, format, {1,0}};
        Image image{allocate(device, desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST),
                    D3D12_RESOURCE_STATE_COPY_DEST};
        UINT64 size{};
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(levels);
        device->GetCopyableFootprints(&desc, 0, levels, 0, layouts.data(), nullptr, nullptr, &size);
        auto *upload = next(size).Get();
        {
            Mapping map(upload);
            TextureImage mip;
            for (UINT i = 0; i < levels; ++i) {
                if (i) mip = downsample(i == 1 ? src : mip);
                const auto &level = i ? mip : src;
                const auto row = level.bytes().size() / level.height;
                auto *base = map.data + layouts[i].Offset;
                for (UINT y = 0; y < level.height; ++y)
                    std::memcpy(base + SIZE_T(y) * layouts[i].Footprint.RowPitch,
                                level.bytes().data() + row * y, row);
            }
        }
        D3D12_TEXTURE_COPY_LOCATION source{upload, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        D3D12_TEXTURE_COPY_LOCATION dst{image.resource.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        for (UINT i = 0; i < levels; ++i) {
            source.PlacedFootprint = layouts[i];
            dst.SubresourceIndex = i;
            cmd->CopyTextureRegion(&dst, 0, 0, 0, &source, nullptr);
        }
        image.transition(cmd, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        return image.resource;
    }
};

class Geometry {
    using Ranges = scene_detail::MeshRanges;
    struct Page {
        Image storage;
        Ranges ranges;
        bool shared;
    };
    struct Slice {
        std::shared_ptr<const Mesh> owner;
        Page *page;
        UINT offset;
        D3D12_VERTEX_BUFFER_VIEW vertices;
        D3D12_INDEX_BUFFER_VIEW indices;
        bool used;
    };
    std::unordered_map<const Mesh *, Slice> meshes;
    std::vector<std::unique_ptr<Page>> pages;
  public:
    void begin() {
        // D3D12 buffers decay to COMMON after ExecuteCommandLists completes.
        for (auto &page : pages) page->storage.state = D3D12_RESOURCE_STATE_COMMON;
        for (auto &[_, slice] : meshes) slice.used = false;
    }
    void pin(Commands *cmd, Uploads &uploads, const std::shared_ptr<const Mesh> &mesh, RenderStats &stats) {
        auto [it, inserted] = meshes.try_emplace(mesh.get());
        auto &slice = it->second;
        slice.used = true;
        if (!inserted) return;
        const auto startTime = Clock::now();
        if (!mesh || mesh->vertices.empty() || mesh->indices.empty() ||
            mesh->vertices.size() > UINT_MAX / sizeof(Vertex) || mesh->indices.size() > UINT_MAX / sizeof(UINT) ||
            std::ranges::any_of(mesh->indices, [&](auto i) { return i >= mesh->vertices.size(); }))
            throw std::invalid_argument("invalid indexed mesh");
        const auto vb = UINT(mesh->vertices.size() * sizeof(Vertex));
        const auto ib = UINT(mesh->indices.size() * sizeof(UINT));
        const auto weights = mesh->skin.size() * sizeof(SkinVertex);
        const UINT64 size = UINT64(vb) + ib + weights;
        const bool shared = size <= Ranges::capacity;
        if (shared) {
            for (auto &page : pages) {
                if (!page->shared) continue;
                if (auto offset = page->ranges.reserve(size)) {
                    slice.page = page.get();
                    slice.offset = *offset;
                    break;
                }
            }
        }
        if (!slice.page) {
            auto &page = pages.emplace_back(std::make_unique<Page>());
            page->storage = {buffer(uploads.device, shared ? Ranges::capacity : size, D3D12_HEAP_TYPE_DEFAULT),
                             D3D12_RESOURCE_STATE_COMMON};
            page->shared = shared;
            slice.page = page.get();
            // Dedicated pages use a single occupancy marker.
            slice.offset = page->ranges.reserve(shared ? size : 4).value();
        }
        slice.owner = mesh;
        auto &dst = slice.page->storage;
        dst.transition(cmd, D3D12_RESOURCE_STATE_COPY_DEST);
        auto *upload = uploads.next(size).Get();
        {
            Mapping map(upload);
            std::memcpy(map.data, mesh->vertices.data(), vb);
            std::memcpy(map.data + vb, mesh->indices.data(), ib);
            if (weights) {
                std::memcpy(map.data + UINT64(vb) + ib, mesh->skin.data(), weights);
                stats.skinUploadBytes += vb + weights;
            }
        }
        cmd->CopyBufferRegion(dst.resource.Get(), slice.offset, upload, 0, size);
        auto start = dst.resource->GetGPUVirtualAddress() + slice.offset;
        slice.vertices = {start, vb, sizeof(Vertex)};
        slice.indices = {start + vb, ib, DXGI_FORMAT_R32_UINT};
        ++stats.uploads;
        stats.uploadMs += std::chrono::duration<double, std::milli>(Clock::now() - startTime).count();
    }
    void finish(Commands *cmd, ID3D12Device *device, RenderStats &stats) {
        std::erase_if(meshes, [](const auto &entry) {
            auto &slice = entry.second;
            if (slice.used) return false;
            slice.page->ranges.release(slice.offset);
            return true;
        });
        std::erase_if(pages, [](const auto &page) { return page->ranges.empty(); });
        for (auto &page : pages) {
            page->storage.transition(cmd, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
                                           D3D12_RESOURCE_STATE_INDEX_BUFFER);
            stats.meshBytes += bytes(device, page->storage.resource.Get());
        }
    }
    void bind(Commands *cmd, const Mesh *mesh) const {
        auto &slice = meshes.at(mesh);
        cmd->IASetVertexBuffers(0, 1, &slice.vertices);
        if (!mesh->skin.empty()) {
            const D3D12_VERTEX_BUFFER_VIEW skin{
                slice.indices.BufferLocation + slice.indices.SizeInBytes,
                UINT(mesh->skin.size() * sizeof(SkinVertex)), sizeof(SkinVertex)};
            cmd->IASetVertexBuffers(2, 1, &skin);
        }
        cmd->IASetIndexBuffer(&slice.indices);
    }
};

class Materials {
    using Key = std::array<const TextureImage *, 3>;
    static Key key(const Material &m) { return {m.albedoMap.get(), m.normalMap.get(), m.ormMap.get()}; }
    struct Entry {
        std::shared_ptr<const TextureImage> owner;
        Resource image;
        bool used{};
    };
    std::unordered_map<const TextureImage *, Entry> textures;
    std::map<Key, UINT> sets;
    Resource tile[3];
    Heap views, samplers;
    static constexpr UINT capacity = 129; // default + 128 custom material tuples

    void defaults(Commands *cmd, Uploads &uploads) {
        TextureImage color{32,32,true,false,std::vector<std::uint8_t>(4096,255)};
        TextureImage normal{32,32,false,false,std::vector<std::uint8_t>(4096,255)};
        for (UINT y = 0; y < 32; ++y) {
            for (UINT x = 0; x < 32; ++x) {
                UINT i = 4 * (32 * y + x);
                std::fill_n(color.rgba.data() + i, 3, x && y ? 252 : 190);
                normal.rgba[i] = x == 1 ? 96 : x == 31 ? 160 : 128;
                normal.rgba[i+1] = y == 1 ? 96 : y == 31 ? 160 : 128;
            }
        }
        tile[0] = uploads.texture(cmd, color);
        tile[1] = uploads.texture(cmd, normal);
        tile[2] = uploads.texture(cmd, {1,1,false,false,{255,255,255,0}});
    }
  public:
    explicit Materials(ID3D12Device *device) {
        views.create(device, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, capacity * 8, true);
        samplers.create(device, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, capacity * 8, true);
    }
    void begin() {
        sets.clear();
        sets.emplace(Key{}, 0);
        for (auto &[_, entry] : textures) entry.used = false;
    }
    void use(Commands *cmd, Uploads &uploads, const Material &m) {
        if (!sets.try_emplace(key(m), UINT(sets.size())).second) return;
        if (sets.size() > capacity) throw std::length_error("material descriptor capacity");
        for (const auto &map : {m.albedoMap, m.normalMap, m.ormMap}) {
            if (!map) continue;
            auto &entry = textures[map.get()];
            if (!entry.owner) {
                entry.owner = map;
                entry.image = uploads.texture(cmd, *map);
            }
            entry.used = true;
        }
    }
    void finish(Commands *cmd, Uploads &uploads, Targets &t, ID3D12Resource *overlay, UINT pixels, RenderStats &stats) {
        auto *device = uploads.device;
        if (!tile[0]) defaults(cmd, uploads);
        std::erase_if(textures, [](const auto &item) { return !item.second.used; });
        for (auto &[_, entry] : textures) stats.deviceLocalBytes += bytes(device, entry.image.Get());
        for (auto &map : tile) stats.deviceLocalBytes += bytes(device, map.Get());
        for (auto &[maps, set] : sets) {
            auto view = [&](UINT slot, ID3D12Resource *resource, bool point, D3D12_TEXTURE_ADDRESS_MODE mode,
                            DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN) {
                UINT index = set * 8 + slot - 1;
                D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
                srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srv.Texture2D.MipLevels = UINT_MAX;
                srv.Format = format;
                if (slot == 5) {
                    srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
                    srv.Format = DXGI_FORMAT_R32_TYPELESS;
                    srv.Buffer = {0, std::max(1u, pixels), 0, D3D12_BUFFER_SRV_FLAG_RAW};
                }
                device->CreateShaderResourceView(resource, format != DXGI_FORMAT_UNKNOWN || slot == 5 ? &srv : nullptr,
                                                 views.cpu(index));
                D3D12_SAMPLER_DESC sampler{};
                sampler.Filter = point ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
                sampler.AddressU = sampler.AddressV = sampler.AddressW = mode;
                sampler.MaxAnisotropy = 1;
                sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
                sampler.MaxLOD = D3D12_FLOAT32_MAX;
                std::fill_n(sampler.BorderColor, 4, 1.f);
                device->CreateSampler(&sampler, samplers.cpu(index));
            };
            constexpr UINT slots[]{1,3,7};
            for (UINT i = 0; i < 3; ++i)
                view(slots[i], maps[i] ? textures.at(maps[i]).image.Get() : tile[i].Get(), false,
                     maps[i] && maps[i]->clamp ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP);
            view(2, t.shadow.resource.Get(), true, D3D12_TEXTURE_ADDRESS_MODE_BORDER, DXGI_FORMAT_R32_FLOAT);
            view(4, t.color.resource.Get(), false, D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
            view(5, overlay, true, D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
            view(6, t.z.resource.Get(), true, D3D12_TEXTURE_ADDRESS_MODE_BORDER, DXGI_FORMAT_R32_FLOAT);
            view(8, t.specular.resource.Get(), true, D3D12_TEXTURE_ADDRESS_MODE_BORDER);
        }
        ID3D12DescriptorHeap *heaps[]{views.handle.Get(), samplers.handle.Get()};
        cmd->SetDescriptorHeaps(2, heaps);
    }
    void bind(Commands *cmd, const Material &m) const {
        auto offset = sets.at(key(m)) * 8;
        cmd->SetGraphicsRootDescriptorTable(3, views.gpu(offset));
        cmd->SetGraphicsRootDescriptorTable(4, samplers.gpu(offset));
    }
};
} // namespace omg::dx
