#pragma once
#include "engine/renderer/frame.hpp"
#include <algorithm>

namespace omg::scene_detail {
struct Uniforms {
    glm::mat4 camera, lightProjection;
    glm::vec4 eye, lightDirection, sunColor, settings, fog, sky, blendSphere;
    Atmosphere atmosphere;
    LocalLight lights[16];
    LightVolume volumes[16];
};
struct ObjectData {
    glm::mat4 model;
    glm::vec4 baseMetal, emissiveRough, factors;
    glm::uvec4 climate;
};
static_assert(offsetof(Uniforms, atmosphere) == 240 && sizeof(Atmosphere) == 128 &&
              offsetof(Atmosphere, moonDirection) == 0 && offsetof(Atmosphere, cloudParams) == 16 &&
              offsetof(Atmosphere, windPlanet) == 32 && offsetof(Atmosphere, weatherSurface) == 48 &&
              offsetof(Atmosphere, fogLightning) == 64 && offsetof(Atmosphere, weatherMotion) == 80 &&
              offsetof(Atmosphere, starBasis) == 96 && offsetof(Atmosphere, cockpitWeather) == 112);
static_assert(offsetof(Uniforms, lights) == 368 && sizeof(LocalLight) == 64);
static_assert(offsetof(Uniforms, volumes) == 1392 && sizeof(LightVolume) == 208 &&
              offsetof(LightVolume, heights) == 112 && offsetof(LightVolume, doorway) == 144 &&
              offsetof(LightVolume, leaf) == 160 && offsetof(LightVolume, reveal) == 176 &&
              offsetof(LightVolume, adjacent) == 192 && sizeof(Uniforms) == 4720);
static_assert(sizeof(ObjectData) == 128 && offsetof(ObjectData, climate) == 112);
// The legacy path keeps its full-precision tile weight. For custom materials,
// a negative exact integer holds 3 presence bits, UNORM8 weight and UNORM13 cutoff.
inline float textureFactors(const Material &m) {
    if (!m.textured() && m.alphaCutoff == 0.f)
        return m.albedoWeight;
    const unsigned flags = (m.albedoMap ? 1u : 0u) | (m.normalMap ? 2u : 0u) | (m.ormMap ? 4u : 0u);
    const auto weight = m.albedoMap && m.albedoWeight == 0.f ? 1.f : m.albedoWeight;
    const unsigned cutoff = m.alphaCutoff > 0.f ? std::max(1u, unsigned(std::round(m.alphaCutoff * 8191))) : 0;
    return -float((flags << 21) | (unsigned(std::round(weight * 255)) << 13) | cutoff);
}

// Validate the immutable mesh to palette association before recording either pass.
inline void validateSkin(const Draw &draw, std::size_t matrices) {
    if (draw.jointCount != draw.mesh->jointCount ||
        (draw.jointCount == 0 && draw.jointOffset != 0) ||
        std::uint64_t(draw.jointOffset) + draw.jointCount > matrices)
        throw std::invalid_argument("draw outside skin palette");
}

inline ObjectData objectData(const Draw &draw) {
    const auto &m = draw.material;
    auto packed = draw.debugLevel;
    if (!draw.coverage.full()) {
        // Two 11-bit cutoffs and a 2-bit region are exact in float.
        // Stay within Vulkan's minimum 128 push constant bytes.
        auto cutoff = [](float x) { return uint32_t(std::round(x * 2047.f)); };
        packed = -float((uint32_t(draw.coverage.region) << 22) |
                        (cutoff(draw.coverage.lower) << 11) | cutoff(draw.coverage.upper));
    }
    // Skinned vertices use the two leading terrain-climate lanes.
    const auto parameters = draw.jointCount ? glm::uvec4(draw.jointOffset, draw.jointCount, 0, 0) : draw.climate;
    return {draw.model,
            {m.baseColor, m.metallic},
            {m.emissive, m.roughness},
            {m.ao, m.normalScale, textureFactors(m), packed}, parameters};
}

inline Uniforms sceneUniforms(const Frame &frame) {
    Uniforms u{
        frame.viewProjection,
        frame.light.shadowViewProjection,
        {frame.reverseNear > 0 ? frame.materialOrigin : frame.eyeWorld, frame.shadows ? frame.shadowStrength : 0.f},
        {frame.light.direction, frame.light.intensity},
        {frame.light.color, frame.altitude},
        {frame.exposure, float(frame.lights.size()),
         frame.orthographic ? 1.f : -frame.equidistantHalfAngle,
         frame.reverseNear}, frame.fog, frame.sky, frame.blendSphere, frame.atmosphere,
        {}, {}};
    std::ranges::copy(frame.lights, u.lights);
    std::ranges::copy(frame.volumes, u.volumes);
    return u;
}
} // namespace omg::scene_detail
