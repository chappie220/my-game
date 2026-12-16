#include "game/runtime/foliage.hpp"
#include "game/runtime/nature_assets.hpp"
#include "engine/planet/coordinates.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace omg::env {
using V = glm::vec3;

namespace {
// At the finest terrain LOD, populate the spaces between diffusion clumps.
// Barycentric roots use the actual stitched collision surface. The three
// sample addresses seed each triangle independently of the upload order.
struct Tuft {
    D position;
    V normal;
    float yaw, size;
};

std::vector<Tuft> groundCover(const planet::Definition &def, const planet::Terrain &terrain,
                              const Stand &stand, const Local &climate) {
    const auto cell = terrain.patch.tile;
    if (cell.level != 19 || !std::ranges::any_of(stand, [](const auto &s) {
            return s.kind == Element::shrub || s.kind == Element::fern;
        }))
        return {};
    const auto &mesh = terrain.mesh;
    std::vector<Tuft> tufts;
    const float vigor = float(std::min(1., climate.vegetation * 2. + climate.humidity * .38));
    const auto seed = (def.seed ^ (uint64_t(cell.face)<<48) ^ (uint64_t(cell.x)<<24) ^ cell.y);
    for (size_t i = 0; i < mesh.indices.size(); i += 3) {
        auto a = mesh.indices[i], b = mesh.indices[i+1], c = mesh.indices[i+2];
        const auto &v = mesh.vertices;
        if (std::max({v[a].metalRough.x, v[b].metalRough.x, v[c].metalRough.x}) > .01f)
            continue;
        const D origin = terrain.collision[a], u = terrain.collision[b]-origin, w = terrain.collision[c]-origin;
        const D normal = glm::normalize(glm::cross(u,w));
        if (glm::dot(normal,glm::normalize(origin)) < .79)
            continue;
        auto state = seed ^ (a + 317ull*b + 104729ull*c);
        auto random = [&] {
            auto bits = (state += 0x9e3779b97f4a7c15ULL);
            bits = (bits ^ (bits >> 30)) * 0xbf58476d1ce4e5b9ULL;
            bits = (bits ^ (bits >> 27)) * 0x94d049bb133111ebULL;
            return float((bits ^ (bits >> 31)) >> 40) * 0x1p-24f;
        };
        // Mottled light and soil near the parent stand support clumps of sedge.
        double nearest = 16.;
        for (const auto &s : stand) {
            const auto delta = s.position-origin;
            nearest = std::min(nearest, glm::dot(delta,delta));
        }
        const float growth = vigor * (.28f + random()) * (1.46f - .88f*glm::smoothstep(1.f,16.f,float(nearest)));
        for (int k = 0; k < 5; ++k) {
            if (random() > growth)
                continue;
            const double t = std::sqrt(random()), s = random();
            const auto point = origin + t*((1.-s)*u + s*w);
            if (glm::dot(point,point) > def.radius*def.radius)
                tufts.push_back({point, V(normal), 6.2831853f*random(), .32f+.63f*growth*random()});
        }
    }
    return tufts;
}
} // namespace

struct Foliage::Cached {
    uint64_t surface;
    Stand stand;
    std::vector<Tuft> grass;
};

const Geometry &Foliage::geometry(Element kind) {
    // Share the immutable prototypes between the survey, street and planet.
    static const auto library = [] {
        std::array<Geometry, 7> result;
        for (unsigned i = 0; i < result.size(); ++i) {
            const auto element = Element(i);
            const bool tree = element == Element::canopy || element == Element::secondary;
            result[i] = {natureMesh(element, true), natureMesh(element, false), tree ? 32.f : 14.f};
        }
        return result;
    }();
    return library[unsigned(kind)];
}

void Foliage::batch(std::vector<Draw> &draws, const std::shared_ptr<const Mesh> &mesh,
                    std::vector<glm::mat4> transforms, bool seen, bool shadow, Stage stage) {
    static const auto materials = [] {
        std::array<Material, unsigned(Surface::count)> result;
        for (unsigned i = 0; i < result.size(); ++i)
            result[i] = natureMaterial(Surface(i));
        return result;
    }();
    auto instances = std::make_shared<const std::vector<glm::mat4>>(std::move(transforms));
    for (const auto &part : mesh->subsets) {
        auto m = materials[part.materialSlot];
        if (m.alphaCutoff > 0) {
            if (stage == Stage::wilting || stage == Stage::autumn)
                m.baseColor = V(1, .46f, .16f);
            if (stage == Stage::dormant)
                m.baseColor = V(.62f, .46f, .36f);
        }
        Draw draw{mesh, part.first, part.count, seen, shadow, glm::mat4(1.f), m};
        draw.instances = instances;
        draws.push_back(std::move(draw));
    }
}

