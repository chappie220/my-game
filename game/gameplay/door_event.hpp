#pragma once
#include <cstdint>
#include <glm/vec3.hpp>

namespace omg::city::home {
// One edge-triggered event per mechanical transition, in metres in the listener frame.
struct DoorEvent {
  enum class Kind {
    Release,
    Swing,
    Latch,
    Stop,
    Obstructed,
    Bell,
    Lock,
    Unlock,
    Rattle
  };
  Kind kind;
  std::uint64_t id;
  bool entrance;
  glm::dvec3 location;
};

// Persist control and panel positions, but start with a fresh sound edge detector
// on restore. A blocked leaf must not re-trigger audio every simulation tick.
struct DoorTravel {
  bool obstructed{}, swinging{};

  void blocked(auto emit) {
    if (!obstructed)
      emit(DoorEvent::Kind::Obstructed);
    obstructed = true;
    swinging = false;
  }
  void moved(double from, double to, double target, double released, auto emit) {
    using Kind = DoorEvent::Kind;
    obstructed = false;
    if (from == 0.)
      emit(Kind::Release);
    if (!swinging && (from > released || to > released)) {
      emit(Kind::Swing);
      swinging = true;
    }
    if (to == target) {
      swinging = false;
      if (to == 0. || to == 1.)
        emit(to == 0. ? Kind::Latch : Kind::Stop);
    }
  }
};
} // namespace omg::city::home
