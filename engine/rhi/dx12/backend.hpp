#pragma once
#include "engine/rhi/device.hpp"
#include "engine/rhi/scene_data.hpp"
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <chrono>
#include <format>
#include <map>

namespace omg::dx {
using Microsoft::WRL::ComPtr;
using Resource = ComPtr<ID3D12Resource>;
using Commands = ID3D12GraphicsCommandList;
using Clock = std::chrono::steady_clock;
constexpr auto display = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
constexpr auto hdr = DXGI_FORMAT_R32G32B32A32_FLOAT;
constexpr auto depth = DXGI_FORMAT_D32_FLOAT;

inline void check(HRESULT hr, const char *operation) {
    if (FAILED(hr))
        throw std::runtime_error(std::format("DX12 {} failed (HRESULT {:#010x})", operation, UINT(hr)));
}

struct Heap {
    ComPtr<ID3D12DescriptorHeap> handle;
    UINT stride{};
    void create(ID3D12Device *device, D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count, bool visible = false) {
        D3D12_DESCRIPTOR_HEAP_DESC desc{type, count, visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE
                                                            : D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        check(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&handle)), "descriptor heap");
        stride = device->GetDescriptorHandleIncrementSize(type);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu(UINT i) const {
        return {handle->GetCPUDescriptorHandleForHeapStart().ptr + i * stride};
    }
    D3D12_GPU_DESCRIPTOR_HANDLE gpu(UINT i) const {
        return {handle->GetGPUDescriptorHandleForHeapStart().ptr + i * stride};
    }
};

inline Resource allocate(ID3D12Device *device, const D3D12_RESOURCE_DESC &desc,
                         D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state,
                         const D3D12_CLEAR_VALUE *clear = nullptr) {
    D3D12_HEAP_PROPERTIES heap{type};
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    Resource result;
    check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, clear,
                                         IID_PPV_ARGS(&result)), "allocate resource");
    return result;
}
inline Resource buffer(ID3D12Device *device, UINT64 bytes, D3D12_HEAP_TYPE type) {
    D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN,
                             {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    return allocate(device, desc, type, type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ
                                                                     : type == D3D12_HEAP_TYPE_DEFAULT ? D3D12_RESOURCE_STATE_COMMON
                                                                     : D3D12_RESOURCE_STATE_COPY_DEST);
}
inline UINT64 bytes(ID3D12Device *device, ID3D12Resource *resource) {
    const auto desc = resource->GetDesc();
    return device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
}
struct Mapping {
    ID3D12Resource *resource;
    std::byte *data{};
    explicit Mapping(ID3D12Resource *r, SIZE_T readBytes = 0) : resource(r) {
        D3D12_RANGE read{0, readBytes};
        check(r->Map(0, &read, reinterpret_cast<void **>(&data)), "map buffer");
    }
    Mapping(const Mapping &) = delete;
    ~Mapping() { resource->Unmap(0, nullptr); }
};
struct Image {
    Resource resource;
    D3D12_RESOURCE_STATES state{};
    void transition(Commands *cmd, D3D12_RESOURCE_STATES next) {
        if (state == next) return;
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, state, next};
        cmd->ResourceBarrier(1, &barrier);
        state = next;
    }
};

inline glm::vec4 clearColor(const Frame &frame) {
    if (frame.depthPost() && !frame.orthographic) return glm::vec4(0);
    return {frame.clear, frame.atmosphere.windPlanet.w > 0 || frame.fog.w > 0 ? 0.f : 1.f};
}

struct Targets {
    UINT width{}, height{};
    Heap rtv, dsv;
    Image shadow, z, color, specular;
    UINT64 localBytes{};
    void create(ID3D12Device *, UINT w, UINT h, const Frame &frame);
    void begin(Commands *, const Frame &, PassId, Image &output, UINT index);
};

struct PipelineKey {
    PassId pass;
    bool reverse{}, transition{}, cutout{}, fringe{}, interior{}, glass{}, walk{}, overlay{}, skinned{};
    auto operator<=>(const PipelineKey &) const = default;
};
class Pipelines {
    ID3D12Device *device;
    std::map<PipelineKey, ComPtr<ID3D12PipelineState>> cache;
    ComPtr<ID3D12PipelineState> create(PipelineKey key);
  public:
    ComPtr<ID3D12RootSignature> root;
    explicit Pipelines(ID3D12Device *);
    ID3D12PipelineState *get(PipelineKey key);
};

class Scene {
    struct Impl;
    std::unique_ptr<Impl> impl;
  public:
    explicit Scene(ID3D12Device *);
    ~Scene();
    void record(Commands *, const Frame &, Targets &, Image &, UINT, RenderStats &, ID3D12QueryHeap *);
};
} // namespace omg::dx
