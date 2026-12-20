#pragma once

#include "engine/renderer/material.hpp"
#include "engine/renderer/mesh.hpp"
#include "engine/renderer/overlay.hpp"
#include "engine/renderer/render_graph.hpp"
#include <array>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <memory>

namespace omg {
struct DirectionalLight {
    glm::vec3 direction;
    glm::mat4 shadowViewProjection;

    glm::vec3 color{1.f, .946f, .845f};
    float intensity{3.8f};

    static DirectionalLight referenceLight(glm::vec3 center = {}) {
        const auto direction = glm::normalize(glm::vec3{-3.5f, 6.f, 3.2f});
        auto projection = glm::orthoRH_ZO(-6.f, 6.f, -6.f, 6.f, .1f, 22.f);
        projection[1][1] *= -1.f;
        auto view = glm::lookAtRH(center + direction * 10.f, center, glm::vec3{0, 1, 0});
        return {direction, projection * view};
    }
};

struct LocalLight {
    glm::vec4 positionRange, colorIntensity, directionOuter, params;
};
// Optional oriented room bounds and horizontal occluders. XY is relative
// to the emitter, Z is above the finished floor. No graphics API handles.
struct LightVolume {
    glm::vec4 offsetCountWeight{};
    std::array<glm::vec4, 6> rectangles{}; // center, half size
    std::array<glm::vec4, 2> heights{};
    // One adjoining opening. The coordinates use the same emitter frame
    // as the furniture. A zero normal disables all portal calculations.
    glm::vec4 doorway{};  // centre XY, outward normal scaled by half-width
    glm::vec4 leaf{};     // two horizontal end points of the moving panel
    glm::vec4 reveal{};   // bottom/top Z, half wall depth, clear glass half-width
    glm::vec4 adjacent{}; // receiving compartment centre and half size
};
// Complementary windows refer to the same ordered pixel mask in the color
// and depth passes. The default interval keeps the ordinary opaque path.
struct Coverage {
    enum class Region { Everywhere, Interior, Exterior };
    float lower{}, upper{1.f};
    Region region{};
    bool full() const { return region == Region::Everywhere && lower == 0.f && upper == 1.f; }
    bool empty() const { return lower >= upper && region != Region::Exterior; }
};
struct Draw {
    std::shared_ptr<const Mesh> mesh;
    std::uint32_t first, count;
    bool visible, castsShadow;
    glm::mat4 model;
    Material material;
    float debugLevel{};
    glm::uvec4 climate{}; // Four packed RGBA8 corner samples
    Coverage coverage{};
    // Local transforms shared by opaque and shadow passes. Null is one identity.
    // Callers submit separate draws for transparent items that require sorting.
    std::shared_ptr<const std::vector<glm::mat4>> instances{};
    bool strandFringe{}; // Partial coverage only, after depth-writing cards.
    std::uint32_t jointOffset{}, jointCount{};
};

// Planetary directions and velocities are in the same frame as the sun.
// All-zero disables atmospheric rendering for studios and standalone views.
struct Atmosphere {
    glm::vec4 moonDirection{};  // direction, illuminated fraction
    glm::vec4 cloudParams{};    // thickness (m), darkness, cirrus fraction, convection
    glm::vec4 windPlanet{};     // wind (m/s), planet radius (m)
    // UNORM8 pairs (wet/snow, frost/hail, dust/urban), clearance (negative under water, m).
    // Bit 16 on the third lane marks a sheltered camera.
    glm::vec4 weatherSurface{};
    glm::vec4 fogLightning{};   // extinction (/m), scale height (m), flash intensity, turbidity
    glm::vec4 weatherMotion{};  // seconds, rain (mm/h), glaze, city light demand
    glm::vec4 starBasis{};      // rotation axis, simulation hour
    glm::vec4 cockpitWeather{}; // profile + streak velocity (0 off), wiper Hz, cycle phase, streak travel (m)
};

struct Frame {
  private:
    RenderGraph graph_{makeSceneGraph(false)};

  public:
    void setTriangle(bool enabled) { graph_ = makeSceneGraph(enabled); }
    void setDepthPost(bool enabled) { graph_ = makeSceneGraph(false, enabled); }
    bool depthPost() const { return graph_.reads(PassId::Tone, Depth); }
    const RenderGraph &graph() const { return graph_; }
    bool triangle() const { return graph_.executionOrder().front() == PassId::Triangle; }
    bool shadows = true;
    float shadowStrength{1.f};
    std::vector<Draw> draws;
    std::vector<glm::mat4> joints; // Frame-local, indexed in matrices, shared by both passes.
    std::shared_ptr<const Overlay> overlay;
    // Mesh leases pin both active and prefetched buffers through submission.
    std::vector<std::shared_ptr<const Mesh>> residentMeshes;
    float reverseNear{}, altitude{};
    glm::vec3 materialOrigin{};
    glm::vec4 fog{}, sky{}; // planetary w components hold aurora activity and cloud cover
    Atmosphere atmosphere{};
    // Camera-relative center and radius in metres. Inside and outside draw
    // intervals feather into each other across the outer part of the sphere.
    glm::vec4 blendSphere{};
    glm::vec3 clear{.033f,.054f,.075f};
    unsigned visible{}, culled{};
    std::vector<LocalLight> lights;
    std::vector<LightVolume> volumes; // absent, or one per light
    float exposure{1};
    bool orthographic{};
    // Circular equidistant projection in the depth post pass. Zero keeps
    // the rectilinear lens. Angle in radians from the axis to the rim.
    float equidistantHalfAngle{};
    DirectionalLight light = DirectionalLight::referenceLight();
    glm::mat4 viewProjection{1.0f};
    glm::vec3 eyeWorld{4.0f, 3.0f, 5.0f};
};
} // namespace omg
