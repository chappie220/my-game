#include "backend.hpp"
#include <SDL3/SDL.h>
#include <d3d12sdklayers.h>
#include <atomic>
#include <fstream>
#include <png.h>
#include <iostream>

namespace omg {
using namespace dx;
namespace {
std::atomic_uint errors{};
struct Event {
    HANDLE value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Event() {
        if (!value) throw std::system_error(GetLastError(), std::system_category(), "DX12 fence event");
    }
    Event(const Event &) = delete;
    ~Event() { CloseHandle(value); }
};

void save(const std::filesystem::path &path, ID3D12Resource *buffer, const D3D12_SUBRESOURCE_FOOTPRINT &layout) {
    Mapping map(buffer, SIZE_T(layout.RowPitch) * (layout.Height - 1) + layout.Width * 4);
    if (path.extension() == ".png") {
        png_image image{};
        image.version = PNG_IMAGE_VERSION;
        image.width = layout.Width;
        image.height = layout.Height;
        image.format = PNG_FORMAT_RGBA;
        if (!png_image_write_to_file(&image, path.string().c_str(), 0, map.data,
                                     static_cast<png_int_32>(layout.RowPitch), nullptr))
            throw std::runtime_error("DX12 PNG capture failed: " + std::string(image.message));
        return;
    }
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << layout.Width << ' ' << layout.Height << "\n255\n";
    std::vector<char> row(layout.Width * 3);
    for (UINT y = 0; y < layout.Height; ++y) {
        const auto src = map.data + SIZE_T(y) * layout.RowPitch;
        for (UINT x = 0; x < layout.Width; ++x)
            std::memcpy(row.data() + 3 * x, src + 4 * x, 3);
        file.write(row.data(), row.size());
    }
    file.close();
    if (!file) throw std::runtime_error("Cannot write capture: " + path.string());
}
} // namespace

struct Device::State {
    SDL_Window *window;
    bool offscreen, dirty{true}, failed{}, timedScene{};
    ComPtr<IDXGIFactory4> factory;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12InfoQueue> validation;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<Commands> cmd;
    ComPtr<ID3D12Fence> fence;
    Event event;
    UINT64 submitted{}, completed{}, frequency{};
    ComPtr<ID3D12QueryHeap> queries;
    Resource times, readback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    ComPtr<IDXGISwapChain3> swap;
    Image outputs[2];
    Targets targets;
    std::unique_ptr<Scene> scene;
    RenderStats stats;
    std::filesystem::path capture;

