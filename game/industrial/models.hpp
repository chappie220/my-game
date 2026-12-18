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
  RailGlass,
  Tint,
  Glass,
  Wire,
  SolarGlass,
  ScreenGlass,
  Orchard,
  Paddy,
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
  TunnelLamp,
  Headliner,
  White,
  Amber,
  Red,
  Green,
  Destination,
  B2North,
  B2South,
  B3North,
  B3South,
  HarborMap,
  HarborBus,
  RailMap,
  Kiosk,
  RouteStrip,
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
struct TransitModels {
  std::shared_ptr<struct RailModels> rail;
  Model concourse, stairs, entrance, gates, platform, psd, car, nose, trainDoor,
      gangway, tunnel, locomotive, hopper, flat, emptyFlat, ore, siding, hsr,
      land, stop, streetLights, backdrop, warehouse, planter;
  Model stationSigns[3], trainSigns[2];
  Model atlas[3], block[3], skyline[3], lineSigns[2], boards[12];
  std::map<std::string_view, Model> facades;
  std::size_t remainingBytes{};
  void beginStream(world::Budget b) {
    remainingBytes = std::size_t(b.uploadMiB) << 20;
  }
  std::optional<std::pair<const Model *, glm::dmat4>>
  frontage(const transport::Plot &);
  void subway();
  void railway(const transport::Network &);
  void district(const transport::Network &);
  explicit TransitModels(const transport::Network &);
};
struct Models {
  std::unique_ptr<TransitModels> transit;
  std::shared_ptr<struct GlobalModels> global;
  std::shared_ptr<struct CivicModels> civic;
  Model otherSigns[5];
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
inline constexpr V mapEye{-612, -2092, 1364};
std::shared_ptr<Overlay> transitMap(const transport::Network &,
                                    const glm::mat4 &, int, int);
void drawDistrict(Frame &, const Commute &, const Models &, float, bool);
void drawScene(Frame &, const Commute &, const Models &, float aspect,
               bool overview);
} // namespace omg::industrial
