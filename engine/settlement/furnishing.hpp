#pragma once
#include "engine/settlement/interior.hpp"

namespace omg::city::home {
// Negative metallic values below -1 distinguish metric materials from
// legacy meshes; roughness remains physical. UV axes measure metres.
enum class Finish {
  Plaster,
  Oak,
  Linen,
  Stone,
  Brass,
  Steel,
  Ceramic,
  Leaf,
  Paper,
  Leather,
  Tile,
  Rug,
  Luminous,
  Parquet,
  Glass,
  Walnut,
  ReededGlass,
  Brushed,
  Lacquer,
  WalnutMoulding,
  LacquerMoulding,
  GroundCover,
  Coir,
  // The fractional part of the negative material tag carries the
  // board pitch in metres (< 0.5). UVs remain in physical metres.
  BevelledWood
};
inline glm::vec2 finish(Finish kind, float roughness) {
  return {-2.f - float(kind), roughness};
}
struct Fitout {
  Mesh mesh; // local, finalized when nonempty
  std::vector<Box> obstacles;
};
// The hall, lights, doors and window frames belong to the building renderer.
Fitout furnish(const Plan &, const Room &);
} // namespace omg::city::home
