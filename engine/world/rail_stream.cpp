#include "engine/world/rail_stream.hpp"
#include <cassert>
namespace omg::world {
using namespace transport;
int RailStream::horizon(Travel mode, double speed) {
  switch (mode) {
  case Travel::Foot:
    return 256;
  case Travel::Bus:
    return 512 + int(std::abs(speed) * 6);
  case Travel::Conventional:
    return 768 + int(std::abs(speed) * 12);
  case Travel::Express:
    return 1024 + int(std::abs(speed) * 18);
  }
  throw std::logic_error("invalid route horizon");
}
bool RailStream::resident(double u) const {
  return pages.contains(page(u - 56.)) && pages.contains(page(u)) &&
         pages.contains(page(u + 56.));
}
bool RailStream::supported(const Corridor &c, Train k,
                           const Movement &m) const {
  assert(k == Train::G101 || k == Train::K201 || k == Train::F2);
  unsigned lane = k == Train::K201 ? 2
                  : k == Train::F2 ? 3
                  : m.returning    ? 4
                                   : 0;
  for (double end : {-1., 1.}) {
    double offset = end * 44.;
    auto pose = c.car(k, m, offset);
    double u = m.station + offset;
    auto id = page(u);
    auto it = pages.find(id);
    if (it == pages.end())
      return false;
    auto &strip = it->second.rails[lane];
    double t = (u - id * RailPage::size) / 8;
    auto i = unsigned(t);
    V actual = glm::mix(strip[i].left + strip[i].right,
                        strip[i + 1].left + strip[i + 1].right, t - i) *
               .5;
    if (distance(actual, pose.world({0, 0, -1.149})) > .006)
      throw std::logic_error("rail contact diverged from alignment");
  }
  return true;
}
bool RailStream::prepare(const Corridor &c, Travel mode, double u, double speed,
                         int direction, unsigned budget) {
  assert(direction == 1 || direction == -1);
  int center = page(u), front = 1 + horizon(mode, speed) / RailPage::size;
  // Always prepare the train envelope before the stopping distance, then
  // retain a rear apron for the trailing cars and rearward views.
  order.clear();
  for (int i : {0, 1, -1, 2, -2})
    order.push_back(center + direction * i);
  for (int i = 3; i <= front; i++)
    order.push_back(center + direction * i);
  int rear = mode == Travel::Express ? 14 : 8;
  for (int i = 3; i <= rear; ++i)
    order.push_back(center - direction * i);
  std::erase_if(pages, [&](auto &it) {
    int d = (it.first - center) * direction;
    return d < -rear || d > front;
  });
  for (auto i : order) {
    if (!budget)
      break;
    if (pages.contains(i))
      continue;
    RailPage cell{};
    double start = double(i * RailPage::size);
    cell.bore = Corridor::tunnel(start);
    cell.terminal = start < 128 || start >= runLength - 128;
    cell.bridge = start >= 7680 && start < 21760 && !cell.bore;
    for (unsigned k = 0; k < 17; k++) {
      auto x = start + 8. * k;
      cell.slices[k] = c.section(x);
      cell.terrain[k] = -8 + 5.1 * sin(x / 312.) * cos(x / 881.);
      for (unsigned lane = 0; lane < 5; ++lane) {
        auto track = lane == 4 ? c.car(Train::G101, Movement{x, 0, 0, true}, 0)
                               : cell.slices[k].paths[lane];
        cell.rails[lane][k] = {track.world({0, -.718, -1.149}),
                               track.world({0, .718, -1.149})};
      }
    }
    pages.emplace(i, std::move(cell));
    --budget;
  }
  return resident(u) && pages.contains(center + direction * 2);
}
} // namespace omg::world
