#include "engine/environment/diffusion_nature.hpp"
#include "engine/terrain/collision.hpp"
#include "game/runtime/foliage.hpp"
#include "game/runtime/nature_assets.hpp"
#include "game/runtime/surface_maps.hpp"
#include <algorithm>
#include <future>
#include <gtest/gtest.h>
#include <iostream>
#include <random>

namespace {
using namespace omg;
using namespace omg::env;
using namespace omg::planet;

constexpr D plain{-.2035210376, .3498218489, .9144418305};
constexpr Definition def{};
constexpr Local mild{292., .56, 0., .4, .61, .58, .03, 101325., 420., {}};

double nearest(const std::vector<D> &points) {
    double sum = 0;
    for (auto &a : points) {
        double best = std::numeric_limits<double>::infinity();
        for (auto &b : points)
            if (&a != &b)
                best = std::min(best, glm::distance(a, b));
        sum += best;
    }
    return sum / points.size();
}

void checkSeats(const Stand &stand, const Terrain &surface, Tile cell) {
    for (auto &s : stand) {
        auto hit = ground(def, surface, s.position);
        ASSERT_TRUE(hit);
        EXPECT_LT(glm::distance(s.position, hit->position), 1.e-6);
        EXPECT_EQ(s.normal, hit->normal);
        EXPECT_EQ(cell, locate(s.position, 19));
        EXPECT_GT(glm::length(s.position), def.radius);
        if (s.kind != Element::boulder && s.kind != Element::rock) {
            EXPECT_LE(sample(def, s.position).water, .01f);
        }
        if (s.kind == Element::canopy || s.kind == Element::secondary) {
            EXPECT_GE(glm::dot(glm::normalize(s.position), s.normal), .82);
        }
    }
}

TEST(DiffusionNature, ClusteredStitchedPatchMosaic) {
    const auto origin = locate(plain, 19);
    std::mt19937 rng(42184);
    std::vector<Specimen> all;
    std::array<unsigned, 7> counts{};
    double model = 0, uniform = 0;
    for (unsigned i = 0; i < 16; ++i) {
        Tile cell{origin.face, 19, origin.x + i % 4, origin.y + i / 4};
        auto surface = generate(def, {cell, i});
        auto stand = diffusionNature(def, surface, cell, mild);
        checkSeats(stand, surface, cell);
        all.insert(all.end(), stand.begin(), stand.end());
        ASSERT_GE(stand.size(), 2u);
        std::vector<D> points;
        for (auto &s : stand) {
            ++counts[unsigned(s.kind)];
            points.push_back(def.radius * glm::normalize(s.position));
        }
        model += nearest(points);
        const auto a = direction(cell, 0, 0), b = direction(cell, 16, 0);
        const auto c = direction(cell, 0, 16), d = direction(cell, 16, 16);
        // Match both count and spherical quadrilateral, average 64 independent uniform draws.
        for (unsigned j = 0; j < 64; ++j) {
            for (auto &p : points) {
                const double x = std::generate_canonical<double, 53>(rng);
                const double y = std::generate_canonical<double, 53>(rng);
                p = def.radius * glm::normalize(glm::mix(glm::mix(a, b, x), glm::mix(c, d, x), y));
            }
            uniform += nearest(points) / 64;
        }
    }
    for (auto &a : all)
        for (auto &b : all)
            if (&a < &b) {
                EXPECT_GE(glm::distance(a.position, b.position), a.radius + b.radius);
            }
    std::cout << "nearest_neighbor_m=" << model / 16 << " uniform_m=" << uniform / 16 << " counts=";
    for (auto count : counts)
        std::cout << count << ' ';
    std::cout << '\n';
    EXPECT_LT(model, uniform);
    for (auto kind : {Element::canopy, Element::secondary, Element::shrub, Element::fern,
                      Element::boulder, Element::log})
        EXPECT_GT(counts[unsigned(kind)], 0u);
}

TEST(DiffusionNature, ThreadOrderAndMixedLod) {
    auto a = locate(plain, 19), b = neighbor(a, Right);
    auto west = generate(def, {a, Right}), east = generate(def, {b});
    auto first = std::async(std::launch::async, [&] { return diffusionNature(def, west, a, mild); });
    auto second = diffusionNature(def, east, b, mild);
    EXPECT_EQ(second, diffusionNature(def, east, b, mild));
    auto stand = first.get();
    EXPECT_EQ(stand, diffusionNature(def, west, a, mild));
    auto coarse = generate(def, {{a.face, 18, a.x / 2, a.y / 2}, Bottom | Right});
    auto parent = diffusionNature(def, coarse, a, mild);
    checkSeats(parent, coarse, a);
    ASSERT_FALSE(parent.empty());
    ASSERT_EQ(parent.size(), stand.size());
    for (size_t i = 0; i < parent.size(); ++i) {
        EXPECT_EQ(parent[i].kind, stand[i].kind);
        EXPECT_LT(glm::distance(glm::normalize(parent[i].position), glm::normalize(stand[i].position)), 1.e-12);
    }
}

TEST(DiffusionNature, SurveyExclusionAndWorkerReplay) {
    const auto cell = locate(plain, 19);
    auto lease = std::make_shared<const Terrain>(generate(def, {cell}));
    const std::array<Lease, 1> cover{lease};
    World climate(def);
    climate.advance(30);
    TaskSystem workers(2);
    Foliage foliage;
    const D eye = lease->origin;
    auto draw = [&](std::span<const glm::dvec4> reserves) {
        Frame frame;
        frame.shadows = false;
        frame.viewProjection = glm::scale(glm::mat4(1.f), glm::vec3(.02f));
        frame.viewProjection[3].z = .5f;
        foliage.draw(frame, climate, def, cover, eye, workers, glm::mat4(1.f), reserves);
        std::vector<glm::mat4> poses;
        for (auto &d : frame.draws)
            poses.insert(poses.end(), d.instances->begin(), d.instances->end());
        return poses;
    };
    const auto initial = draw({});
    ASSERT_FALSE(initial.empty());
    const std::array reserved{glm::dvec4(glm::normalize(eye), 30.)};
    EXPECT_TRUE(draw(reserved).empty());
    EXPECT_EQ(draw({}), initial);
}

TEST(DiffusionNature, NoWaterOrCliffTrees) {
    auto sea = locate({1, 0, 0}, 19);
    EXPECT_TRUE(diffusionNature(def, generate(def, {sea}), sea, mild).empty());
    const auto cell = locate(plain, 19);
    auto cliff = generate(def, {cell});
    // A synthetic 70-degree incline isolates the safety projection from learned site preference.
    for (unsigned i = 0; i < cliff.collision.size(); ++i) {
        auto p = glm::normalize(cliff.collision[i]) * (def.radius + 400 + 3.5 * (i % 17));
        cliff.collision[i] = p;
        cliff.mesh.vertices[i].position = glm::vec3(p - cliff.origin);
    }
    auto stand = diffusionNature(def, cliff, cell, mild);
    ASSERT_FALSE(stand.empty());
    checkSeats(stand, cliff, cell);
    for (auto &s : stand)
        EXPECT_TRUE(s.kind == Element::boulder || s.kind == Element::rock);
}
TEST(DiffusionNature, BotanicalSubsetsAndLod) {
    std::array<bool, unsigned(env::Surface::count)> used{};
    for (auto kind : {Element::canopy, Element::secondary, Element::shrub, Element::fern,
                      Element::boulder, Element::log, Element::rock}) {
        const auto &geometry = Foliage::geometry(kind);
        SCOPED_TRACE(unsigned(kind));
        EXPECT_GT(geometry.mesh->indices.size(), geometry.distant->indices.size());
        std::cout << "nature element=" << unsigned(kind) << " triangles=" << geometry.mesh->indices.size()/3
                  << "/" << geometry.distant->indices.size()/3 << '\n';
        const bool rock = kind == Element::boulder || kind == Element::rock;
        if (rock) {
            EXPECT_GE(geometry.mesh->indices.size()/3, 300u);
            EXPECT_LE(geometry.mesh->indices.size()/3, 600u);
        }
        for (auto &mesh : {geometry.mesh, geometry.distant}) {
            EXPECT_LT(mesh->bounds.minimum.y, 0);
            EXPECT_GT(mesh->bounds.maximum.y, 0);
            ASSERT_EQ(mesh->subsets.size(), rock ? 1u : 2u);
            std::vector<Draw> draws;
            Foliage::batch(draws, mesh, {glm::mat4(1), glm::mat4(1)}, true, true, Stage::autumn);
            ASSERT_EQ(mesh->subsets.size(), draws.size());
            unsigned first = 0;
            for (size_t i = 0; i < draws.size(); ++i) {
                const auto slot = mesh->subsets[i].materialSlot;
                ASSERT_LT(slot, used.size());
                used[slot] = true;
                const auto &draw = draws[i];
                EXPECT_TRUE(draw.visible && draw.castsShadow);
                ASSERT_TRUE(draw.instances);
                EXPECT_EQ(draw.instances->size(), 2u);
                EXPECT_EQ(draw.instances, draws.front().instances);
                EXPECT_EQ(draw.first, first);
                first += draw.count;
                bool leaf = slot >= unsigned(env::Surface::pine) && slot <= unsigned(env::Surface::grass);
                EXPECT_EQ(draw.material.alphaCutoff > 0, leaf);
                EXPECT_EQ(draw.material.baseColor.g < 1, leaf);
                for (unsigned k = draw.first; k < first; k += 3) {
                    const auto &a = mesh->vertices[mesh->indices[k]];
                    const auto &b = mesh->vertices[mesh->indices[k+1]];
                    const auto &c = mesh->vertices[mesh->indices[k+2]];
                    auto face = glm::cross(b.position - a.position, c.position - a.position);
                    ASSERT_GT(glm::dot(face, a.normal+b.normal+c.normal), 0);
                    ASSERT_EQ(a.metalRough.y == .875f, leaf);
                }
            }
            EXPECT_EQ(first, mesh->indices.size());
            for (const auto &v : mesh->vertices) {
                ASSERT_NEAR(glm::length(v.normal), 1.f, .0001f);
                ASSERT_NEAR(glm::dot(v.normal, glm::vec3(v.tangent)), 0.f, .0001f);
            }
        }
    }
    EXPECT_TRUE(std::ranges::all_of(used, [](bool seen) { return seen; }));
}

TEST(DiffusionNature, ReproduciblePbr) {
    for (unsigned i = 0; i < unsigned(env::Surface::count); ++i) {
        SCOPED_TRACE(i);
        const auto m = env::natureMaterial(env::Surface(i));
        m.validate();
        const auto repeat = env::natureMaterial(env::Surface(i));
        ASSERT_TRUE(m.albedoMap && m.normalMap && m.ormMap);
        const auto &base = *m.albedoMap;
        EXPECT_TRUE(base.srgb);
        EXPECT_GE(base.width, 512u);
        EXPECT_EQ(base.width, base.height);
        for (const auto &map : {m.normalMap, m.ormMap}) {
            EXPECT_FALSE(map->srgb);
            EXPECT_EQ(base.width, map->width);
            EXPECT_EQ(base.height, map->height);
        }
        EXPECT_EQ(base.rgba, repeat.albedoMap->rgba);
        EXPECT_EQ(m.normalMap->rgba, repeat.normalMap->rgba);
        EXPECT_EQ(m.ormMap->rgba, repeat.ormMap->rgba);
        unsigned opaque = 0, relief = 0, metals = 0, roughMin = 255, roughMax = 0, aoMin = 255;
        unsigned margin = base.width;
        for (size_t k = 0; k < base.rgba.size(); k += 4) {
            if (base.rgba[k+3]) {
                const unsigned x = k/4 % base.width, y = k/4 / base.width;
                margin = std::min({margin,x,y,base.width-1-x,base.height-1-y});
            }
            opaque += base.rgba[k+3] > 127;
            relief += m.normalMap->rgba[k+2] < 252;
            aoMin = std::min(aoMin, unsigned(m.ormMap->rgba[k]));
            roughMin = std::min(roughMin, unsigned(m.ormMap->rgba[k+1]));
            roughMax = std::max(roughMax, unsigned(m.ormMap->rgba[k+1]));
            metals += m.ormMap->rgba[k+2];
        }
        const unsigned pixels = base.width*base.height;
        if (i == unsigned(env::Surface::pine) || i == unsigned(env::Surface::broadleaf)) {
            EXPECT_EQ(base.width, 1024u);
            EXPECT_GE(margin, 24u);
            std::cout << "transparent border=" << margin << '\n';
        }
        EXPECT_GT(relief, pixels/100);
        EXPECT_LT(aoMin, 200u);
        EXPECT_GT(roughMax - roughMin, 12u);
        EXPECT_EQ(metals, 0u);
        if (m.alphaCutoff > 0) {
            EXPECT_GT(opaque, pixels/5);
            EXPECT_LT(opaque, 3*pixels/4);
        } else {
            EXPECT_EQ(opaque, pixels);
        }
        std::cout << "surface=" << i << " side=" << base.width << " alpha_coverage="
                  << double(opaque)/pixels << " roughness=" << roughMin << "-" << roughMax << '\n';
    }
}
TEST(DiffusionNature, TiledGroundMaterials) {
    for (auto m : {&env::asphalt(), &env::concrete(), &env::meadow(), &env::cladding()}) {
        m->validate();
        for (auto &map : {m->albedoMap, m->normalMap, m->ormMap}) {
            ASSERT_TRUE(map);
            EXPECT_FALSE(map->clamp);
            EXPECT_EQ(map->srgb, map == m->albedoMap);
            EXPECT_EQ(map->width, 1024u);
            EXPECT_EQ(map->height, 1024u);
        }
        unsigned relief = 0, lo = 255, hi = 0, metal = 0;
        for (size_t k = 0; k < m->ormMap->rgba.size(); k += 4) {
            const unsigned rough = m->ormMap->rgba[k+1];
            lo = std::min(lo, rough);
            hi = std::max(hi, rough);
            metal += m->ormMap->rgba[k+2];
            relief += m->normalMap->rgba[k+2] < 254;
        }
        EXPECT_GT(relief, 10000u);
        EXPECT_GT(hi - lo, 12u);
        EXPECT_EQ(metal, 0u);
        if (m == &env::cladding()) {
            EXPECT_GE(lo, 184u);
            EXPECT_LE(hi, 235u);
        }
        if (m == &env::asphalt()) {
            EXPECT_GE(lo, 148u);
            EXPECT_LE(hi, 224u);
        }
    }
}
} // namespace
