#include "game/runtime/ground_cover.hpp"
#include "engine/terrain/hydrograph.hpp"
#include <algorithm>
#include <numbers>

namespace omg::env {
namespace {
struct Seed {
    uint64_t state;
    float operator()() {
        auto bits = (state += 0x9e3779b97f4a7c15ULL);
        bits = (bits ^ (bits >> 30)) * 0xbf58476d1ce4e5b9ULL;
        bits = (bits ^ (bits >> 27)) * 0x94d049bb133111ebULL;
        return float((bits ^ (bits >> 31)) >> 40) * 0x1p-24f;
    }
};
} // namespace

std::vector<Tuft> groundCover(const planet::Definition &def, const planet::Terrain &terrain,
                              const Local &climate, std::span<const Specimen> neighbors) {
    const auto cell = terrain.patch.tile;
    const auto seed = def.seed ^ (uint64_t(cell.face)<<56) ^ (uint64_t(cell.x)<<24) ^ cell.y;
    const float vigor = float(std::min(1., climate.vegetation * 2. + climate.humidity * .38));
    const auto &mesh = terrain.mesh;
    std::vector<Tuft> tufts;
    for (size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto a = mesh.indices[i], b = mesh.indices[i+1], c = mesh.indices[i+2];
        const auto &v = mesh.vertices;
        if (std::max({v[a].metalRough.x, v[b].metalRough.x, v[c].metalRough.x}) > .01f)
            continue;
        const D origin = terrain.collision[a], u = terrain.collision[b]-origin, w = terrain.collision[c]-origin;
        const D area = glm::cross(u,w), normal = glm::normalize(area);
        const float slope = glm::smoothstep(.79f,.97f,float(glm::dot(normal,glm::normalize(origin))));
        Seed random{seed ^ (a + 317ull*b + 104729ull*c)};
        // Expected count is per square metre, including the larger stitched triangles.
        const float density = float(glm::length(area)) * 3.7f * slope;
        const int candidates = int(density + random());
        for (int k = 0; k < candidates; ++k) {
            const double t = std::sqrt(random()), s = random();
            const D point = origin + t*((1.-s)*u + s*w);
            const auto up = glm::normalize(point);
            const auto soil = planet::sample(def, up);
            if (soil.height <= 0 || soil.snow + soil.ice > .1f || soil.rock > .58f ||
                glm::length(point) <= def.radius || planet::waterColumn(def, up, soil))
                continue;
            const bool salt = soil.sand > .45f;
            float light = 1.f;
            for (const auto &plant : neighbors) {
                const auto offset = point - plant.position;
                const auto r2 = glm::dot(offset, offset);
                if (r2 < plant.radius*plant.radius) {
                    light = 0;
                    break;
                }
                if (plant.kind == Element::canopy || plant.kind == Element::secondary)
                    light = std::min(light, .24f+.76f*glm::smoothstep(1.f,10.f,float(r2)));
            }
            // Two oblique, planet-fixed waves modulate height and density across tile edges.
            const float patch = .5f + .25f * float(std::sin(glm::dot(point,D(.87,.36,-.61)))
                                                 + std::sin(glm::dot(point,D(-1.11,.57,1.43))));
            const float fertility = salt ? .18f*glm::smoothstep(1.f,6.f,float(soil.height))
                                         : std::sqrt(soil.soil * soil.vegetation);
            if (random() >= light * fertility * (.46f + vigor) * (.32f + .94f * patch))
                continue;
            const bool tall = random() < .38f*patch;
            const float size = (tall ? .69f : .45f) + random() * (.21f + .36f * patch);
            const unsigned variant = salt ? 5u : tall ? 1u : unsigned(random()*5);
            tufts.push_back({point,glm::vec3(normal),2*std::numbers::pi_v<float>*random(),size,variant});
        }
    }
    return tufts;
}
} // namespace omg::env
