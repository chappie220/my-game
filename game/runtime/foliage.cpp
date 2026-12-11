#include "game/runtime/foliage.hpp"
#include "engine/planet/coordinates.hpp"
#include <algorithm>
#include <cmath>

namespace omg::env {
namespace {
using V = glm::vec3;
constexpr V up{0, 1, 0};
V radial(float angle) { return {std::cos(angle), 0, std::sin(angle)}; }
void face(Mesh &mesh, V a, V b, V c, V color) {
    V tangent = glm::normalize(b - a);
    V normal = glm::normalize(glm::cross(tangent, c - a));
    for (auto point : {a, b, c}) {
        mesh.indices.push_back(static_cast<uint32_t>(mesh.vertices.size()));
        mesh.vertices.push_back({point, normal, color, {0, 0}, {0, 0}, {tangent, 1}});
    }
}
// A tapered ring with a separate underside, shared by stems and crown tiers.
void tier(Mesh &m, V center, float radius, float height, unsigned sides, V color, float phase) {
    auto corner = [&](unsigned k) {
        float t = phase + 6.2831853f * (k % sides) / sides;
        return center +
               radius * (radial(t) * (1.f + .14f * std::sin(t * 3.f)) + up * (.08f * std::sin(t * 5.f)));
    };
    for (unsigned i = 0; i < sides; ++i) {
        auto a = corner(i), b = corner(i + 1);
        face(m, b, a, center + height * up, color * (.88f + .12f * std::sin(phase + 2 * i)));
        face(m, a, b, center - .16f * radius * up, .5f * color);
    }
}
std::shared_ptr<Mesh> shape(unsigned kind, bool fine) {
    auto result = std::make_shared<Mesh>();
    auto &m = *result;
    if (kind == 0) {
        tier(m, -.07f * up, .21f, 6.5f, fine ? 8 : 5, {.24f, .144f, .07f}, 0);
        unsigned layers = fine ? 7 : 4;
        for (unsigned i = 0; i < layers; ++i) {
            float t = float(i) / (layers - 1);
            V color = glm::mix(V{.027, .112, .061}, V{.14, .33, .076}, t);
            const V center = (1.15f + 4.8f * t) * up;
            tier(m, center, 1.28f - t, 2.3f - .95f * t, fine ? 13 : 7, color, 1.79f * i);
            // Stagger whorls and droop branch tips toward the outside of the crown.
            unsigned count = fine ? 11 : 5;
            for (unsigned j = 0; j < count; ++j) {
                float angle = j * 6.2831853f / count + i * 2.39996f;
                V branch = radial(angle);
                float length = (1.8f - 1.3f * t) * (.88f + .22f * std::sin(31.f * angle));
                V tip = center + branch * length + up * (.14f * std::sin(17.f * angle) - .26f);
                V side = glm::cross(up, branch) * (.52f - .31f * t);
                V root = center + up * (1.31f - .63f * t);
                V split = center + branch * (length * .41f);
                face(m, root, tip, split + side, color * .84f);
                face(m, root, split - side, tip, color);
                if (fine)
                    tier(m, tip * .59f + center * .41f, .42f - .23f * t, 1.05f - .32f * t, 5, color * .78f,
                         angle);
            }
        }
    } else if (kind == 1 || kind == 5) {
        unsigned clusters = fine ? 11 : 4;
        for (unsigned i = 0; i < clusters; ++i) {
            float angle = i * 2.4f;
            V offset = radial(angle) * (.56f * i / clusters);
            V color = glm::mix(V{.06, .22, .048}, V{.34, .45, .07}, .5f + .5f * std::sin(angle));
            if (kind == 1) {
                tier(m, offset + .18f * up, .41f, .98f - .5f * i / clusters, fine ? 7 : 5, color, angle);
                tier(m, .6f * offset - .025f * up, .085f, .6f, 4, {.22, .14, .07}, angle);
            } else
                tier(m, .5f * offset, .22f, .125f - .06f * i / clusters, 5, color * .6f, angle);
        }
    } else {
        unsigned blades = fine ? 32 : 9;
        for (unsigned i = 0; i < blades; ++i) {
            float angle = i * 2.4f;
            float t = float(i) / blades;
            V r = radial(angle);
            float height = (kind == 6 ? .16f : .64f) * (.95f - .53f * t + .14f * std::sin(i * 8.f));
            V side = glm::cross(up, r) * (kind == 2 ? .026f : .048f);
            V root = .27f * t * r - .04f * up;
            V tip = root + height * up + (.12f + .25f * t) * r;
            V color = glm::mix(V{.06, .25, .048}, V{.56, .59, .12}, t);
            face(m, root - side, root + side, tip, color);
            if (kind == 3 && i % 3 == 0)
                tier(m, tip, .065f, .036f, 5, i % 2 ? V{.94, .55, .026} : V{.91, .84, .67}, angle);
            if (kind == 4 && fine) {
                for (float u : {.3f, .5f, .7f}) {
                    V node = glm::mix(root, tip, u);
                    for (float sign : {-1.f, 1.f})
                        face(m, node, node + sign * side * 2.4f + .03f * up, node + .065f * up,
                             color * .69f);
                }
            }
        }
    }
    m.finalize();
    return result;
}
uint64_t hash(uint64_t x) {
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
float fraction(uint64_t k) { return float(hash(k) >> 40) / 16777216.f; }
} // namespace
Foliage::Foliage() {
    for (unsigned i = 0; i < species.size(); ++i)
        geometry_[i] = {shape(i, true), shape(i, false), i == 0 ? 29.f : 11.f};
}
void Foliage::draw(Frame &frame, const World &world, const planet::Definition &def,
                   std::span<const planet::Lease> cover, D eye) {
    const auto start = frame.draws.size();
    for (const auto &lease : cover) {
        const auto &tile = *lease;
        const auto t = tile.patch.tile;
        if (t.level < 18 || t.level > 19 || glm::length(tile.origin - eye) > 110.)
            continue;
        auto region = world.index(tile.origin);
        const auto &climate = world.grid()[region];
        if (climate.ocean || climate.vegetation <= 0)
            continue;
        auto &community = world.communities()[region];
        // Trunks use identical level-19 lattice coordinates on either side of an LOD change.
        // Only interior nodes can host understory; stitched edges may omit odd vertices.
        for (unsigned y = 0; y < planet::cells; ++y)
            for (unsigned x = 0; x < planet::cells; ++x) {
                if (frame.draws.size() - start >= 384)
                    return;
                unsigned gx = (t.x * planet::cells + x) << (19 - t.level);
                unsigned gy = (t.y * planet::cells + y) << (19 - t.level);
                const bool woody = (gx % 4 == 0 && gy % 4 == 0);
                if (!woody && (t.level < 19 || !x || !y))
                    continue;
                auto index = y * (planet::cells + 1) + x;
                auto pos = tile.collision[index];
                double distance = glm::length(pos - eye);
                if (distance > (woody ? 62. : 17.))
                    continue;
                auto &v = tile.mesh.vertices[index];
                if (v.metalRough.x > .01f)
                    continue;
                D vertical = glm::normalize(pos);
                double slope = glm::dot(D(v.normal), vertical);
                if (slope < .82)
                    continue;
                auto seed = hash(def.seed ^ (uint64_t(t.face) << 52) ^ (uint64_t(gx) << 26) ^ gy);
                unsigned kind = woody ? (fraction(seed) < .39f ? 0 : 1) : 2 + hash(seed + 1) % 5;
                const auto &plant = community.plants[kind];
                if (plant.stage == Stage::dead || plant.biomass <= 0 ||
                    glm::length(pos) - def.radius > species[kind].altitude)
                    continue;
                double coverWeight = std::clamp(plant.biomass * 3., 0., 1.) + .21;
                double fit = community.days ? .27 + .73 * plant.suitability : .55;
                double chance = (woody ? 1. : 2.8) * std::sqrt(climate.vegetation) * fit * coverWeight *
                                (slope - .82) / .18;
                if (fraction(seed + 2) > chance || distance > (kind == 1 ? 31. : 62.))
                    continue;
                V axis(vertical);
                V side(planet::Tangent::at(pos).axes[0]);
                float theta = fraction(seed + 3) * 6.2831853f;
                side = side * std::cos(theta) + glm::cross(axis, side) * std::sin(theta);
                float scale =
                    (.78f + .55f * fraction(seed + 4)) * (.51f + .6f * std::sqrt(float(plant.biomass)));
                glm::mat4 model({side * scale, 0}, {axis * scale, 0}, {glm::cross(side, axis) * scale, 0},
                                {planet::relativeFloat(pos, eye), 1});
                Material m;
                m.roughness = .87f;
                m.baseColor = V(.72f + .28f * fraction(seed + 5));
                if (plant.stage == Stage::wilting || plant.stage == Stage::autumn)
                    m.baseColor *= V(1, .46f, .16f);
                if (plant.stage == Stage::dormant)
                    m.baseColor *= V(.62f, .46f, .36f);
                submitInstance(frame, geometry_[kind], model, {&m, 1}, woody);
            }
    }
}
} // namespace omg::env
