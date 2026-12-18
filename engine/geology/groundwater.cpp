#include "engine/geology/groundwater.hpp"
namespace omg::geology {
double table(const Survey &s, V p) {
  auto a = s.at(p);
  return p.z - 2.7 - 8 * (1 - a.basin) - 4 * a.fault;
}
} // namespace omg::geology
