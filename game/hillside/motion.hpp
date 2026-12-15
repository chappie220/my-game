#pragma once

#include "game/gameplay/neighborhood.hpp"
#include "game/hillside/scene.hpp"
#include <functional>
#include <memory>
#include <string_view>

namespace omg::planet { struct SavedDoor; }

namespace omg::hillside {
struct TravelStats {
  unsigned ticks{}, climbed{}, descended{}, opened{}, blockedClosures{};
  double pathLength{}, maxRise{};
};

// Same intent, fixed-step walk and round body as --play. Bind only after the
// style pack has been applied. The immutable scene must outlive its controller.
class Motion {
public:
  using Observer = std::function<void(const Motion &)>;
  explicit Motion(const SceneData &);
  Motion(SceneData &&) = delete;
  ~Motion();
  Motion(Motion &&) noexcept;
  Motion &operator=(Motion &&) noexcept;
  void step(city::home::Intent, double dt);
  std::vector<planet::SavedDoor> saveDoors() const;
  void restoreDoors(std::span<const planet::SavedDoor>);
  std::span<const city::home::DoorEvent> events() const;
  double opening() const;
  int floor() const;
  Point feet() const;
  Point streetAnchor() const;
  double streetSurface(Point point) const;
  bool adopt(Point feet,Point facing);
  Point eye() const;
  Point facing() const;
  void lookAt(Point);
  int target() const;
  bool locked() const;
  bool peeking() const;
  bool blocked() const;
  bool standing() const;
  void stopPeering();
  Box leaf(std::size_t index) const;
  double open(std::size_t index) const;
  int hingeSign(std::size_t index) const;
  const TravelStats &stats() const;
  // On a fresh controller, replay actual input ticks, not camera teleports.
  bool travel(std::string_view destination, Observer afterTick = {});

private:
  struct State;
  const SceneData &scene() const;
  bool freeAt(Point) const;
  std::unique_ptr<State> state_;
};
} // namespace omg::hillside
