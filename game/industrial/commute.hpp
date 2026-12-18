#pragma once
#include "engine/architecture/research.hpp"
#include "engine/input/input.hpp"
#include "engine/persistence/world_save.hpp"
#include "engine/transport/network.hpp"
#include "engine/world/fidelity.hpp"
#include "engine/world/rail_stream.hpp"
namespace omg::industrial {
using transport::Point;
using transport::V;
enum class Command {
  None,
  Use,
  Seat,
  Career,
  Receipts,
  Part,
  Fixture,
  Offset,
  Pause,
  Abandon,
  Power,
  Water,
  Sewer,
  Freight,
  Fault,
  Deliver,
  Ship,
  Save,
  Load
};
struct Input {
  double forward{}, side{}, turn{}, tilt{};
  Command action{};
};
class Commute {
  planet::WorldSave world_;
  std::filesystem::path slot_;
  planet::Definition def_;
  void reload();
  void board();
  void operate(Command);
  void walk(Point);
  void tick(Input);

public:
  city::Snapshot survey;
  architecture::Site site;
  architecture::Campus campus;
  architecture::Research field;
  energy::Distribution distribution;
  transport::Network network;
  transport::Corridor corridor;
  transport::HarborCity harbor;
  transport::AirRoute air;
  transport::SkyStream skyStream;
  world::Controller fidelity;
  world::Schedule logistics;
  unsigned visitedTiers{};
  void updateLogistics(std::uint64_t until, bool sync);
  bool tradeMap{}, craneView{}, headless{};
  Point waterfrontPoint() const {
    return terminalPoint() - employment::Waterfront::origin;
  }
  bool inWaterfront() const;
  void civicCommand(Command);
  void civicLoop(unsigned);
  double civicHour() const;
  bool wet() const;
  bool fast{};
  transport::Frame travelFrame(const planet::IndustrialState &) const;
  std::optional<double> harborFloor(Point, const transport::Voyage &) const;
  bool voyageAction(Command);
  void voyageStep();
  void voyageLoop(unsigned);
  void returnHome();
  world::RailStream stream;
  bool outside{};
  Point terminalPoint() const;
  transport::Frame trainFrame(const planet::IndustrialState &) const;
  V trainFeet(const planet::IndustrialState &) const;
  void railStep();
  bool railReady(transport::Train, unsigned);
  bool railAction(Command);
  void railLoop(unsigned);
  Point urban() const { return network.gateway - position(); }
  bool downtown() const {
    return !state().rider && urban().x > 0 && !atPower();
  }
  transport::Frame cityFrame() const;
  transport::Trip trip(transport::Service, unsigned vehicle = 0) const;
  transport::Frame attachment(const planet::IndustrialState &) const;
  void transitAction(Command);
  void transitStep();
  void transitLoop(unsigned);
  void transitWalk(Point);
  void transitWait(transport::Service, unsigned);
  double depth() const { return state().feet.z - campus.source.frame.origin.z; }

  energy::Allocation power() const;
  void energyLoop(unsigned);
  void dispatch(Command);
  void syncServices();
  std::optional<employment::Station> station() const;
  bool atPower() const;
  void explore(unsigned);
  void fieldAction(Command);
  Point position() const { return campus.source.local(Point(state().feet)); }
  bool inField() const {
    return atPower() ||
           (!state().rider && position().x < -27 && position().y >= 21 &&
            position().y < 82 && position().x >= -279);
  }
  explicit Commute(std::filesystem::path);
  planet::IndustrialState &state() { return *world_.industrial; }
  const planet::IndustrialState &state() const { return *world_.industrial; }
  transport::Frame vehicle() const;
  V eye() const;
  V facing() const;
  bool atPanel() const;
  bool atAssembly() const;
  void walkthrough(unsigned);
  unsigned nearest() const;
  void step(Input);
  void save();
  void replay(unsigned frame);
  std::string notice;
  bool showReceipts{}, mapOpen{};
};
} // namespace omg::industrial
