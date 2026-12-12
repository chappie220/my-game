#pragma once
#include "engine/environment/indoor.hpp"
#include "engine/settlement/model.hpp"
#include <array>

namespace omg::city {
enum class Utility { Water, Drain, Power, Data };
enum class Facility {
  Junction,
  Source,
  Reservoir,
  Pump,
  Consumer,
  Storage,
  Outfall,
  Substation,
  Transformer,
  Hub
};
struct Terminal {
  Id id;
  Point p;
  double elevation; // pipe invert or cable elevation, metres
  Facility facility;
  Id building{};                        // nonzero for service connections
  double demand{}, served{}, storage{}; // one-hour storage used (m³)
};
struct Link {
  Id id;
  unsigned from, to; // terminal indices, direction of transport
  double capacity, flow;
};
struct Network {
  Utility kind{};
  std::vector<Terminal> nodes;
  std::vector<Link> links;
  double demand{}, served{},
      capacity{}; // water/drain m³/h, power kW, data Mb/s
};
enum class Service { Emergency, Medical, Fire, School, Park };
struct Provider {
  Id id;
  Service service;
  Point center;
  double radius;
};
struct Interior {
  Id building;
  std::vector<env::Room> rooms;
  std::vector<env::Door> doors;
};
enum class Space { Basement, Tunnel, Corridor, Pipeline, Sewer, CableDuct };
struct Excavation {
  Id id;
  Space kind;
  glm::dvec3 a, b; // axis of buried run, or opposite bounds of basement
  double radius;
};
struct Utilities {
  std::array<Network, 4> networks;
  std::vector<Provider> services;
  std::vector<Interior> interiors;
  std::vector<Excavation> underground;
  std::vector<Id> rejected; // building IDs rejected for basement
  const Provider *nearby(Service, Point) const;
};
Utilities infrastructure(const Layout &, const Graph &, std::span<const Parcel>,
                         std::span<const Building>, const Survey &);
} // namespace omg::city
