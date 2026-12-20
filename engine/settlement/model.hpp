#pragma once
#include "engine/planet/types.hpp"
#include <array>
#include <functional>
#include <optional>
#include <limits>
#include <span>

namespace omg::city {
using Id = std::uint64_t;
using Point = glm::dvec2; // metres east, north, relative to the chosen centre
using Polygon = std::vector<Point>;
// World-space meshes use (east, north, elevation), metres, Z up.
inline Id derive(Id parent, Id domain, Id index = 0) {
  auto mix = [](Id n) {
    n = (n ^ (n >> 30)) * 0xbf58476d1ce4e5b9ULL;
    n = (n ^ (n >> 27)) * 0x94d049bb133111ebULL;
    return n ^ (n >> 31);
  };
  return mix(mix(parent + domain * 0x9e3779b97f4a7c15ULL) + index);
}
struct Ground {
  double height{}, slope{}, curvature{}, flood{}, water{}, stability{1},
      soil{1}, vegetation{}, groundwater{6},
      rock{}; // groundwater depth m (estimate), slope tangent, curvature 1/m
  glm::vec3 color{.16f, .24f, .09f};
  double river{}; // incised channel with upstream catchment, [0,1]
};
using Survey = std::function<Ground(Point)>;
enum class Kind {
  Village,
  Farm,
  Town,
  Industrial,
  Commercial,
  Coastal,
  Mountain,
  Urban
};
enum class Zone {
  Residential,
  Commercial,
  Industrial,
  Public,
  Agricultural,
  Mixed
};
struct District {
  Id id;
  Zone zone;
  Point center;
  double radius;
};
struct Architecture {
  double pitched{}, timber{}, lightness{}; // [0,1]
  std::array<double,3> height{}, footprint{}; // probabilities, low/mid/high, small/medium/large
  double shade{}, coastal{}, insulation{}, balcony{}, courtyard{};
};
struct Layout {
  Id id{};
  Kind kind{};
  unsigned rings{1}; // target half-count of blocks on short axis
  double spacing{66}, aspect{1},
      rainfall{4};  // m, length/width ratio, design mm/h
  Point axis{1, 0}; // unit corridor direction
  Point wind{0, 1};
  Polygon boundary;
  std::vector<District> districts;
  unsigned population{};
  std::optional<Architecture> architecture{};
};
enum class Road { Highway, Arterial, Collector, Local, Service, Path };
struct Node {
  Id id;
  Point p;
};
struct Edge {
  Id id;
  unsigned a, b; // node indices
  Road road;
  double width, gradeLimit; // total right of way m, maximum longitudinal grade
  Polygon line;             // includes endpoints a to b
};
enum class Junction { Tee, Cross, Roundabout, Multi, Merge, Crossing };
struct Intersection {
  Id id;
  unsigned node;
  Junction kind;
  Polygon boundary;
  double radius{};
  Polygon exclusion{}; // convex CCW conflict, crossing and sight envelope
                       // before setbacks
};
struct Graph {
  std::vector<Node> nodes;
  std::vector<Edge> edges;
  std::vector<Intersection> intersections;
  unsigned expanded{};
};
Graph roads(const Layout &, const Survey &);
struct Pavement {
  Mesh streets, junctions, sidewalks;
}; // finalized if nonempty
Pavement pave(
    Graph &, const Survey &,
    const std::function<bool(Point)> &emit = {}); // also replaces intersections
enum class Form {
  Standard,
  OldTown,
  Housing,
  Boulevard,
  Tower,
  Waterfront,
  Hillside,
  Park,
  Civic
};
struct Block {
  Id id;
  Polygon boundary;
  double area, perimeter;
  Zone zone;
  std::vector<unsigned> edges; // graph edge indices
  Form form{};
  double intensity{};  // normalized access and centrality
  bool openFrontage{}; // only boundary[0..1] follows an actual road
  Id plannedZone{};
};
struct Rejection {
  Polygon boundary;
  std::string reason;
};
struct Blocks {
  std::vector<Block> blocks;
  std::vector<Rejection> rejected;
};
struct Parcel {
  Id id, block;
  Polygon boundary, buildable;
  double area, frontage, setback;
  unsigned edge; // graph edge index
  Point access;  // on frontage
  Zone zone;
  Ground terrain;
  Form form{};
  double intensity{};
};
enum class Use { House, Apartment, Shop, Office, Factory, Civic };
enum class Roof { Gable, Flat, Hip };
enum class WallRole : unsigned char { Frontage, StreetSide, Rear, Secondary, Gable };
using WallRoles = std::array<WallRole,4>;
struct Building {
  Id id{}, parcel{};
  Use use;
  Polygon footprint;
  Point entrance;
  double base, height, orientation,
      foundation; // m above sea, m, radians, m below base
  unsigned floors;
  Roof roof;
  glm::vec3 facade;
  unsigned attempt{};   // zero for first choice
  double apron{};       // clear depth to the frontage, m
  Polygon serviceBay{}; // off-street loading or short-stay parking
  std::optional<Architecture> style{};
  // Metro frontage patterns can survive subdivision. Other buildings
  // derive their appearance from the current identity, including copies.
  std::optional<Id> designSeed{};
  // Present only on surveyed Planet blocks. Indexed like the four footprint edges.
  std::optional<WallRoles> walls;
  Id designKey() const { return designSeed.value_or(id); }
};
Blocks polygonize(const Layout &, const Graph &);
void planNeighborhoods(const Layout &, const Graph &, Blocks &, const Survey &);
std::vector<Parcel> subdivide(const Layout &, const Graph &, const Blocks &,
                              const Survey &);
std::vector<Building> construct(const Layout &, std::span<const Parcel>,
                                const Survey &);
void classifyFacades(std::span<Building>,const Graph &,std::span<const Parcel>);
Mesh buildingMesh(const Building &, bool detailed);
Mesh buildingMesh(const Building &, bool detailed, Id place);
void finishBuildingMesh(Mesh &, const Building &, Id place);
// Append an unfinalized reduced mesh with the original terrace and roof
// profile. Material coordinates preserve bay and floor counts at all ranges.
void appendBuildingProxy(Mesh &,const Building &,bool roofEquipment);
} // namespace omg::city
