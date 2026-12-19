#pragma once
#include "engine/physics/static_chunk.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/streaming/tiles.hpp"

namespace omg::physics::rigid {
// Capture and verify on the stream owner. Only the immutable source goes to
// the background cook; discard its result before sealing if current() is false.
class ActiveTerrain {
  public:
    static std::optional<ActiveTerrain> capture(const planet::TileStream &, planet::Patch);
    bool current(const planet::TileStream &) const;
    std::shared_ptr<const CookedChunk> cookTerrain(std::uint64_t world, BodyId object,
                                                   planet::PlanetFrame placement = {}) const;

  private:
    explicit ActiveTerrain(planet::Lease tile) : tile_(std::move(tile)) {}
    planet::Lease tile_;
};
} // namespace omg::physics::rigid
