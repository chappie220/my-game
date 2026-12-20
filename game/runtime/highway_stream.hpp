#pragma once
#include "engine/renderer/render_world.hpp"
#include "engine/threading/task_system.hpp"
#include "game/runtime/highway_slice.hpp"
#include "game/runtime/planet_collision.hpp"
#include "game/runtime/planet_interchange.hpp"

namespace omg::city {
struct Snapshot;
}
namespace omg::planet {
using Portal = settlement::walkable::HighwayPortal;
struct RoadPage {
  unsigned key;
  HighwaySlice slice;
  std::span<const physics::rigid::WorldTriangle> street;
};

// Survey ownership is fixed before any terrain, mesh or collision worker
// starts.
class HighwayAtlas {
  std::shared_ptr<const city::ContinentalNetwork> roads_;
  std::vector<Portal> portals_;
  std::map<city::Id, std::vector<physics::rigid::WorldTriangle>> aprons_;

public:
  HighwayAtlas(std::shared_ptr<const city::ContinentalNetwork>,
               std::span<const Portal> = {});
  HighwayAtlas(std::shared_ptr<const city::ContinentalNetwork>,
               std::span<const Portal>, const city::Snapshot &);
  std::vector<RoadPage> query(glm::dvec3 center, double radius) const;
  void grade(Terrain &) const;
  std::span<const Portal> portals() const { return portals_; }
};
struct RoadWork {
  double meshMs{}, cookMs{};
  std::size_t built{}, retired{}, bytes{}, active{};
};
class HighwayStream {
  struct Impl;
  std::unique_ptr<Impl> impl_;

public:
  HighwayStream(TaskSystem &, const Definition &,
                std::shared_ptr<const HighwayAtlas>);
  ~HighwayStream();
  void update(glm::dvec3 center, double range);
  RoadCover cover() const;
  bool settled() const;
  RoadWork work() const;
  bool reserved(glm::dvec3 position, double radius) const;
  std::optional<Hit> deck(glm::dvec3 near, double reach) const;
  void draw(Frame &, glm::dvec3 origin, glm::dmat3 axes = glm::dmat3(1.)) const;
};

struct HighwayView {
  glm::dvec3 position, forward;
  bool walking;
};
std::optional<HighwayView> highwayView(const Definition &,
                                       const city::ContinentalNetwork &,
                                       std::string_view);
} // namespace omg::planet