void Foliage::grove(Frame &frame, const Geometry &trees, std::span<const glm::mat4> models) {
    std::map<std::tuple<bool, bool, bool>, std::vector<glm::mat4>> batches;
    for (const auto &model : models) {
        const auto &mesh = trees.select(glm::distance(V(model[3]), frame.eyeWorld));
        const bool seen = intersectsFrustum(mesh->bounds, frame.viewProjection * model);
        const bool shadow = frame.shadows &&
                            intersectsFrustum(mesh->bounds, frame.light.shadowViewProjection * model);
        if (seen)
            ++frame.visible;
        else
            ++frame.culled;
        if (seen || shadow)
            batches[{mesh == trees.distant, seen, shadow}].push_back(model);
    }
    for (auto &[key, modelsInView] : batches) {
        auto [far, seen, shadow] = key;
        batch(frame.draws, far ? trees.distant : trees.mesh, std::move(modelsInView), seen, shadow);
    }
}

NatureCounts Foliage::draw(Frame &frame, const World &world, const planet::Definition &def,
                   std::span<const planet::Lease> cover, D eye, TaskSystem &jobs, glm::mat4 planetToScene,
                   std::span<const glm::dvec4> reserves) {
    if (world.hour() != hour_) {
        cache_.clear();
        hour_ = world.hour();
    }
    std::vector<planet::Tile> visible;
    std::vector<Task> tasks;
    std::map<planet::Tile, std::shared_ptr<Cached>> pending;
    const D camera = glm::normalize(eye);
    const double span = def.radius * std::numbers::pi / (2u << 19);
    for (const auto &lease : cover) {
        const auto t = lease->patch.tile;
        if (t.level < 13 || t.level > 19)
            continue;
        const unsigned side = 1u << (19 - t.level);
        const double nearest = glm::distance(planet::direction(t), camera) * def.radius - span * side;
        if (nearest > 1200.)
            continue;
        // Beyond the understory, retain a nested subset of complete stands.
        // Never re-seed or rescale an ecological patch for a coarser triangle.
        if (nearest > 185. &&
            !intersectsFrustum(lease->mesh.bounds, frame.viewProjection * planetToScene *
                               glm::translate(glm::mat4(1.f), planet::relativeFloat(lease->origin, eye))))
            continue;
        for (unsigned i = 0; i < side * side; ++i) {
            const planet::Tile patch{t.face, 19, t.x * side + i % side, t.y * side + i / side};
            const unsigned phase = (patch.x | patch.y) & 7u;
            if (nearest > 185. && phase)
                continue;
            const D d = planet::direction(patch);
            const double distance = glm::distance(d, camera) * def.radius;
            if (distance > 1200. || (distance > 185. && phase))
                continue;
            if (std::ranges::any_of(reserves, [&](glm::dvec4 r) {
                    return glm::distance(d, D(r)) * def.radius <= r.w + span;
                }))
                continue;
            visible.push_back(patch);
            auto it = cache_.find(patch);
            if (it != cache_.end() && it->second->surface == lease->checksum)
                continue;
            const Local climate = world.local(d, planet::sample(def, d).height);
            auto entry = std::make_shared<Cached>();
            pending.emplace(patch, entry);
            // A failed submission never leaves an in-flight borrow of frame, cache or world.
            tasks.push_back(jobs.submit([def, lease, patch, climate, entry] {
                entry->surface = lease->checksum;
                entry->stand = diffusionNature(def, *lease, patch, climate);
                entry->grass = groundCover(def, *lease, entry->stand, climate);
            }));
        }
    }
    if (!tasks.empty()) {
        jobs.submitAfter(tasks, [] {}).get();
        for (auto &[patch, result] : pending)
            cache_.insert_or_assign(patch, std::move(result));
    }
    std::ranges::sort(visible);
    if (cache_.size() > 768) {
        std::erase_if(cache_, [&](const auto &entry) {
            return !std::ranges::binary_search(visible, entry.first);
        });
    }
    using BatchKey = std::tuple<Element, bool, Stage, bool, bool>;
    std::map<BatchKey, std::vector<glm::mat4>> batches;
    static const auto sedge = sedgeMesh();
    std::map<std::tuple<Stage, bool, bool>, std::vector<glm::mat4>> grass;
    for (const auto &cell : visible) {
        const auto &entry = *cache_.at(cell);
        const auto &plants = world.communities()[world.index(planet::direction(cell))].plants;
        const auto &herbs = plants[2];
        if (herbs.stage != Stage::dead && !entry.grass.empty()) {
            const float biomass = .56f + .44f * std::sqrt(float(herbs.biomass));
            for (const auto &tuft : entry.grass) {
                const auto rel = planet::relativeFloat(tuft.position, eye);
                const float distance = glm::length(rel);
                if (distance >= 19.f)
                    continue;
                const V n = tuft.normal;
                const auto basis = planet::Tangent::at(n).axes;
                const auto side = V(basis[0])*std::cos(tuft.yaw) + V(basis[1])*std::sin(tuft.yaw);
                const auto h = tuft.size * biomass * (1.f - .98f*glm::smoothstep(12.f,19.f,distance));
                const glm::mat4 model({side*tuft.size,0},{n*h,0},{glm::cross(side,n)*tuft.size,0},{rel,1});
                const auto transform = planetToScene * model;
                const bool seen = intersectsFrustum(sedge->bounds, frame.viewProjection * transform);
                const bool shadow = frame.shadows &&
                    intersectsFrustum(sedge->bounds, frame.light.shadowViewProjection * transform);
                if (seen)
                    ++frame.visible;
                else
                    ++frame.culled;
                if (seen || shadow)
                    grass[{herbs.stage, seen, shadow}].push_back(transform);
            }
        }
        for (const auto &s : entry.stand) {
            const bool tree = s.kind == Element::canopy || s.kind == Element::secondary;
            const bool herb = s.kind == Element::fern || s.kind == Element::shrub;
            const auto range = glm::distance(s.position, eye);
            if (range > (tree ? 1200. : herb ? 24. : 42.))
                continue;
            Stage stage = Stage::mature;
            float scale = s.scale;
            if (tree || herb) {
                const auto &plant = plants[tree ? 0 : s.kind == Element::shrub ? 1 : 2];
                if (plant.stage == Stage::dead)
                    continue;
                scale *= .77f + .23f * std::sqrt(float(plant.biomass));
                stage = plant.stage;
            }
            V axis(tree ? glm::normalize(s.position) : s.normal);
            auto basis = planet::Tangent::at(axis).axes;
            V side = V(basis[0]) * std::cos(s.yaw) + V(basis[1]) * std::sin(s.yaw);
            if (tree) {
                axis = glm::normalize(axis + side * s.lean);
                side = glm::normalize(side - axis * glm::dot(axis, side));
            }
            const glm::mat4 model({side * (scale * s.spread), 0}, {axis * scale, 0},
                                  {glm::cross(side, axis) * (scale * s.spread), 0},
                                  {planet::relativeFloat(s.position, eye), 1});
            const auto &prototype = geometry(s.kind);
            const auto &mesh = prototype.select(float(range));
            const auto transform = planetToScene * model;
            const bool seen = intersectsFrustum(mesh->bounds, frame.viewProjection * transform);
            const bool shadow = frame.shadows &&
                                intersectsFrustum(mesh->bounds, frame.light.shadowViewProjection * transform);
            if (seen)
                ++frame.visible;
            else
                ++frame.culled;
            if (seen || shadow)
                batches[{s.kind, mesh == prototype.distant, stage, seen, shadow}].push_back(transform);
        }
    }
    NatureCounts counts{};
    for (auto &[key, transforms] : batches) {
        auto [kind, far, stage, seen, shadow] = key;
        const auto &prototype = geometry(kind);
        if (seen)
            counts[unsigned(kind)] += unsigned(transforms.size());
        batch(frame.draws, far ? prototype.distant : prototype.mesh, std::move(transforms), seen, shadow, stage);
    }
    for (auto &[key, clumps] : grass) {
        auto [stage, seen, shadow] = key;
        batch(frame.draws, sedge, std::move(clumps), seen, shadow, stage);
    }
    return counts;
}
} // namespace omg::env
