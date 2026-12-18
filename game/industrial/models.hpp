#pragma once
#include "engine/renderer/frame.hpp"
#include "game/industrial/commute.hpp"
#include "game/runtime/settlement_landscape.hpp"
#include <functional>
#include <map>
#include <numbers>
namespace omg::industrial {
using Part = std::shared_ptr<const Mesh>;
using Color = glm::vec3;
inline constexpr V X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
inline constexpr double pi = std::numbers::pi;
enum class Surface {
  Brushed,
  Patina,
  Ore,
  Basalt,
  Calcite,
  Enamel,
  Stone,
  Wet,
  Pool,
  Matte,
  Steel,
  Coat,
  Tint,
  Glass,
  Wire,
  SolarGlass,
  Weathered,
  Tyre,
  Concrete,
  Tile,
  Epoxy,
  Asphalt,
  Rib,
  Vinyl,
  Fabric,
  Wood,
  White,
  Amber,
  Red,
  Green,
  Destination,
  Return,
  Map,
  Sign,
  Ready,
  Active,
  Alarm,
  Module,
  Panel,
  Axes,
  Grid,
  Trip,
  Trend,
  DispatchLoad,
  GeneratorPanel,
  Report,
  Reject,
  Verified,
  Warning,
  Plate
};
struct Finish {
  Color c;
  Surface kind{Surface::Matte};
};
inline constexpr Finish black{{.009, .012, .016}}, charcoal{{.04, .051, .063}},
    ivory{{.75, .76, .72}}, silver{{.67, .71, .73}, Surface::Steel},
    steel{{.27, .30, .33}, Surface::Steel},
    navy{{.058, .081, .111}, Surface::Steel}, gold{{.97, .52, .014}},
    orange{{.94, .145, .009}}, blue{{.02, .106, .32}},
    rubber{{.016, .019, .023}}, teal{{.068, .31, .32}, Surface::Coat},
    enamel{{.78, .77, .69}, Surface::Coat},
    glass{{.18, .37, .44}, Surface::Glass},
    tint{{.009, .022, .029}, Surface::Tint},
    lamp{{.98, .94, .86}, Surface::White}, amber{{1, .3, .015}, Surface::Amber},
    red{{.66, .018, .005}, Surface::Red}, wood{{.56, .34, .17}, Surface::Wood};
inline Finish sheet(Surface kind) { return {Color(1), kind}; }
struct Piece {
  Part mesh;
  Material material;
};
using Model = std::vector<Piece>;
struct Tooling {
  std::map<Surface, Mesh> layers;
  Model finish();
  Piece routePanel(const transport::Route &);
  void patch(Finish, unsigned, unsigned, V,
             const std::function<V(double, double)> &,
             glm::vec2 scale = {1, 1});
  void panel(Finish, V center, V across, V up);
  void box(Finish, V center, V size, double bevel = 0,
           glm::dmat3 axes = glm::dmat3(1));
  void tube(Finish, V a, V b, double radius, int sides = 12);
  void beam(Finish, V a, V b, double width, double depth);
  void bend(Finish, V a, V b, V c, double radius);
};
Piece placard(std::u32string_view, V center, V span, double height);
Model equipment(industry::Machine);
Model controls(int, Point, Surface);
struct Models {
  Model stationShell, switchyard, turbine, controlRoom, pump, freight, scada[2],
      beacon[2];
  void powerStation();
  void stockyard();
  Model report[3], liftDoor, road, head, cart, ore, liftCar, institute;
  std::array<Model, 4> rock;
  std::array<Model, 8> levels;
  void tunnels(const architecture::Research &);
  void laboratory(const underground::Laboratory &);
  Model campusYard, car, assemblyHmi[3];
  std::array<Model, 8> halls;
  std::map<industry::Machine, Model> equipmentModels;
  void campusModels(const architecture::Campus &);

  city::Planting planting;
  std::vector<Part> cityMeshes;
  Part furniture;
  Model meter, gate;
  Model shell[2], doors[2], stops[2], bus, busDoor, wheel, link[6], part,
      finger, frontSign[2], load[3], terminal[3];
  explicit Models(const Commute &);
  void vehicle();
  void rooms(const Commute &);
  void cell(Tooling &, const architecture::Room &);
};
void drawScene(Frame &, const Commute &, const Models &, float aspect,
               bool overview);
} // namespace omg::industrial
