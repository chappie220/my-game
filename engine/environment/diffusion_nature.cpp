#include "engine/environment/diffusion_nature.hpp"
#include "engine/diffusion/dit.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/terrain/collision.hpp"
#include "engine/terrain/hydrograph.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace omg::env {
namespace {
constexpr unsigned slots = 24, features = 14;
constexpr float turn = 2.f * std::numbers::pi_v<float>;

uint64_t mix(uint64_t x) {
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
float draw(uint64_t id, unsigned channel) {
    return float(mix(id + channel * 0x9e3779b97f4a7c15ULL) >> 40) * 0x1p-24f;
}

// Evaluate in 3D planet coordinates: no face-dependent noise frames.
double noise(D p, uint64_t key) {
    const D i = glm::floor(p);
    const D t = glm::smoothstep(D(0.), D(1.), p - i);
    constexpr uint64_t x = 0x9e3779b97f4a7c15ULL, y = 0xd1b54a32d192ed03ULL, z = 0xca5a826395121157ULL;
    key += int64_t(i.x) * x + int64_t(i.y) * y + int64_t(i.z) * z;
    auto line = [&](uint64_t k) { return glm::mix(double(draw(k, 0)), double(draw(k + x, 0)), t.x); };
    auto plane = [&](uint64_t k) { return glm::mix(line(k), line(k + y), t.y); };
    return glm::mix(plane(key), plane(key + z), t.z);
}

double grove(D p, uint64_t seed) {
    const auto q = p / 128.;
    p += 48. * D{noise(q, seed), noise(q, seed + 1), noise(q, seed + 2)};
    return .57 * noise(p / 84., seed + 3) + .30 * noise(p / 31., seed + 4) +
           .13 * noise(p / 11., seed + 5);
}

// Slot-DiT supplies a library of relative understory shoots. Sampling a whole
// new conditioned set on either side of a boundary would invalidate spacing.
struct Shoot {
    double along, across;
    float scale, spread;
};
using Cloud = std::array<Shoot, slots>;
Cloud generateShoots(dit::Effort effort) {
    static const auto model = [] {
        auto m = dit::Model::load(OMG_DIFFUSION_ASSETS "/nature/nature_fp16.bin");
        if (m.slots() != slots || m.features() != features || m.conditions() != Habitat{}.encode().size() ||
            m.categories() != 7)
            throw std::invalid_argument("incompatible nature DiT");
        return m;
    }();
    dit::Arena arena(model, effort);
    std::array<float, slots * features> data;
    auto score = [](void *, std::span<const float> set) {
        double sum = 0;
        for (unsigned i = 0; i < slots; ++i)
            sum += std::max(set[i * features + 2], set[i * features + 3]);
        return sum;
    };
    constexpr Habitat woodland{520, .12f, 1, 0, .1f, 291, .62f, .64f, 0, .5f, .25f};
    model.sample_effort(arena, woodland.encode(), 74821, data, effort, {nullptr, score});
    Cloud result;
    for (unsigned i = 0; i < slots; ++i) {
        const float *s = data.data() + features * i;
        result[i] = {1.45 * std::tanh(s[7]), 1.45 * std::tanh(s[8]),
                     .76f + .30f * std::tanh(s[9]), 1.f + .25f * std::tanh(s[10])};
    }
    return result;
}
template <dit::Effort tier> const Cloud &palette() {
    static const Cloud set = generateShoots(tier);
    return set;
}
const Cloud &shoots(dit::Effort effort) {
    // One immutable palette per configured inference tier, shared by all workers.
    using enum dit::Effort;
    switch (effort) {
    case Low: return palette<Low>();
    case Medium: return palette<Medium>();
    case High: return palette<High>();
    case VeryHigh: return palette<VeryHigh>();
    case Ultra: return palette<Ultra>();
    }
    std::unreachable();
}

enum class Layer { tree, mineral, timber, herb, gravel };
struct Seed {
    D up;
    Layer layer;
    uint64_t id;
    double radius;
    float scale, spread, priority;
};

// Generate raw candidates independent of climate, terrain LOD, or which neighbors
// are resident. Suppression compares these envelopes *before* habitat rejection.
struct Bed {
    static constexpr unsigned anchors = 16;
    static constexpr unsigned perCell = anchors * 3;
    std::array<Seed, 9 * perCell> seeds;
    unsigned count = 0;
    std::array<D, 4> planes;
    explicit Bed(planet::Tile patch) {
        const std::array<D, 4> corners{direction(patch, 0, 0), direction(patch, 16, 0),
                                       direction(patch, 16, 16), direction(patch, 0, 16)};
        for (unsigned i = 0; i < 4; ++i)
            planes[i] = glm::normalize(glm::cross(corners[i], corners[(i + 1) % 4] - corners[i]));
    }
    bool outside(D up, double angular) const {
        for (D n : planes)
            if (glm::dot(n, up) < -angular)
                return true;
        return false;
    }

    void scatter(const planet::Definition &def, planet::Tile cell, const Cloud *cloud) {
        const D sw = direction(cell, 0, 0), se = direction(cell, 16, 0);
        const D nw = direction(cell, 0, 16), ne = direction(cell, 16, 16);
        const uint64_t key = def.seed ^ (uint64_t(cell.face) << 52) ^ (uint64_t(cell.x) << 30) ^
                             (uint64_t(cell.y) << 8);
        for (unsigned i = 0; i < anchors; ++i) {
            const auto id = mix(key ^ i);
            const float roll = draw(id, 0);
            const Layer layer = roll < .57f ? Layer::tree : roll < .91f ? Layer::mineral : Layer::timber;
            // Open interval (no ambiguous face ownership at exactly 0 or 1).
            const double u = (i % 4 + 0x1p-20 + (1. - 0x1p-19) * draw(id, 1)) * .25;
            const double v = (i / 4 + 0x1p-20 + (1. - 0x1p-19) * draw(id, 2)) * .25;
            const D up = glm::normalize(glm::mix(glm::mix(sw, se, u), glm::mix(nw, ne, u), v));
            // Soft tree competition reaches 6.5 m. Shoots travel at most
            // 2.06 m and collide only within 2.3 m, even across a seam.
            if (outside(up, 6.6 / def.radius))
                continue;
            const float spread = .76f + .47f * draw(id, 3);
            const float size = layer == Layer::tree ? .74f + .60f * draw(id, 4)
                             : layer == Layer::timber ? .68f + .51f * draw(id, 4)
                             : .45f + 1.52f * draw(id, 4) * draw(id, 4);
            const auto radius = (layer == Layer::tree ? .38 : layer == Layer::timber ? 1.22 : .82) *
                                size * std::max(1.f, spread);
            const auto priority = draw(id, 5) * (1.f - .32f * glm::smoothstep(.6f, 1.56f, size * spread));
            seeds[count++] = {up, layer, id, radius, size, spread, priority};
            if (!cloud || outside(up, 4.5 / def.radius))
                continue;
            // Shoots can cross a patch boundary. The radial address, not the
            // parent plant or upload order, selects the one rendering owner.
            const auto side = glm::normalize(glm::cross(glm::cross(up, se - sw), up));
            const auto across = glm::cross(up, side);
            const double yaw = turn * draw(id, 6);
            const auto x = std::cos(yaw) * side + std::sin(yaw) * across;
            const auto z = glm::cross(up, x);
            for (unsigned j = 1; j <= 2; ++j) {
                const auto bud = mix(key ^ (i + anchors * j));
                const auto &shoot = (*cloud)[bud % slots];
                const D direction = glm::normalize(up + (shoot.along * x + shoot.across * z) / def.radius);
                if (layer == Layer::mineral && draw(bud, 0) < .33f) {
                    const float gravel = .32f * shoot.scale;
                    seeds[count++] = {direction, Layer::gravel, bud, .82 * gravel * std::max(1.f, shoot.spread),
                                      gravel, shoot.spread, draw(bud, 1)};
                } else
                    seeds[count++] = {direction, Layer::herb, bud, .16 * shoot.scale * shoot.spread,
                                      shoot.scale, shoot.spread, draw(bud, 0)};
            }
        }
    }

    // Matérn type II. A local winner retains its best potential mother-tree shade.
    std::optional<double> canopy(const Seed &s, double radius) const {
        double shade = 0;
        for (unsigned i = 0; i < count; ++i) {
            const auto &other = seeds[i];
            const bool shoot = s.layer == Layer::herb || s.layer == Layer::gravel;
            const bool otherShoot = other.layer == Layer::herb || other.layer == Layer::gravel;
            if (shoot == otherShoot ? other.id <= s.id : otherShoot)
                continue;
            double margin = s.radius + other.radius;
            if (s.layer == Layer::tree && other.layer == Layer::tree)
                margin = (s.scale * s.spread + other.scale * other.spread) *
                         (1.25 + .72 * draw(s.id, 7));
            const D delta = (s.up - other.up) * radius;
            const double squared = glm::dot(delta, delta);
            if (squared < margin * margin)
                return {};
            if (s.layer == Layer::herb && other.layer == Layer::tree) {
                const double reach = 3.25 * other.scale * other.spread;
                shade = std::max(shade, 1. - squared / (reach * reach));
            }
        }
        return shade;
    }
};

void scatterHalo(Bed &bed, const planet::Definition &def, planet::Tile center, const Cloud *cloud) {
    using namespace planet;
    for (auto e : {Left, Right, Top, Bottom})
        bed.scatter(def, neighbor(center, e), cloud);
    // Fold only the last step onto another cube face. A cube vertex
    // belongs to three faces and has no fourth (diagonal) neighbor.
    for (auto x : {Left, Right})
        for (auto y : {Bottom, Top}) {
            auto a = neighbor(center, x), b = neighbor(center, y);
            if (a.face == center.face)
                bed.scatter(def, neighbor(a, y), cloud);
            else if (b.face == center.face)
                bed.scatter(def, neighbor(b, x), cloud);
        }
}

struct Site {
    const planet::Definition &def;
    const planet::Terrain &tile;
    std::span<const planet::Lease> cover;
    const Local &climate;
    const Community &community;

    // Compare the two real endpoints against the stitched triangles.
    // A log extending outside available cover has no verified seat.
    bool layLog(Specimen &s, D up, double cosine) const {
        if (cosine < .86)
            return false;
        const auto axes = planet::Tangent::at(s.normal).axes;
        if (cosine < .9999) {
            const D contour = glm::cross(s.normal, up);
            s.yaw = float(std::atan2(glm::dot(axes[1], contour), glm::dot(axes[0], contour))) +
                    .38f * (draw(s.variant + 1, 4) - .5f);
        }
        const D along = axes[0] * std::cos(double(s.yaw)) + axes[1] * std::sin(double(s.yaw));
        s.burial = .055f * s.scale;
        for (double side : {-1.1, 1.1}) {
            const D tip = s.position + along * (side * s.scale * s.spread);
            auto contact = ground(def, tile, tip);
            if (!contact) {
                for (const auto &neighbor : cover) {
                    const auto owner = neighbor->patch.tile;
                    if (planet::locate(tip, owner.level) == owner) {
                        contact = ground(def, *neighbor, tip);
                        break;
                    }
                }
            }
            if (!contact || glm::distance(contact->position, tip) > .04 * s.scale ||
                glm::length(contact->position) <= def.radius)
                return false;
        }
        return true;
    }

    std::optional<Specimen> plant(const Seed &seed, double canopy) const {
        const D up = seed.up;
        const auto id = seed.id;
        const auto terrain = sample(def, up);
        const bool mineral = seed.layer == Layer::mineral || seed.layer == Layer::gravel;
        if (terrain.height <= 0 || terrain.water > (mineral ? .5f : .01f))
            return {};
        const auto altitude = terrain.height;
        const auto &w = community.weights;
        const auto damp = .32 * climate.wet + .45 * climate.humidity + .23 * terrain.incision;
        const auto coverNoise = grove(up * def.radius, def.seed);
        const auto edge = glm::smoothstep(.24, .71, coverNoise + .27 * damp);
        const bool shore = terrain.sand > .45f || terrain.height < 20.;
        const bool cliff = terrain.rock >= .48f;
        const float roll = draw(id, 8);
        float size = seed.scale;
        unsigned variant = unsigned(draw(id, 9) * 6);
        float yaw = draw(id, 10) * turn;
        float burial = 0;
        Element kind;
        if (mineral) {
            // Exposed scree, river gravel and shore reefs form connected bands.
            const auto slope = glm::length(glm::cross(up, terrain.normal));
            // Signed cross-section through this point, independent of render LOD.
            const D step = (4. / def.radius) * planet::Tangent::at(up).axes[0];
            const auto hollow = std::tanh(sample(def, up - step).height +
                                          sample(def, up + step).height - 2. * altitude);
            const auto deposit = .14 + terrain.gravel + terrain.rock + .53 * terrain.sand +
                                 .45 * terrain.incision + .70 * (1. - edge) + .46 * slope + .25 * hollow;
            if (roll > deposit + .32 * (seed.layer == Layer::gravel))
                return {};
            kind = size > .83f ? Element::boulder : Element::rock;
            if (shore)
                variant = draw(id, 12) < .54f ? 3 : 5;
            else if (terrain.incision > .32)
                variant = 3;
            else if (cliff)
                variant = draw(id, 12) < .5f ? 1 : 0;
            else if (damp > .42 && draw(id, 11) < damp)
                variant = draw(id, 12) < .5f ? 2 : 4;
        } else {
            if (terrain.ice > .02f || terrain.snow > .65f ||
                (seed.layer != Layer::timber && (shore || climate.vegetation <= 0 ||
                                                 climate.temperature < 258)))
                return {};
            const double light = .8 + .2 * community.growingLight;
            const double vigor = light * (.18 + .82 * terrain.vegetation) *
                                 (.42 + .58 * climate.vegetation + .58 * damp);
            if (seed.layer == Layer::tree) {
                if (cliff || altitude > species[0].altitude || terrain.soil < .12f)
                    return {};
                const auto woodland = 1. + .35 * (w[0] + w[1] + w[2] + w[9]) -
                                      .42 * (w[3] + w[4] + w[5]) - .75 * (w[6] + w[7] + w[10]);
                if (roll > woodland * vigor * (.1 + 1.1 * edge) * (1. - terrain.snow))
                    return {};
                const bool cold = (community.days && community.zone == Zone::polar) ||
                                  community.zone == Zone::boreal || climate.temperature < 278 ||
                                  altitude > 2200. || terrain.snow > .1f;
                const auto broadleaf = .43 + .28 * w[0] + .25 * w[9] - .18 * w[8];
                kind = cold || draw(id, 11) > broadleaf ? Element::canopy : Element::secondary;
                if (cold) {
                    variant = altitude > 2400. || terrain.snow > .1f ? (variant < 4 ? 3 : 5) : variant % 2;
                    size *= .78f;
                } else if (variant == 5 && draw(id, 12) > .24f)
                    variant = kind == Element::canopy ? 2 : 0;
                else if (community.zone == Zone::tropical && w[0] + w[4] > .4)
                    variant = 4;
            } else if (seed.layer == Layer::herb) {
                const double shade = edge * (.25 + .75 * canopy) * (.5 + .5 * climate.vegetation);
                if (roll > vigor * (.46 + .6 * shade) + .15 * terrain.rock)
                    return {};
                kind = cliff || draw(id, 11) > damp + .35 * shade ? Element::shrub : Element::fern;
                if (cliff) {
                    size *= .42f;
                    variant = 3;
                }
                burial = .026f * size;
            } else {
                if (cliff || (!shore && roll > .15 + .55 * edge))
                    return {};
                kind = Element::log;
            }
            if (planet::waterColumn(def, up, terrain))
                return {};
        }
        const auto hit = ground(def, tile, up).value();
        const double cosine = glm::dot(up, hit.normal);
        const double slope = glm::length(glm::cross(up, hit.normal));
        const double level = glm::length(hit.position) - def.radius;
        if (level <= 0 || (!mineral && cosine < .63))
            return {};
        if (mineral) {
            burial = size * (.90f * (.25f + .20f * float(slope)) - .01f);
        } else if (seed.layer == Layer::tree) {
            if (cosine < .82 || level > species[0].altitude)
                return {};
            burial = float(.36 * size * seed.spread * slope / cosine + .045);
        }
        Specimen result{kind, hit.position, hit.normal, size, seed.spread, .044f * (draw(id, 13) - .5f),
                        yaw, seed.radius, variant, burial, seed.priority, .82f + .33f * draw(id, 14)};
        if (kind == Element::log && !layLog(result, up, cosine))
            return {};
        return result;
    }
};
} // namespace

Stand diffusionNature(const planet::Definition &def, const planet::Terrain &tile, planet::Tile patch,
                      const Local &climate, const Community &community, float maxPriority,
                      std::span<const planet::Lease> cover) {
    assert(patch.level == 19);
    // Keep at least 16 m nominal pitch, including small-radius planets.
    auto cell = patch;
    while (def.radius * std::numbers::pi / (2u << cell.level) < 16.)
        cell = {cell.face, cell.level - 1, cell.x >> 1, cell.y >> 1};
    const auto *cloud = maxPriority < 1.f ? nullptr : &shoots(def.effort);
    Bed bed(patch);
    bed.scatter(def, cell, cloud);
    if (!cloud && std::none_of(bed.seeds.begin(), bed.seeds.begin() + bed.count, [&](const Seed &s) {
            return s.layer == Layer::tree && s.priority < maxPriority;
        }))
        return {};
    const auto own = bed.count;
    scatterHalo(bed, def, cell, cloud);
    const Site site{def, tile, cover, climate, community};
    Stand stand;
    for (unsigned i = 0; i < bed.count; ++i) {
        const auto &s = bed.seeds[i];
        if (!cloud && (s.layer != Layer::tree || s.priority >= maxPriority))
            continue;
        if (s.layer == Layer::herb || s.layer == Layer::gravel || cell != patch) {
            if (planet::locate(s.up, 19) != patch)
                continue;
        } else if (i >= own)
            continue;
        const auto shade = bed.canopy(s, def.radius);
        if (!shade)
            continue;
        if (auto candidate = site.plant(s, *shade))
            stand.push_back(*candidate);
    }
    return stand;
}
} // namespace omg::env
