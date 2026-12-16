#include "engine/terrain/diffusion_terrain.hpp"
#include "engine/diffusion/dit.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace omg::planet {
namespace {
constexpr unsigned side = 4, channels = 4, stride = cells + 1;
using State = std::array<float, side * side * channels>;
using D = glm::dvec3;

const dit::Model &model() {
    static const dit::Model weights = [] {
        auto m = dit::Model::load(std::filesystem::path(OMG_DIFFUSION_ASSETS) / "terrain/terrain_fp16.bin");
        if (m.slots() != side * side || m.categories() != 0 || m.features() != channels ||
            m.conditions() != 10)
            throw std::invalid_argument("incompatible landform model");
        return m;
    }();
    return weights;
}

// Higher tiers trade off mean drift and excessive local cuts. The erosion
// simulator supervises residual relief relative to its own spatial mean.
double score(void *, std::span<const float> state) {
    double sum = 0., penalty = 0.;
    for (unsigned i = 0; i < state.size(); i += channels) {
        double z = state[i];
        sum += z;
        for (unsigned j : {channels, channels * side}) {
            if ((i / j) % side == 0)
                continue;
            const double jump = std::max(0., std::abs(z - state[i - j]) - 1.);
            penalty += jump * jump;
        }
    }
    return -penalty - sum * sum / (side * side);
}

// Bilinear interpolation between token centres with constant extension
// through the final half token. The projector tapers to the skeleton there.
glm::dvec4 decode(const State &patch, unsigned i, unsigned j) {
    auto coordinate = [](unsigned v) {
        return std::clamp(double(v * side) / cells - .5, 0., double(side - 1));
    };
    const double x = coordinate(i), y = coordinate(j);
    const unsigned a = std::min(unsigned(x), side - 2), b = std::min(unsigned(y), side - 2);
    auto row = [&](unsigned r) {
        const auto *p = patch.data() + (r * side + a) * channels;
        glm::dvec4 result;
        for (unsigned c = 0; c < channels; ++c)
            result[c] = std::lerp(double(p[c]), double(p[c + channels]), x - a);
        return result;
    };
    return glm::mix(row(b), row(b + 1), y - b);
}
} // namespace

void diffuseTerrain(const Definition &world, Tile tile, Landform kind, std::span<Surface> field,
                    std::span<D> positions) {
    constexpr unsigned middle = stride * stride / 2;
    const auto &center = field[middle];
    const double spanX = glm::distance(positions[cells], positions[0]);
    const double spanY = glm::distance(positions[stride * cells], positions[0]);
    const double x = (field[middle + cells / 2].height - field[middle - cells / 2].height) / spanX;
    const double y = (field[middle + stride * cells / 2].height -
                      field[middle - stride * cells / 2].height) / spanY;
    const double grade = std::hypot(x, y);
    // Suppress ill-defined aspect continuously on sub-percent grades.
    const double scale = std::max(.01, grade);
    const auto condition = terrainCondition(kind, float(x / scale), float(y / scale), float(grade),
                                            center.incision, float(center.height));

    const auto &net = model();
    thread_local dit::Arena arena(net, dit::Effort::Ultra);
    const uint64_t address = uint64_t(tile.face) << 53 | uint64_t(tile.level) << 48 |
                             uint64_t(tile.x) << 24 | tile.y;
    State patch;
    net.sample_effort(arena, condition, world.seed ^ (address * 0x9e3779b97f4a7c15ull), patch,
                      world.effort, {nullptr, score});

    // Preserve the exact integer-grid skeleton on the whole border, including
    // omitted stitch vertices. Neither material nor normals cross this ring.
    std::array<double, stride * stride> delta{};
    const double amplitude = std::min(48., .72 * std::min(spanX, spanY) / cells);
    for (unsigned j = 1; j < cells; ++j)
        for (unsigned i = 1; i < cells; ++i) {
            const unsigned k = j * stride + i;
            auto &s = field[k];
            if (s.water > 0.f)
                continue;
            auto edge = [](unsigned n) {
                return glm::smoothstep(0., 4., double(std::min(n, cells - n)));
            };
            const double fade = edge(i) * edge(j) * glm::smoothstep(8., 32., s.height);
            const auto token = decode(patch, i, j);
            const double depth = std::clamp(.5 + .5 * token.z, 0., 1.);
            const double exposure = std::clamp(.5 + .5 * token.y, 0., 1.);
            const double soil = std::clamp(.5 + .5 * token.w, 0., 1.);
            const D up = glm::normalize(positions[k]);
            // The settlement survey defines continuous pads at grade <= .045.
            const double rugged = glm::smoothstep(.045, .18, glm::length(glm::cross(up, s.normal)));
            delta[k] = fade * rugged * std::min(amplitude, .25 * s.height) *
                       std::tanh(token.x - .8 * depth);
            positions[k] += delta[k] * up;
            s.height += delta[k];

            const D stone{.33, .24, .18}, silt{.39, .255, .125};
            const auto strata = glm::mix(D(s.color), stone, exposure * (.09 + .47 * rugged));
            const auto tint = glm::mix(strata, silt, soil * .25) * (1. - .22 * depth);
            s.color = glm::vec3(glm::mix(D(s.color), tint, fade * (1. - .8 * s.snow)));
        }

    // Central differences of the displacement in the actual cube-face metric.
    // Transport the original metre-scale skeleton normal by the inverse
    // transpose, preserving detail below the mesh sampling interval.
    for (unsigned j = 1; j < cells; ++j)
        for (unsigned i = 1; i < cells; ++i) {
            const unsigned k = j * stride + i;
            if (delta[k] == 0.)
                continue;
            const D u = positions[k + 1] - positions[k - 1];
            const D v = positions[k + stride] - positions[k - stride];
            const D n = glm::normalize(positions[k]);
            const D grad = ((delta[k + 1] - delta[k - 1]) * glm::cross(v, n) +
                            (delta[k + stride] - delta[k - stride]) * glm::cross(n, u)) /
                           glm::dot(glm::cross(u, v), n);
            auto &normal = field[k].normal;
            normal = glm::normalize(normal - glm::dot(normal, n) * grad);
        }
}
} // namespace omg::planet
