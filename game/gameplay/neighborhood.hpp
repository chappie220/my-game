#pragma once
#include "engine/persistence/home_save.hpp"
#include "engine/physics/interior_motion.hpp"
#include "engine/settlement/furnishing.hpp"
#include "engine/settlement/stream.hpp"
#include "game/gameplay/door_event.hpp"
#include <set>

namespace omg::city::home {

// XY bins over the committed pavement and lot paths. The raw survey is
// still queried for grass, and never takes precedence over an indoor slab.
class GroundMap {
  const Grid &grid_;
  struct Triangle {
    Vec a, u, v;
    double inverse;
  };
  std::vector<Triangle> faces_;
  std::map<std::pair<int, int>, std::vector<unsigned>> cells_;
  void add(const Mesh &);

public:
  GroundMap(const Snapshot &, const Mesh &paths);
  double height(Point) const;
};
struct Address {
  const Building *building{};
  Point x{}, y{};
  double width{}, depth{};
  double distance(Point) const;
};
struct Residence {
  Plan plan;
  std::vector<Box> furniture;
  std::shared_ptr<const Mesh> yard;
  std::vector<std::shared_ptr<const Mesh>> rooms;
  void fit();
};
enum class Target { None, Door, Window, Bell };
struct Action {
  Target target{};
  size_t index{};
  double distance{};
};
struct Intent {
  Point move{};          // right, forward
  double turn{}, tilt{}; // radians since last update
  bool use{}, light{}, run{};
  int doorNotches{};
  bool lookThrough{}, bolt{};
};
struct DoorViewer {
  Vec eyepiece, lens, direction;
};
struct Weather {
  env::Outdoor outside;
  Vec sun{};
  double hour{};
};

class Neighborhood {
  const Snapshot &s_;
  std::string key_;
  GroundMap ground_;
  std::function<bool(Vec)> streetClear_;
  std::optional<Id> planetPlace_;
  std::map<Id, Address> lots_;
  std::map<Id, Residence> residents_;
  std::filesystem::path slot_;
  HomeSave session_;
  Id start_{}, nearby_{}, room_{};
  Point sidewalk_{};
  unsigned approachEdge_{};
  double eyeHeight_{}, pendingAir_{}, longitude_{}, startHour_{};
  env::Cell site_{};
  glm::dmat3 axes_{};
  Weather weather_{};
  std::vector<DoorEvent> events_;
  std::set<Id> blocked_, swinging_;
  double bellReady_{};
  double peering_{};
  double rattleUntil_{};
  Id rattled_{};
  Id lastBell_{};
  void doors(double dt);
  void move(Intent, double dt);
  void climate();
  void choose(std::optional<Id>);
  void locate();
  Collision collision(const Residence &) const;
  FindPlan resolver();
  void environment(double);

public:
  // A planet district supplies the weather, position and clock at handoff.
  Neighborhood(const Snapshot &, const Mesh &paths, std::function<bool(Vec)> streetClear,
               std::optional<Id> place);
  const Plan &activePlan() const { return residents_.at(nearby_).plan; }
  bool approach(Vec feet, Vec facing, env::Outdoor);
  void resume(Id, Vec feet, Vec facing, State, env::Outdoor);
  void stepPlanet(Intent, double dt, env::Outdoor, double airSeconds);
  Neighborhood(const Snapshot &, const Config &, const Mesh &paths,
               std::string key, std::optional<Id> start = {},
               std::filesystem::path slot = {}, double hour = 15.75);
  const auto &lots() const { return lots_; }
  Residence &residence(Id);
  const std::shared_ptr<const Mesh> &frontage(Id);
  void release(Id);
  Id nearest(Point) const;
  Id start() const { return start_; }
  Point sidewalk() const { return sidewalk_; }
  const Edge &approachRoad() const { return s_.graph.edges.at(approachEdge_); }
  Id nearby() const { return nearby_; }
  Id room() const { return room_; }
  Vec eye() const { return {session_.feet.x, session_.feet.y, eyeHeight_}; }
  Vec facing() const;
  const HomeSave &session() const { return session_; }
  const Weather &weather() const { return weather_; }
  const auto &events() const { return events_; }
  double bellPress(Id building) const;
  std::optional<DoorViewer> viewer() const;
  double peering() const { return peering_; }
  void stopPeering() { peering_ = 0.; }
  double streetHeight(Point p) const { return ground_.height(p); }
  bool persistent() const { return !slot_.empty(); }
  Action action() const;
  bool canTurnBolt(Action) const;
  bool turnBolt();
  double rattle(Id building) const;
  bool use(int notches = 0);
  bool light();
  void step(Intent, double dt);
  void save();
};
} // namespace omg::city::home
