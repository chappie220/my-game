#include "game/runtime/home_joinery.hpp"

namespace omg::city::home::joinery {
void plank(const Maker &m, double pitch, double depth, double length,
           Paint stock, double cut) {
  // Both chamfers meet the adjacent board at the same depth. The back
  // lies against the solid core. No air or light can pass through a joint.
  constexpr double bevel = .0035, cutDepth = .00175;
  if (!(pitch > 2. * bevel && pitch < .5 && depth > cutDepth && length > 0.))
    throw std::invalid_argument("invalid bevelled plank section");
  std::array<Vec, 6> loop{{{0., cutDepth, 0.},
                           {bevel, 0., 0.},
                           {pitch - bevel, 0., 0.},
                           {pitch, cutDepth, 0.},
                           {pitch, depth, 0.},
                           {0., depth, 0.}}};
  auto end = Z * length;
  for (unsigned i = 0; i < 3; ++i) {
    auto a = loop[i], b = loop[i + 1];
    auto first = m.start();
    m.quad(a, b, b + end, a + end, stock);
    for (unsigned j = 0; j < 4; ++j) {
      auto &v = m.fit.mesh.vertices[first + j];
      // The continuous, flat basis lets the fragment shader average both
      // slopes of a V even when the whole joint is narrower than a pixel.
      v.normal = m.axes * -Y;
      v.tangent = {m.axes * X, 1.f};
      v.uv = {(j == 0 || j == 3 ? a.x : b.x), cut + (j < 2 ? 0. : length)};
      v.metalRough = finish(Finish::BevelledWood, stock.roughness);
      v.metalRough.x -= float(pitch);
    }
  }
  auto side = tint(stock, .61f);
  side.finish = Finish::WalnutMoulding;
  side.roughness = .55f;
  for (unsigned i : {3u, 5u}) {
    auto a = loop[i], b = loop[(i + 1) % loop.size()];
    m.quad(a, b, b + end, a + end, side);
  }
  m.cap(loop, false, side);
  for (auto &p : loop)
    p += end;
  m.cap(loop, true, side);
}
} // namespace omg::city::home::joinery
