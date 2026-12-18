#pragma once
#include <array>
#include <glm/glm.hpp>
namespace omg::industry {
using V = glm::dvec3;
using Joints = std::array<double, 6>;
struct Joint {
  V axis, link;
  double limit, velocity, acceleration;
};
inline constexpr std::array<Joint, 6> arm{
    {{{0, 0, 1}, {0, 0, 1.22}, 2.95, 2., 5.},
     {{1, 0, 0}, {0, 0, 1.12}, 1.8, 2., 5.},
     {{1, 0, 0}, {0, 0, 1.02}, 2.7, 2., 5.},
     {{0, 1, 0}, {0, 0, .16}, 3., 3., 7.},
     {{1, 0, 0}, {0, 0, .20}, 2.7, 3., 7.},
     {{0, 0, 1}, {0, 0, .28}, 3.14, 3., 7.}}};
struct Pose {
  std::array<glm::dmat4, 6> links;
  V tcp;
  bool intersects(V point, double radius) const;
};
Pose forward(const Joints &);
enum class Phase {
  Home,
  Approach,
  Grab,
  Lift,
  Move,
  Clamp,
  Machine,
  Transfer,
  Place,
  Return
};
struct Robot {
  static constexpr unsigned segment = 108, duration = 10 * segment;
  static constexpr unsigned pickup = 2 * segment, place = 8 * segment;
  unsigned tick{};
  Joints angles{};
  static Robot at(unsigned);
  Phase phase() const;
  double grip() const;
  bool holding() const { return tick >= pickup && tick < place; }
  bool operator==(const Robot &) const = default;
};
V nest(unsigned index);
void verifyProgram();
} // namespace omg::industry
