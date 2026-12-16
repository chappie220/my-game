#include "engine/environment/diffusion_nature.hpp"
#include "engine/diffusion/dit.hpp"
#include "engine/terrain/collision.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::env {
namespace {
constexpr unsigned slots = 24, features = 14;

const dit::Model &natureModel() {
    static const auto model = [] {
        auto m = dit::Model::load(OMG_DIFFUSION_ASSETS "/nature/nature_fp16.bin");
        if (m.slots() != slots || m.features() != features || m.conditions() != Habitat{}.encode().size() ||
            m.categories() != 7)
            throw std::invalid_argument("incompatible nature DiT");
        return m;
    }();
    return model;
}

Habitat habitat(const planet::Definition &def, planet::Tile patch, const Local &climate,
                const std::array<D, 4> &corners) {
    const auto center = planet::direction(patch);
    const auto s = sample(def, center);
    // Express the downhill tangent in the token grid, including the skew
    // of the two coordinate lines close to cube corners and on polar faces.
    const auto du = planet::direction(patch, 16, 8) - planet::direction(patch, 0, 8);
    const auto dv = planet::direction(patch, 8, 16) - planet::direction(patch, 8, 0);
    const auto slope = glm::length(glm::cross(center, s.normal));
    const glm::dvec2 downhill{glm::dot(s.normal, glm::cross(dv, center)),
                              glm::dot(s.normal, glm::cross(center, du))};
    const auto aspect = downhill / std::max(glm::length(downhill), .005 * glm::length(du));
    double curvature = 0;
    for (auto corner : corners)
        curvature += sample(def, corner).height - s.height;
    return {float(s.height), float(slope), float(aspect.x), float(aspect.y), float(std::tanh(curvature * .25)),
            float(climate.temperature), float(climate.humidity), float(climate.vegetation), float(climate.autumn),
            float(climate.wet), std::max(s.incision, float(std::exp(-s.height / 22)))};
}

// Prefer confident layouts with fewer crowding conflicts under the larger search budgets.
double score(void *, std::span<const float> data) {
    double quality = 0;
    for (unsigned i = 0; i < slots; ++i) {
        auto a = data.subspan(i * features, features);
        if (a[13] <= 0)
            continue;
        quality += std::min(a[13], 1.f);
        for (unsigned j = 0; j < i; ++j) {
            auto b = data.subspan(j * features, features);
            float dx = a[7] - b[7], dy = a[8] - b[8];
            if (b[13] > 0 && dx * dx + dy * dy < .0144f)
                quality -= 1;
        }
    }
    return quality;
}

std::array<float, slots * features> predict(const planet::Definition &def, planet::Tile patch, Habitat h) {
    const auto &m = natureModel();
    thread_local dit::Arena arena(m, dit::Effort::Ultra);
    std::array<float, slots * features> out;
    const uint64_t address = (uint64_t(patch.face) << 56) | (uint64_t(patch.level) << 48)
                            | (uint64_t(patch.x) << 24) | patch.y;
    const auto seed = (def.seed * 0x9e3779b97f4a7c15ULL) ^ address;
    // The training slots are ordered by seed shadow. Vary the patch frame
    // coherently, including its conditioning aspect and the predicted yaw.
    const auto phase = uint32_t(((seed ^ (seed >> 29)) * 0xbf58476d1ce4e5b9ULL) >> 40);
    const float angle = phase * (2 * std::numbers::pi_v<float> * 0x1p-24f);
    const auto c = std::cos(angle), s = std::sin(angle);
    auto rotate = [c](float &x, float &y, float sine) {
        const auto u = c*x - sine*y;
        y = sine*x + c*y;
        x = u;
    };
    rotate(h.east, h.north, -s);
    m.sample_effort(arena, h.encode(), seed, out, def.effort, {nullptr, score});
    for (unsigned i = 0; i < slots; ++i) {
        auto *slot = out.data() + i*features;
        rotate(slot[7], slot[8], s);
        slot[12] += angle / std::numbers::pi_v<float>;
    }
    return out;
}
} // namespace

Stand diffusionNature(const planet::Definition &def, const planet::Terrain &tile, planet::Tile patch,
                      const Local &climate) {
    assert(patch.level == 19);
    // Reserve a metric footprint inside the four bounding great circles. This also
    // separates adjacent patches across cube seams without a neighbor residency dependency.
    const std::array<D, 4> corners{planet::direction(patch, 0, 0), planet::direction(patch, 16, 0),
                                   planet::direction(patch, 16, 16), planet::direction(patch, 0, 16)};
    const auto h = habitat(def, patch, climate, corners);
    const auto data = predict(def, patch, h);
    std::array<D, 4> planes;
    for (unsigned i = 0; i < 4; ++i)
        planes[i] = glm::normalize(glm::cross(corners[i], corners[(i + 1) % 4] - corners[i]));

    Stand stand;
    stand.reserve(slots);
    for (unsigned i = 0; i < slots; ++i) {
        const auto *s = data.data() + i * features;
        if (s[13] <= 0)
            continue;
        const auto kind = Element(std::max_element(s, s + 7) - s);
        const bool woody = kind == Element::canopy || kind == Element::secondary;
        const bool mineral = kind == Element::rock || kind == Element::boulder;
        if (!mineral && (h.vegetation <= 0 || h.temperature < 258))
            continue;
        const float scale = 1.f + .36f * std::tanh(s[9]);
        const float spread = 1.f + .3f * std::tanh(s[10]);
        const float lean = .08f * std::tanh(s[11]), yaw = std::numbers::pi_v<float> * s[12];
        const double radius = scale * std::max(1.f, spread) *
                              (mineral ? .9 : woody ? .34 : kind == Element::log ? 1.23 : .13);
        const double x = .5 + .25 * s[7], y = .5 + .25 * s[8];
        if (x <= 0 || x >= 1 || y <= 0 || y >= 1)
            continue;
        const D up = glm::normalize(glm::mix(glm::mix(corners[0], corners[1], x),
                                             glm::mix(corners[3], corners[2], x), y));
        if (std::ranges::any_of(planes, [&](D p) { return glm::dot(up, p) * def.radius < radius; }))
            continue;
        if (std::ranges::any_of(stand, [&](const Specimen &other) {
                return glm::distance(up, glm::normalize(other.position)) * def.radius < radius + other.radius;
            }))
            continue;
        const auto hit = ground(def, tile, up).value(); // Interior rays must hit the stitched surface.
        const double altitude = glm::length(hit.position) - def.radius;
        if (altitude <= 0 || sample(def, up).water > (mineral ? .5f : .01f))
            continue;
        const double cosine = glm::dot(up, hit.normal);
        if ((woody && (cosine < .82 || altitude > species[0].altitude)) ||
            (!mineral && cosine < .63))
            continue;
        stand.push_back({kind, hit.position, hit.normal, scale, spread, lean, yaw, radius});
    }
    return stand;
}
} // namespace omg::env
