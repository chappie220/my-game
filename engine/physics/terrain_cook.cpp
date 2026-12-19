#include "engine/physics/terrain_cook.hpp"
#include <algorithm>
#include <stdexcept>

namespace omg::physics::rigid {
std::optional<ActiveTerrain> ActiveTerrain::capture(const planet::TileStream &stream, planet::Patch patch) {
    for (const auto &lease : stream.active())
        if (lease->patch == patch)
            return ActiveTerrain(lease);
    return std::nullopt;
}

bool ActiveTerrain::current(const planet::TileStream &stream) const {
    const auto &active = stream.active();
    return std::ranges::find(active, tile_) != active.end();
}

std::shared_ptr<const CookedChunk> ActiveTerrain::cookTerrain(std::uint64_t world, BodyId object,
                                                              planet::PlanetFrame placement) const {
    const auto &tile = *tile_;
    const auto [face, level, x, y] = tile.patch.tile;
    const ChunkKey key{world, object, face, level, x, y, tile.patch.stitch};
    const auto tangent = planet::Tangent::at(tile.origin);
    const auto &indices = tile.mesh.indices;
    if (indices.size() % 3 || tile.collision.size() != tile.mesh.vertices.size())
        throw std::invalid_argument("inconsistent terrain collision topology");
    std::vector<WorldTriangle> triangles;
    triangles.reserve(indices.size() / 3);
    for (std::size_t i = 0; i < indices.size(); i += 3) {
        const auto a = indices[i], b = indices[i + 1], c = indices[i + 2];
        const auto id = i / 3;
        triangles.push_back({placement.global(tile.collision.at(a)), placement.global(tile.collision.at(b)),
                             placement.global(tile.collision.at(c)), id});
    }
    return cook(key, tile.checksum, {placement.global(tangent.origin), tangent.axes}, triangles);
}
} // namespace omg::physics::rigid
