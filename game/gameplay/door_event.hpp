#pragma once
#include <cstdint>
#include <glm/vec3.hpp>

namespace omg::city::home {
// One edge-triggered event per mechanical transition, in survey metres.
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
} // namespace omg::city::home
