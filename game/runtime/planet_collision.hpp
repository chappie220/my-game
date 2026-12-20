#pragma once
#include "engine/physics/static_stream.hpp"
#include "engine/streaming/tiles.hpp"

namespace omg::planet {
// A complete bubble of cooked page and ramp geometry. A pending bubble
// withdraws the cover atomically until all required geometry is available.
struct RoadCover {
    std::span<const std::shared_ptr<const physics::rigid::CookedChunk>> chunks;
    bool pending{};
};

// One stream owner. Release all views before sync or destruction.
class PlanetCollision {
  public:
    explicit PlanetCollision(const Definition &);
    ~PlanetCollision();
    void sync(const TileStream &, RoadCover = {});
    physics::rigid::StaticView view() const;
    std::size_t cooks() const;
    bool awaitingRoads() const;
  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace omg::planet
