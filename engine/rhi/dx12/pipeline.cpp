#include "backend.hpp"
#include "engine/platform/filesystem.hpp"
#include <fstream>

namespace omg::dx {
Pipelines::Pipelines(ID3D12Device *dev) : device(dev) {
    // Scene, per-draw constants, base vertex/instance, then t1..8 and s1..8.
    D3D12_ROOT_PARAMETER params[6]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor = {0, 0};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants = {1, 0, sizeof(scene_detail::ObjectData) / 4};
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[2].Constants = {2, 0, 2};
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    const D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 8, 1},
                                          {D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 8, 1}};
    for (UINT i = 0; i < 2; ++i) {
        params[i + 3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[i + 3].DescriptorTable = {1, &ranges[i]};
        params[i + 3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    // The skinned vertex variants read one frame-local ByteAddressBuffer.
    params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[5].Descriptor = {9, 0};
    params[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    D3D12_ROOT_SIGNATURE_DESC desc{6, params, 0, nullptr,
                                   D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> blob, error;
    check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error), "serialize root signature");
    check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                      IID_PPV_ARGS(&root)), "create root signature");
}

static std::vector<char> shader(const char *name) {
    auto path = assetPath("shaders") / (std::string(name) + ".dxil");
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = file.tellg();
    if (size <= 0) throw std::runtime_error("Invalid DXIL: " + path.string());
    std::vector<char> data(static_cast<size_t>(size));
    if (!file.seekg(0).read(data.data(), size))
        throw std::runtime_error("Cannot read " + path.string());
    return data;
}
ComPtr<ID3D12PipelineState> Pipelines::create(PipelineKey k) {
    const bool shadow = k.pass == PassId::Shadow, opaque = k.pass == PassId::Opaque;
    const bool mesh = shadow || opaque;
    const char *vertex = shadow ? (k.cutout ? "shadow_cutout.vert" : "shadow.vert")
                       : opaque ? "mesh.vert" : k.overlay ? "overlay.vert"
                       : k.pass == PassId::Tone ? "tone.vert" : "triangle.vert";
    if (k.skinned)
        vertex = shadow ? (k.cutout ? "shadow_cutout_skin.vert" : "shadow_skin.vert") : "mesh_skin.vert";
    auto vs = shader(vertex);
    std::vector<char> ps;
    if (!shadow || k.cutout || k.transition)
        ps = shader(shadow ? (k.cutout ? "shadow_cutout.frag" : "coverage.frag")
                    : k.overlay ? "overlay.frag" : k.pass == PassId::Triangle ? "triangle.frag"
                    : !opaque ? (k.walk ? "walk_tone.frag" : "tone.frag")
                    : k.fringe ? "strand.frag" : k.cutout ? "mesh_cutout.frag"
                    : k.interior ? (k.glass || k.transition ? "home_transition.frag" : "home.frag")
                    : k.transition ? "transition.frag" : "mesh.frag");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = root.Get();
    p.VS = {vs.data(), vs.size()};
    if (!ps.empty()) p.PS = {ps.data(), ps.size()};
    static_assert(sizeof(Vertex) == 68 && offsetof(Vertex, tangent) == 52 && sizeof(glm::mat4) == 64);
    std::vector<D3D12_INPUT_ELEMENT_DESC> layout;
    if (mesh) {
        constexpr auto vec3 = DXGI_FORMAT_R32G32B32_FLOAT;
        constexpr auto vec2 = DXGI_FORMAT_R32G32_FLOAT;
        constexpr auto vec4 = DXGI_FORMAT_R32G32B32A32_FLOAT;
        constexpr DXGI_FORMAT formats[]{vec3, vec3, vec3, vec2, vec2, vec4};
        constexpr UINT offsets[]{offsetof(Vertex, position), offsetof(Vertex, normal), offsetof(Vertex, albedo),
                                 offsetof(Vertex, metalRough), offsetof(Vertex, uv), offsetof(Vertex, tangent)};
        for (UINT i = 0; i < 6; ++i)
            if (!shadow || i == 0 || i == 3 || (k.cutout && i == 4))
                layout.push_back({"TEXCOORD", i, formats[i], 0, offsets[i], D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        for (UINT i = 0; i < 4; ++i)
            layout.push_back({"TEXCOORD", i + 6, vec4, 1, i * 16, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1});
        if (k.skinned) {
            layout.push_back({"TEXCOORD", 10, DXGI_FORMAT_R16G16B16A16_UINT, 2, offsetof(SkinVertex, joints),
                              D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            layout.push_back({"TEXCOORD", 11, vec4, 2, offsetof(SkinVertex, weights),
                              D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        }
        p.InputLayout = {layout.data(), UINT(layout.size())};
    }
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.SampleMask = UINT_MAX;
    p.SampleDesc.Count = 1;
    auto &r = p.RasterizerState;
    r.FillMode = D3D12_FILL_MODE_SOLID;
    r.CullMode = D3D12_CULL_MODE_NONE;
    r.DepthClipEnable = TRUE;
    r.DepthBias = shadow ? 2 : 0;
    r.SlopeScaledDepthBias = shadow ? 2.5f : 0;
    p.DepthStencilState.DepthEnable = mesh;
    p.DepthStencilState.DepthWriteMask = mesh && !k.glass && !k.fringe ? D3D12_DEPTH_WRITE_MASK_ALL
                                                                     : D3D12_DEPTH_WRITE_MASK_ZERO;
    p.DepthStencilState.DepthFunc = k.reverse ? D3D12_COMPARISON_FUNC_GREATER : D3D12_COMPARISON_FUNC_LESS;
    p.DSVFormat = mesh ? depth : DXGI_FORMAT_UNKNOWN;
    p.NumRenderTargets = shadow ? 0 : opaque ? 2 : 1;
    for (UINT i = 0; i < p.NumRenderTargets; ++i) p.RTVFormats[i] = opaque ? hdr : display;
    auto &blend = p.BlendState.RenderTarget[0];
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    blend.BlendEnable = k.glass || k.overlay || k.fringe;
    blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOp = D3D12_BLEND_OP_ADD;
    blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlendAlpha = k.fringe ? D3D12_BLEND_ONE : D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOpAlpha = k.fringe ? D3D12_BLEND_OP_MAX : D3D12_BLEND_OP_ADD;
    ComPtr<ID3D12PipelineState> state;
    check(device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&state)), "graphics pipeline");
    return state;
}
ID3D12PipelineState *Pipelines::get(PipelineKey key) {
    auto &state = cache[key];
    if (!state) state = create(key);
    return state.Get();
}
} // namespace omg::dx
