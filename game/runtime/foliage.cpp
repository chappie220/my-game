#include "game/runtime/foliage.hpp"
#include "game/runtime/nature_assets.hpp"
#include "game/runtime/nature_maps.hpp"
#include "game/runtime/ground_cover.hpp"
#include "engine/planet/coordinates.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <glm/gtc/matrix_transform.hpp>

namespace omg::env {
using V = glm::vec3;

namespace {
constexpr unsigned variants = 6;
using Forms = std::array<Geometry, variants>;
bool tree(Element kind) { return kind == Element::canopy || kind == Element::secondary; }

const Forms &grasses() {
    static const auto library = [] {
        Forms result;
        for (unsigned i = 0; i < variants; ++i)
            result[i] = {sedgeMesh(i), sedgeMesh(i,false), 11.f};
        return result;
    }();
    return library;
}
} // namespace

float canopyDensity(double distance) {
    const auto range = float(distance);
    return (1.f - .64f * glm::smoothstep(62.f, 315.f, range))
           * (1.f - .74f * glm::smoothstep(260.f, 760.f, range))
           * (1.f - glm::smoothstep(810.f, 1200.f, range));
}

glm::mat4 specimenModel(const Specimen &s, D eye, float growth) {
    V axis(tree(s.kind) ? glm::normalize(s.position) : s.normal);
    const auto basis = planet::Tangent::at(axis).axes;
    V side = V(basis[0]) * std::cos(s.yaw) + V(basis[1]) * std::sin(s.yaw);
    if (tree(s.kind)) {
        axis = glm::normalize(axis + side * s.lean);
        side = glm::normalize(side - axis * glm::dot(axis, side));
    }
    const float scale = s.scale * growth;
    const auto origin = planet::relativeFloat(s.position, eye) - axis * (s.burial * growth);
    return {{side * (scale * s.spread), 0}, {axis * scale, 0},
            {glm::cross(side,axis) * (scale * s.spread), 0}, {origin,1}};
}

struct Foliage::Cached {
    uint64_t surface;
    float limit;
    Stand stand;
    std::optional<std::vector<Tuft>> grass;
    std::vector<uint64_t> halo;
};

const Geometry &Foliage::geometry(Element kind, unsigned variant) {
    static const auto library = [] {
        std::array<Forms, std::tuple_size_v<NatureCounts>> result;
        for (unsigned i = 0; i < result.size(); ++i) {
            const auto element = Element(i);
            for (unsigned j = 0; j < variants; ++j)
                result[i][j] = {natureMesh(element,true,j), natureMesh(element,false,j), tree(element) ? 34.f : 16.f};
        }
        return result;
    }();
    return library[unsigned(kind)][variant];
}

void Foliage::batch(std::vector<Draw> &draws, const std::shared_ptr<const Mesh> &mesh,
                    std::vector<glm::mat4> transforms, bool seen, bool shadow, Stage stage, V tint, bool mossy) {
    static const Material lichen = planetMaterial("mossy", 512);
    auto instances = std::make_shared<const std::vector<glm::mat4>>(std::move(transforms));
    for (const auto &part : mesh->subsets) {
        auto m = mossy && part.materialSlot == unsigned(Surface::granite) ? lichen : natureMaterial(Surface(part.materialSlot));
        if (part.materialSlot == unsigned(Surface::pine)) {
            m.alphaCutoff = .22f;
            m.baseColor = V(.76f,1.f,.93f);
        } else if (part.materialSlot == unsigned(Surface::grass)) {
            m.alphaCutoff = .56f;
        }
        if (m.alphaCutoff > 0) {
            const bool evergreen = part.materialSlot == unsigned(Surface::pine);
            if (stage == Stage::wilting || stage == Stage::autumn)
                m.baseColor *= evergreen ? V(.97f,.89f,.62f) : V(1,.46f,.16f);
            if (stage == Stage::dormant)
                m.baseColor *= evergreen ? V(.79f,.84f,.74f) : V(.62f,.46f,.36f);
        }
        m.baseColor *= tint;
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
    // Root positions must not depend on the hour a patch first streamed in.
    // Use the first complete ecological day for establishment. Live plant
    // stages, growth and senescence still come from the current simulation.
    if (!habitat_) {
        auto seeded = std::make_shared<World>(def,world.grid().front().tile.level,0,world.orbit());
        seeded->advance(24);
        habitat_ = std::move(seeded);
    }
    struct Work {
        planet::Tile patch;
        planet::Lease terrain;
        Local climate;
        unsigned region;
        std::shared_ptr<Cached> result;
    };
    struct Visible {
        planet::Tile patch;
        std::shared_ptr<const Cached> entry;
        unsigned region;
    };
    std::vector<Visible> visible;
    auto pending = std::make_shared<std::vector<Work>>();
    const D camera = glm::normalize(eye);
    const double span = def.radius * std::numbers::pi / (2u << 19);
    // A neighboring LOD change can alter a log's second contact or a tuft's shade.
    // Use a canonical local halo, independent of cover iteration order.
    struct Neighbor {
        D center;
        double radius;
        uint64_t checksum;
    };
    const double fullRange = std::max(94.+span, 36.+3.*span);
    const double shadeRange = 2.*span+4.;
    std::vector<Neighbor> nearby;
    for (const auto &lease : cover) {
        const auto t = lease->patch.tile;
        if (t.level < 13 || t.level > 19) continue;
        const auto d = planet::direction(t);
        const auto radius = span * (1u << (19-t.level));
        if (glm::distance(d,camera)*def.radius < fullRange + shadeRange + radius)
            nearby.push_back({d,radius,lease->checksum});
    }
    for (const auto &lease : cover) {
        const auto t = lease->patch.tile;
        if (t.level < 13 || t.level > 19) continue;
        const unsigned side = 1u << (19 - t.level);
        const double nearest = glm::distance(planet::direction(t), camera) * def.radius - span * side;
        if (nearest > 1200.) continue;
        auto bounds = lease->mesh.bounds;
        bounds.minimum -= V(18);
        bounds.maximum += V(18);
        if (nearest > fullRange &&
            !intersectsFrustum(bounds, frame.viewProjection * planetToScene *
                               glm::translate(glm::mat4(1.f), planet::relativeFloat(lease->origin, eye))))
            continue;
        for (unsigned i = 0; i < side * side; ++i) {
            const planet::Tile patch{t.face, 19, t.x * side + i % side, t.y * side + i / side};
            const D d = planet::direction(patch);
            const double distance = glm::distance(d, camera) * def.radius;
            if (distance > 1200.+span) continue;
            const auto region = world.index(d);
            // Cache tier is only a conservative compute budget. The exact
            // inclusion test uses each individual root's 3D eye distance.
            const float needed = canopyDensity(distance - span);
            const float limit = distance < fullRange ? 1.f : needed > .5f ? .99f :
                                needed > .20f ? .5f : .20f;
            std::vector<uint64_t> halo;
            if (limit == 1.f) {
                for (const auto &[center,radius,checksum] : nearby)
                    if (glm::distance(center,d)*def.radius < shadeRange + radius) halo.push_back(checksum);
                std::ranges::sort(halo);
            }
            // A distant, tree-only neighbor must never determine the grass
            // mask. Within this radius the whole shade halo has full stands.
            const bool groundLayer = t.level == 19 && distance < 31. + span;
            auto it = cache_.find(patch);
            if (it != cache_.end() && it->second->surface == lease->checksum &&
                it->second->limit >= limit && (!groundLayer || it->second->grass) &&
                (limit < 1.f || it->second->halo == halo)) {
                visible.push_back({patch,it->second,region});
                continue;
            }
            auto entry = std::make_shared<Cached>();
            entry->surface = lease->checksum;
            entry->limit = limit;
            if (groundLayer) entry->grass.emplace();
            entry->halo = std::move(halo);
            visible.push_back({patch,entry,region});
            pending->push_back({patch, lease, {}, region, entry});
        }
    }
    std::vector<Task> tasks;
    if (!pending->empty()) {
        const auto climate = habitat_;
        auto leases = std::make_shared<const std::vector<planet::Lease>>(cover.begin(),cover.end());
        // Amortize queue overhead for sparse distant patches. Jobs own all inputs,
        // including the stitched neighbors borrowed for log endpoint checks.
        for (size_t first = 0; first < pending->size(); first += 16)
            tasks.push_back(jobs.submit([first, def, pending, leases, climate] {
                for (auto i = first; i < std::min(first+16,pending->size()); ++i) {
                    auto &w = (*pending)[i];
                    const auto d = planet::direction(w.patch);
                    w.climate = climate->local(d,planet::sample(def,d).height);
                    w.result->stand = diffusionNature(def,*w.terrain,w.patch,w.climate,
                                                     climate->communities()[w.region],w.result->limit,*leases);
                }
            }));
        jobs.submitAfter(tasks, [] {}).get();
        tasks.clear();
        for (const auto &w : *pending) {
            if (!w.result->grass) continue;
            Stand neighbors;
            const auto d = planet::direction(w.patch);
            for (const auto &v : visible)
                if (glm::distance(planet::direction(v.patch),d)*def.radius < shadeRange)
                    neighbors.insert(neighbors.end(), v.entry->stand.begin(), v.entry->stand.end());
            tasks.push_back(jobs.submit([def,w,neighbors=std::move(neighbors)] {
                w.result->grass = groundCover(def,*w.terrain,w.climate,neighbors);
            }));
        }
        if (!tasks.empty()) jobs.submitAfter(tasks, [] {}).get();
        for (const auto &w : *pending) cache_.insert_or_assign(w.patch,w.result);
    }
    std::ranges::sort(visible,{},&Visible::patch);
    if (cache_.size() > visible.size()+2048)
        std::erase_if(cache_, [&](const auto &item) {
            return !std::ranges::binary_search(visible,item.first,{},&Visible::patch);
        });

    using Key = std::tuple<Element,unsigned,bool,Stage,bool,bool,unsigned>;
    std::map<Key,std::vector<glm::mat4>> batches;
    std::map<std::tuple<unsigned,bool,Stage,bool,bool>,std::vector<glm::mat4>> grass;
    auto reserved = [&](D position,double radius) {
        if (roadReserve && roadReserve(position,radius)) return true;
        return std::ranges::any_of(reserves,[&](glm::dvec4 area) {
            return glm::distance(glm::normalize(position),D(area))*def.radius <= area.w + radius;
        });
    };
    auto submit = [&](const Geometry &geometry, float distance, const glm::mat4 &model, auto emit) {
        const auto &mesh = geometry.select(distance);
        const auto transform = planetToScene * model;
        const bool seen = intersectsFrustum(mesh->bounds, frame.viewProjection * transform);
        const bool shadow = frame.shadows &&
                            intersectsFrustum(mesh->bounds,frame.light.shadowViewProjection * transform);
        if (seen) ++frame.visible;
        else ++frame.culled;
        if (seen || shadow) emit(mesh == geometry.distant,seen,shadow,transform);
    };
    for (const auto &[cell,entry,region] : visible) {
        const auto &plants = world.communities()[region].plants;
        const auto &herbs = plants[2];
        if (herbs.stage != Stage::dead && entry->grass &&
            glm::distance(planet::direction(cell),camera)*def.radius < 31. + span) {
            const float biomass = .56f + .44f * std::sqrt(float(herbs.biomass));
            for (const auto &tuft : *entry->grass) {
                const auto rel = planet::relativeFloat(tuft.position, eye);
                const float distance = glm::length(rel);
                if (distance >= 31.f || reserved(tuft.position,.2)) continue;
                const V n = tuft.normal;
                const auto basis = planet::Tangent::at(n).axes;
                const auto side = V(basis[0])*std::cos(tuft.yaw) + V(basis[1])*std::sin(tuft.yaw);
                const auto h = tuft.size * biomass * (1.f - .98f*glm::smoothstep(16.f,31.f,distance));
                const glm::mat4 model({side*tuft.size,0},{n*h,0},{glm::cross(side,n)*tuft.size,0},{rel,1});
                submit(grasses()[tuft.variant],distance,model,[&](bool far,bool seen,bool shadow,auto pose) {
                    grass[{tuft.variant,far,herbs.stage,seen,shadow}].push_back(pose);
                });
            }
        }
        for (const auto &s : entry->stand) {
            const bool woody = tree(s.kind);
            const bool herb = s.kind == Element::fern || s.kind == Element::shrub;
            const double range = glm::distance(s.position,eye);
            if ((woody ? s.priority >= canopyDensity(range) : range > (herb ? 36. : 78.)) ||
                reserved(s.position,s.radius)) continue;
            Stage stage = Stage::mature;
            float growth = 1.f;
            if ((woody && s.variant != 5) || herb) {
                const auto &plant = plants[woody ? 0 : s.kind == Element::shrub ? 1 : 2];
                if (plant.stage == Stage::dead) continue;
                growth = .77f + .23f * std::sqrt(float(plant.biomass));
                stage = plant.stage;
            }
            const auto &prototype = geometry(s.kind,s.variant);
            submit(prototype,float(range),specimenModel(s,eye,growth),[&](bool far,bool seen,bool shadow,auto pose) {
                const unsigned tint = s.tone < .93f ? 0 : s.tone < 1.04f ? 1 : 2;
                batches[{s.kind,s.variant,far,stage,seen,shadow,tint}].push_back(pose);
            });
        }
    }
    NatureCounts counts{};
    constexpr V tones[]{{.69f,.78f,.75f},{.89f,.88f,.81f},{1.f,.96f,.87f}};
    for (auto &[key, transforms] : batches) {
        auto [kind,variant,far,stage,seen,shadow,tone] = key;
        const auto &prototype = geometry(kind,variant);
        if (seen) counts[unsigned(kind)] += unsigned(transforms.size());
        const bool mossy = (kind == Element::boulder || kind == Element::rock) && (variant == 2 || variant == 4);
        batch(frame.draws,far ? prototype.distant : prototype.mesh,std::move(transforms),seen,shadow,stage,tones[tone],mossy);
    }
    for (auto &[key, clumps] : grass) {
        auto [variant,far,stage,seen,shadow] = key;
        const auto &prototype = grasses()[variant];
        batch(frame.draws,far ? prototype.distant : prototype.mesh,std::move(clumps),seen,shadow,stage);
    }
    return counts;
}
} // namespace omg::env
