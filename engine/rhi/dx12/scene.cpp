#include "resources.hpp"

namespace omg::dx {
constexpr UINT shadowSize = OMG_SHADOW_SIZE;
void Targets::create(ID3D12Device *device, UINT w, UINT h, const Frame &frame) {
    width = w;
    height = h;
    rtv.create(device, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 4);
    dsv.create(device, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2);
    localBytes = 0;
    auto target = [&](Image &image, bool isDepth, UINT index, UINT x, UINT y) {
        D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, x, y, 1, 1,
            isDepth ? DXGI_FORMAT_R32_TYPELESS : hdr, {1,0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
            isDepth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
        D3D12_CLEAR_VALUE clear{isDepth ? depth : hdr};
        if (isDepth) clear.DepthStencil.Depth = index == 1 && frame.reverseNear > 0 ? 0.f : 1.f;
        else if (index == 2) {
            const auto c = clearColor(frame);
            std::copy_n(&c.x, 4, clear.Color);
        }
        image = {allocate(device, desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, &clear)};
        localBytes += bytes(device, image.resource.Get());
        if (isDepth) {
            D3D12_DEPTH_STENCIL_VIEW_DESC view{depth, D3D12_DSV_DIMENSION_TEXTURE2D};
            device->CreateDepthStencilView(image.resource.Get(), &view, dsv.cpu(index));
        } else device->CreateRenderTargetView(image.resource.Get(), nullptr, rtv.cpu(index));
    };
    target(shadow, true, 0, shadowSize, shadowSize);
    target(z, true, 1, w, h);
    target(color, false, 2, w, h);
    target(specular, false, 3, w, h);
}

void Targets::begin(Commands *cmd, const Frame &frame, PassId pass, Image &output, UINT index) {
    for (auto t : frame.graph().transitions(pass)) {
        Image &target = t.resource == Color ? output : t.resource == Depth ? z : t.resource == ShadowMap
                       ? shadow : t.resource == Hdr ? color : specular;
        target.transition(cmd, t.after == GraphAccess::Sampled ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
                             : t.after == GraphAccess::DepthWrite ? D3D12_RESOURCE_STATE_DEPTH_WRITE
                             : D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    bool sun = pass == PassId::Shadow, mesh = pass == PassId::Opaque;
    UINT w = sun ? shadowSize : width, h = sun ? shadowSize : height;
    D3D12_VIEWPORT viewport{0,0,float(w),float(h),0,1};
    D3D12_RECT scissor{0,0,LONG(w),LONG(h)};
    cmd->RSSetViewports(1, &viewport);
    cmd->RSSetScissorRects(1, &scissor);
    auto ds = dsv.cpu(sun ? 0 : 1);
    auto rt = rtv.cpu(mesh ? 2 : index);
    cmd->OMSetRenderTargets(sun ? 0 : mesh ? 2 : 1, sun ? nullptr : &rt, TRUE, sun || mesh ? &ds : nullptr);
    if (sun || mesh)
        cmd->ClearDepthStencilView(ds, D3D12_CLEAR_FLAG_DEPTH, mesh && frame.reverseNear > 0 ? 0.f : 1.f, 0, 0, nullptr);
    if (!sun) {
        const auto clear = clearColor(frame);
        cmd->ClearRenderTargetView(rt, &clear.x, 0, nullptr);
        constexpr float black[4]{};
        if (mesh) cmd->ClearRenderTargetView(rtv.cpu(3), black, 0, nullptr);
    }
}

struct Scene::Impl {
    Uploads uploads;
    Geometry geometry;
    Materials materials;
    Pipelines pipelines;
    Resource uniforms, transforms, hud, palette;
    // Fence completion precedes prepare(). Keep frequently updated buffers
    // across frames, separate from one-shot mesh and image transfer sources.
    ID3D12Resource *reserve(Resource &resource, UINT size) {
        if (!resource || resource->GetDesc().Width < size)
            resource = buffer(uploads.device, std::bit_ceil(size), D3D12_HEAP_TYPE_UPLOAD);
        return resource.Get();
    }
    std::vector<UINT> instanceOffsets;
    std::vector<glm::mat4> instances;
    explicit Impl(ID3D12Device *dev) : uploads{dev}, materials(dev), pipelines(dev) {}

    void prepare(Commands *cmd, const Frame &frame, Targets &targets, RenderStats &stats) {
        stats.uploadMs = 0;
        uploads.staging.clear();
        stats.uploads = stats.draws = 0;
        stats.visible = frame.triangle() ? 0 : frame.visible;
        stats.culled = frame.triangle() ? 0 : frame.culled;
        stats.meshBytes = stats.skinUploadBytes = stats.paletteBytes = 0;
        stats.deviceLocalBytes = targets.localBytes;
        geometry.begin();
        materials.begin();
        if (!frame.triangle()) {
            if (frame.depthPost() && frame.reverseNear > 0)
                throw std::invalid_argument("depth post requires standard projection");
            if (frame.lights.size() > 16 || (!frame.volumes.empty() && frame.volumes.size() != frame.lights.size()))
                throw std::invalid_argument("invalid light or volume count");
            auto u = scene_detail::sceneUniforms(frame);
            auto *scene = reserve(uniforms, sizeof(u));
            std::memcpy(Mapping(scene).data, &u, sizeof(u));
            cmd->SetGraphicsRootConstantBufferView(0, scene->GetGPUVirtualAddress());
            for (auto &mesh : frame.residentMeshes) geometry.pin(cmd, uploads, mesh, stats);
            instanceOffsets.assign(frame.draws.size(), 0);
            instances.clear();
            instances.emplace_back(1.f);
            for (auto &d : frame.draws) {
                if (!d.visible && !(d.castsShadow && frame.shadows)) continue;
                d.material.validate();
                if ((frame.reverseNear > 0 && d.material.model != Material::Model::Standard &&
                     d.material.model != Material::Model::Glass) || (d.material.blended() && d.castsShadow))
                    throw std::invalid_argument("unsupported interior draw");
                if (!(d.coverage.lower >= 0 && d.coverage.lower <= d.coverage.upper && d.coverage.upper <= 1) ||
                    (d.coverage.region != Coverage::Region::Everywhere &&
                     !(frame.blendSphere.w > 0 && std::isfinite(glm::length(frame.blendSphere)))))
                    throw std::invalid_argument("invalid coverage");
                geometry.pin(cmd, uploads, d.mesh, stats);
                scene_detail::validateSkin(d, frame.joints.size());
                if (!d.count || d.count % 3 || UINT64(d.first) + d.count > d.mesh->indices.size())
                    throw std::invalid_argument("draw outside mesh");
                if (d.instances) {
                    auto &models = *d.instances;
                    if (models.empty() || models.size() > (1u << 20) - instances.size() ||
                        d.material.model == Material::Model::Glass)
                        throw std::invalid_argument("invalid mesh instance batch");
                    instanceOffsets[&d - frame.draws.data()] = UINT(instances.size());
                    instances.insert(instances.end(), models.begin(), models.end());
                }
                if (d.material.textured()) materials.use(cmd, uploads, d.material);
            }
            if (!frame.joints.empty()) {
                const auto bytes = frame.joints.size() * sizeof(glm::mat4);
                if (bytes > (1ull << 31))
                    throw std::length_error("joint palette exceeds upload buffer capacity");
                auto *data = reserve(palette, UINT(bytes));
                std::memcpy(Mapping(data).data, frame.joints.data(), bytes);
                cmd->SetGraphicsRootShaderResourceView(5, data->GetGPUVirtualAddress());
                stats.paletteBytes = bytes;
            }
            UINT size = UINT(instances.size() * sizeof(glm::mat4));
            auto *data = reserve(transforms, size);
            std::memcpy(Mapping(data).data, instances.data(), size);
            D3D12_VERTEX_BUFFER_VIEW view{data->GetGPUVirtualAddress(), size, sizeof(glm::mat4)};
            cmd->IASetVertexBuffers(1, 1, &view);
        }
        geometry.finish(cmd, uploads.device, stats);
        stats.deviceLocalBytes += stats.meshBytes;
        ID3D12Resource *overlay{};
        UINT pixels{};
        if (!frame.triangle() && frame.overlay && !frame.overlay->patches.empty()) {
            for (auto &p : frame.overlay->patches) {
                if (!p.width || !p.height || UINT64(p.width)*p.height != p.pixels.size() ||
                    p.pixels.size() > Overlay::maxPixels - pixels)
                    throw std::invalid_argument("invalid overlay footprint");
                pixels += UINT(p.pixels.size());
            }
            overlay = reserve(hud, pixels * 4);
            Mapping map(overlay);
            auto *dst = map.data;
            for (auto &p : frame.overlay->patches) {
                std::memcpy(dst, p.pixels.data(), p.pixels.size()*4);
                dst += p.pixels.size()*4;
            }
        }
        materials.finish(cmd, uploads, targets, overlay, pixels, stats);
        stats.allocatedBytes = stats.deviceLocalBytes;
        for (auto *dynamic : {uniforms.Get(), transforms.Get(), hud.Get(), palette.Get()})
            if (dynamic) stats.allocatedBytes += bytes(uploads.device, dynamic);
        for (auto &staging : uploads.staging) stats.allocatedBytes += bytes(uploads.device, staging.Get());
    }

    void draw(Commands *cmd, const Frame &frame, PassId pass, Targets &targets, RenderStats &stats) {
        if (pass == PassId::Triangle || pass == PassId::Tone) {
            materials.bind(cmd, {});
            cmd->SetPipelineState(pipelines.get({.pass = pass, .walk = frame.depthPost()}));
            cmd->DrawInstanced(3, 1, 0, 0);
            ++stats.draws;
            if (pass == PassId::Tone && frame.overlay && !frame.overlay->patches.empty()) {
                cmd->SetPipelineState(pipelines.get({.pass = pass, .overlay = true}));
                scene_detail::ObjectData data{};
                glm::vec2 size{targets.width, targets.height};
                UINT start{};
                for (auto &p : frame.overlay->patches) {
                    if (p.x < targets.width && p.y < targets.height) {
                        data.baseMetal = {glm::vec2(p.x,p.y) / size, glm::vec2(p.width,p.height) / size};
                        data.factors.x = float(p.height);
                        data.climate = {p.x, p.y, p.width, start};
                        cmd->SetGraphicsRoot32BitConstants(1, sizeof(data)/4, &data, 0);
                        cmd->DrawInstanced(6, 1, 0, 0);
                        ++stats.draws;
                    }
                    start += UINT(p.pixels.size());
                }
            }
            return;
        }
        const bool shadow = pass == PassId::Shadow;
        ID3D12PipelineState *bound{};
        for (auto &d : frame.draws) {
            if (shadow ? !d.castsShadow || !frame.shadows : !d.visible) continue;
            auto &m = d.material;
            auto pipeline = pipelines.get({pass, !shadow && frame.reverseNear > 0, !d.coverage.full(),
                m.alphaCutoff > 0, !shadow && d.strandFringe, !shadow && m.model != Material::Model::Standard,
                !shadow && m.blended(), false, false, d.jointCount != 0});
            if (pipeline != bound) cmd->SetPipelineState(bound = pipeline);
            materials.bind(cmd, m);
            geometry.bind(cmd, d.mesh.get());
            auto data = scene_detail::objectData(d);
            UINT base[]{0, instanceOffsets[&d - frame.draws.data()]};
            cmd->SetGraphicsRoot32BitConstants(1, sizeof(data)/4, &data, 0);
            cmd->SetGraphicsRoot32BitConstants(2, 2, base, 0);
            cmd->DrawIndexedInstanced(d.count, d.instances ? UINT(d.instances->size()) : 1, d.first, 0, base[1]);
            ++stats.draws;
        }
    }
};

Scene::Scene(ID3D12Device *device) : impl(std::make_unique<Impl>(device)) {}
Scene::~Scene() = default;
void Scene::record(Commands *cmd, const Frame &frame, Targets &targets, Image &output, UINT index,
                   RenderStats &stats, ID3D12QueryHeap *queries) {
    auto stamp = [&](UINT i) { cmd->EndQuery(queries, D3D12_QUERY_TYPE_TIMESTAMP, i); };
    cmd->SetGraphicsRootSignature(impl->pipelines.root.Get());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if (!frame.triangle()) stamp(6);
    impl->prepare(cmd, frame, targets, stats);
    if (!frame.triangle()) stamp(7);
    for (auto pass : frame.graph().executionOrder()) {
        UINT query = pass == PassId::Shadow ? 2 : pass == PassId::Opaque ? 4 : 0;
        if (query) stamp(query);
        targets.begin(cmd, frame, pass, output, index);
        impl->draw(cmd, frame, pass, targets, stats);
        if (query) stamp(query + 1);
    }
}
} // namespace omg::dx