    State(SDL_Window *w, bool debug, Presentation mode) : window(w), offscreen(mode == Presentation::Offscreen) {
        if (debug) {
            ComPtr<ID3D12Debug> layer;
            check(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)), "debug layer (install Windows Graphics Tools)");
            layer->EnableDebugLayer();
        }
        check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "DXGI factory");
        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIAdapter1> adapter;
            auto hr = factory->EnumAdapters1(i, &adapter);
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            check(hr, "enumerate adapters");
            DXGI_ADAPTER_DESC1 info{};
            check(adapter->GetDesc1(&info), "adapter properties");
            if (info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            ComPtr<ID3D12Device> candidate;
            if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&candidate)))) continue;
            D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_0};
            if (FAILED(candidate->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) ||
                model.HighestShaderModel < D3D_SHADER_MODEL_6_0) continue;
            device = std::move(candidate);
            std::clog << "[DX12] selected " << std::filesystem::path(info.Description).string()
                      << " VRAM=" << (info.DedicatedVideoMemory >> 20) << " MiB\n";
            break;
        }
        if (!device) throw std::runtime_error("DX12 requires a hardware adapter supporting Shader Model 6.0");
        if (debug) {
            check(device.As(&validation), "debug message queue");
            std::clog << "[DX12] debug layer enabled\n";
        }
        D3D12_COMMAND_QUEUE_DESC desc{};
        check(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)), "direct queue");
        check(device->CreateCommandAllocator(desc.Type, IID_PPV_ARGS(&allocator)), "direct allocator");
        check(device->CreateCommandList(0, desc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&cmd)), "command list");
        check(cmd->Close(), "initial command list");
        check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
        check(queue->GetTimestampFrequency(&frequency), "timestamp frequency");
        D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 8};
        check(device->CreateQueryHeap(&q, IID_PPV_ARGS(&queries)), "timestamp heap");
        times = buffer(device.Get(), 8 * sizeof(UINT64), D3D12_HEAP_TYPE_READBACK);
        scene = std::make_unique<Scene>(device.Get());
    }

    void messages() {
        if (!validation) return;
        auto count = validation->GetNumStoredMessages();
        for (UINT64 i = 0; i < count; ++i) {
            SIZE_T size{};
            check(validation->GetMessage(i, nullptr, &size), "debug message size");
            std::vector<std::byte> storage(size);
            auto message = reinterpret_cast<D3D12_MESSAGE *>(storage.data());
            check(validation->GetMessage(i, message, &size), "debug message");
            if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) ++errors;
            std::clog << "[DX12] " << message->pDescription << '\n';
        }
        validation->ClearStoredMessages();
    }

    void wait() {
        if (completed == submitted) return;
        if (fence->GetCompletedValue() < submitted) {
            check(fence->SetEventOnCompletion(submitted, event.value), "schedule fence");
            if (WaitForSingleObject(event.value, INFINITE) != WAIT_OBJECT_0)
                throw std::system_error(GetLastError(), std::system_category(), "wait for DX12");
        }
        if (fence->GetCompletedValue() == UINT64_MAX)
            check(device->GetDeviceRemovedReason(), "device removed");
        completed = submitted;
        messages();
    }
    void timings() {
        Mapping mapping(times.Get(), 64);
        auto ticks = reinterpret_cast<const UINT64 *>(mapping.data);
        auto ms = [&](UINT i) { return double(ticks[i+1] - ticks[i]) * 1000.0 / double(frequency); };
        stats.gpuMs = ms(0);
        stats.shadowMs = timedScene ? ms(2) : -1;
        stats.opaqueMs = timedScene ? ms(4) : -1;
        stats.transferMs = timedScene ? ms(6) : -1;
    }
    ~State() {
        try {
            wait();
            messages();
        } catch (const std::exception &e) {
            ++errors;
            std::clog << "[DX12] shutdown: " << e.what() << '\n';
        }
    }

    bool resize(const Frame &frame) {
        int w{}, h{};
        if (!SDL_GetWindowSizeInPixels(window, &w, &h)) throw std::runtime_error(SDL_GetError());
        if (!w || !h) return false;
        for (auto &output : outputs) output = {};
        targets.create(device.Get(), w, h, frame);
        if (offscreen) {
            D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, UINT64(w), UINT(h), 1, 1,
                                     display, {1,0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
            D3D12_CLEAR_VALUE clear{display};
            auto c = clearColor(frame);
            std::copy_n(&c.x, 4, clear.Color);
            outputs[0].resource = allocate(device.Get(), desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, &clear);
        } else {
            if (!swap) {
                auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                                  SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
                if (!hwnd) throw std::runtime_error("DX12 needs an SDL Win32 window");
                DXGI_SWAP_CHAIN_DESC1 desc{};
                desc.Width = w;
                desc.Height = h;
                desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                desc.SampleDesc.Count = 1;
                desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                desc.BufferCount = 2;
                desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                ComPtr<IDXGISwapChain1> chain;
                check(factory->CreateSwapChainForHwnd(queue.Get(), hwnd, &desc, nullptr, nullptr, &chain), "swapchain");
                check(factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER), "window association");
                check(chain.As(&swap), "DXGI swapchain 3");
            } else check(swap->ResizeBuffers(2, w, h, DXGI_FORMAT_UNKNOWN, 0), "resize swapchain");
            for (UINT i = 0; i < 2; ++i)
                check(swap->GetBuffer(i, IID_PPV_ARGS(&outputs[i].resource)), "back buffer");
        }
        D3D12_RENDER_TARGET_VIEW_DESC rtv{display, D3D12_RTV_DIMENSION_TEXTURE2D};
        for (UINT i = 0; i < (offscreen ? 1u : 2u); ++i)
            device->CreateRenderTargetView(outputs[i].resource.Get(), &rtv, targets.rtv.cpu(i));
        std::clog << "[DX12] " << (offscreen ? "offscreen " : "swapchain ") << w << 'x' << h << '\n';
        dirty = false;
        return true;
    }

    void copy(ID3D12Resource *image) {
        auto desc = image->GetDesc();
        UINT64 size{};
        device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &size);
        readback = buffer(device.Get(), size, D3D12_HEAP_TYPE_READBACK);
        D3D12_TEXTURE_COPY_LOCATION dst{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        dst.PlacedFootprint = layout;
        D3D12_TEXTURE_COPY_LOCATION src{image, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    bool draw(const Frame &frame) {
        // One in-flight submission owns all descriptors, uploads and frame targets.
        wait();
        if (submitted) timings();
        if (dirty && !resize(frame)) return false;
        check(allocator->Reset(), "reset allocator");
        check(cmd->Reset(allocator.Get(), nullptr), "reset list");
        const UINT index = swap ? swap->GetCurrentBackBufferIndex() : 0;
        auto &output = outputs[index];
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        scene->record(cmd.Get(), frame, targets, output, index, stats, queries.Get());
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
        timedScene = !frame.triangle();
        cmd->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, timedScene ? 8 : 2, times.Get(), 0);
        if (!capture.empty()) {
            output.transition(cmd.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE);
            copy(output.resource.Get());
        }
        output.transition(cmd.Get(), D3D12_RESOURCE_STATE_PRESENT);
        check(cmd->Close(), "close command list");
        ID3D12CommandList *lists[]{cmd.Get()};
        const auto start = Clock::now();
        queue->ExecuteCommandLists(1, lists);
        stats.submitMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        HRESULT present = swap ? swap->Present(1, 0) : S_OK;
        check(queue->Signal(fence.Get(), submitted + 1), "signal fence");
        ++submitted;
        check(present, "present");
        if (!capture.empty()) {
            wait();
            save(capture, readback.Get(), layout.Footprint);
            readback.Reset();
            capture.clear();
        }
        return true;
    }
};
Device::Device(SDL_Window *window, bool debug, Presentation mode)
    : state_(std::make_unique<State>(window, debug, mode)) {}
Device::~Device() = default;
bool Device::draw(const Frame &frame) {
    if (state_->failed) throw std::logic_error("cannot reuse a failed device");
    state_->failed = true;
    auto drawn = state_->draw(frame);
    state_->failed = false;
    return drawn;
}
void Device::resize() { state_->dirty = true; }
void Device::captureNext(std::filesystem::path path) { state_->capture = std::move(path); }
RenderStats Device::stats() const { return state_->stats; }
double Device::gpuMilliseconds() const { return state_->stats.gpuMs; }
unsigned Device::validationErrors() { return errors.load(); }
} // namespace omg
