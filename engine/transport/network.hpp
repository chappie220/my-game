#pragma once
#include "engine/architecture/research.hpp"
#include "engine/transport/intercity.hpp"
#include "engine/transport/metro.hpp"
namespace omg::architecture { struct Archetype; }
namespace omg::transport {
enum class Zone { Housing, Commerce, Industrial, Research, Energy, Gateway };
struct District {
  Id id;
  Zone zone;
  Point center;
  std::vector<Id> facilities;
};
struct Plot {
  Point center, half;
  double height;
  Zone zone;
  Id id;
  const architecture::Archetype& program() const;
};
struct HarborCity {
  Id id;
  double terminal;
  std::vector<District> districts;
  std::vector<Plot> lots;
  HarborCity(Id, double);
  std::optional<double> ground(Point) const;
};
struct Network {
  static constexpr Point gateway{-279, 26};
  static constexpr unsigned pitch = 192, columns = 50;
  static constexpr double span = columns * pitch;
  Id seed;
  Metro metro;
  std::array<std::vector<Sample>, 2> ring;
  std::array<std::vector<Point>, 2> factoryRoad;
  static constexpr double crossStreet = 2 * pitch;
  static constexpr double eastStreet = 3.;
  double westStreet() const { return metro.x[2] - pitch * .5 + 3.; }
  std::array<Line, 6> lines;
  std::vector<District> districts;
  std::vector<Plot> blocks;
  std::vector<Point> junctions;

  std::array<unsigned, columns * columns + 1> boundaries{};
  double greenway(double x) const;
  double mineX, warehouseX;
  static constexpr bool intercity_open = true;
  static constexpr auto hsrLabel = U"INTERCITY OPEN — G101 TO HARBOR CITY";
  Network(const architecture::Campus &, architecture::Research &, const Route &,
          Id);
  Frame vehicle(Service, const Trip &, int car = 0) const;
  const Line &line(Service s) const { return lines.at(unsigned(s)); }
  Point stop(Service s, unsigned i) const;
  underground::Reservation foundation(const Plot &) const;
  std::optional<double> ground(Point p, bool paid, double current) const;
};
} // namespace omg::transport
