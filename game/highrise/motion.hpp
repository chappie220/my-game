#pragma once

#include "game/gameplay/neighborhood.hpp"
#include "game/highrise/scene.hpp"
#include <functional>
#include <memory>
#include <string_view>

namespace omg::planet { struct SavedDoor; }

namespace omg::highrise {
struct TravelStats {
    unsigned ticks{}, climbed{}, descended{}, opened{}, blockedClosures{}, visited{}, rides{};
    double pathLength{}, maxRise{};
};

// Bind after the structure is complete. The immutable Scene must outlive Motion.
class Motion {
public:
    using Observer = std::function<void(const Motion &)>;
    explicit Motion(const Scene &, bool residentAccess = true);
    Motion(Scene &&) = delete;
    ~Motion();
    Motion(Motion &&) noexcept;
    Motion &operator=(Motion &&) noexcept;
    void step(city::home::Intent, double dt);
    std::vector<planet::SavedDoor> saveDoors() const;
    void restoreDoors(std::span<const planet::SavedDoor>);
    std::span<const city::home::DoorEvent> events() const;
    double opening() const;
    Point feet() const;
  Point streetAnchor() const;
  double streetSurface(Point point) const;
  bool adopt(Point feet,Point facing);
    Point eye() const;
    Point facing() const;
    void lookAt(Point);
    int floor() const; // zero-based; lower floor until reaching the upper slab
    int target() const; // portal index or -1
    int lift() const; // button bank at the reticle or -1
    bool locked(std::size_t) const;
    bool peeking() const;
    bool blocked() const;
    bool standing() const;
    double headroom() const;
    void stopPeering();
    // One transform per portal; the double glass entrance also has a second.
    Box leaf(std::size_t, bool second = false) const;
    double open(std::size_t) const;
    int hingeSign(std::size_t, bool second = false) const;
    const TravelStats &stats() const;
    // On a fresh controller, replay the same intents as --play. No warping
    // to photo locations. Only a button press can trigger a lift transfer.
    bool travel(std::string_view destination, Observer afterTick = {});

private:
    struct State;
    const Scene &scene() const;
    std::unique_ptr<State> state_;
};
} // namespace omg::highrise
