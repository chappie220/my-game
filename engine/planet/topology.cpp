#include "engine/planet/types.hpp"
#include "engine/planet/macro_field.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace omg::planet {
namespace {
struct Basis {
  glm::dvec3 n, u, v;
};
constexpr std::array<Basis, 6> faces{{{{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},
                                      {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
                                      {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},
                                      {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
                                      {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},
                                      {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}}}};
constexpr double quarter = std::numbers::pi / 4.;
unsigned major(glm::dvec3 p) {
  const auto a = glm::abs(p);
  const unsigned axis = a.x >= a.y && a.x >= a.z ? 0 : a.y >= a.z ? 1 : 2;
  if (!(a[axis] > 0) || !std::isfinite(a.x) || !std::isfinite(a.y) ||
      !std::isfinite(a.z))
    throw std::invalid_argument("invalid planetary direction");
  return 2 * axis + (p[axis] < 0);
}
} // namespace
void Definition::validate() const {
  if (generator != 1 || topology != 1 || !(radius >= 1.e5 && radius <= 1.e8))
    throw std::invalid_argument("unsupported planet definition");
  validateMacro(macro);
}
std::string Definition::key() const {
  validate();
  auto result = std::to_string(id) + "-" + std::to_string(seed) + "-" +
                std::to_string(generator) + "-" + std::to_string(topology) + "-" +
                std::to_string(std::bit_cast<uint64_t>(radius));
  // Keep old procedural keys unchanged: saves and cached terrain both use them.
  if (macro.tier != 0)
    result += "-macro-" + std::to_string(macro.revision) + "-" +
              std::to_string(macro.tier) + "-" + std::to_string(macro.model);
  return result;
}
void Tile::validate() const {
  if (face >= 6 || level > 24 || x >= (1u << level) || y >= (1u << level))
    throw std::out_of_range("invalid planet tile");
}
std::string Tile::key() const {
  validate();
  return std::to_string(face) + "-" + std::to_string(level) + "-" +
         std::to_string(x) + "-" + std::to_string(y);
}
glm::dvec3 direction(Tile t, unsigned i, unsigned j) {
  t.validate();
  if (i > cells || j > cells)
    throw std::out_of_range("invalid patch vertex");
  const unsigned size = cells << t.level;
  auto project = [size](unsigned coord) {
    if (coord == 0)
      return -1.;
    if (coord == size)
      return 1.;
    return std::tan((2. * coord / size - 1.) * quarter);
  };
  const auto &f = faces[t.face];
  glm::dvec3 p =
      f.n + f.u * project(t.x * cells + i) + f.v * project(t.y * cells + j);
  for (int k = 0; k < 3; ++k)
    if (p[k] == 0.)
      p[k] = 0.;
  return glm::normalize(p);
}
Tile locate(glm::dvec3 p, unsigned level) {
  if (level > 24)
    throw std::out_of_range("invalid planet level");
  const auto face = major(p);
  const auto &f = faces[face];
  const double scale = glm::dot(p, f.n);
  auto index = [&](glm::dvec3 axis) {
    double a = std::atan(glm::dot(p, axis) / scale) / quarter;
    return static_cast<unsigned>(glm::clamp((a + 1.) * .5 * (1u << level), 0.,
                                            double((1u << level) - 1)));
  };
  return {face, level, index(f.u), index(f.v)};
}
Tile neighbor(Tile t, Edge edge) {
  t.validate();
  const unsigned n = 1u << t.level;
  const auto &f = faces[t.face];
  auto axis = f.u;
  double along = 2. * t.y + 1. - n;
  auto parallel = f.v;
  switch (edge) {
  case Left:
    if (t.x) {
      --t.x;
      return t;
    }
    axis = -f.u;
    break;
  case Right:
    if (t.x + 1 < n) {
      ++t.x;
      return t;
    }
    break;
  case Bottom:
  case Top:
    if (edge == Bottom && t.y) {
      --t.y;
      return t;
    }
    if (edge == Top && t.y + 1 < n) {
      ++t.y;
      return t;
    }
    axis = edge == Bottom ? -f.v : f.v;
    parallel = f.u;
    along = 2. * t.x + 1. - n;
    break;
  default:
    throw std::invalid_argument("invalid planet edge");
  }
  // Fold the cell center onto the next face in doubled integer coordinates.
  const auto face = major(axis);
  const auto &next = faces[face];
  auto p = f.n * (n - 1.) + parallel * along;
  auto index = [&](glm::dvec3 a) {
    return static_cast<unsigned>((glm::dot(p, a) + n - 1.) / 2.);
  };
  return {face, t.level, index(next.u), index(next.v)};
}
} // namespace omg::planet
