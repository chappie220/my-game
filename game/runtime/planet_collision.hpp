#pragma once
#include "engine/physics/static_stream.hpp"
#include "engine/streaming/tiles.hpp"

namespace omg::planet {
// One stream owner. Release all views before sync or destruction.
class PlanetCollision {
  public:
    explicit PlanetCollision(const Definition &);
    ~PlanetCollision();
    void sync(const TileStream &);
    physics::rigid::StaticView view() const;
    std::size_t cooks() const;
  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace omg::planet
