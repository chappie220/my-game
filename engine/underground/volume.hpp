#pragma once
#include "engine/hillside/r2/sdf_dc.hpp"
#include "engine/underground/cave.hpp"
namespace omg::underground {
struct Volume {
  struct Formation {
    enum class Shape { Scree, Calcite, Column };
    V origin;
    double radius, rise, phase;
    Shape shape;
  };
  std::vector<Formation> formations;
  Passage passage;
  sdf::Mesh mesh;
  std::vector<V> normals;
  std::array<std::vector<unsigned>, 48> strips;
  explicit Volume(Passage);
  std::optional<double> ground(Point) const;
  static sdf::Grid grid();
  static std::vector<sdf::Key> chunks();
};
} // namespace omg::underground
