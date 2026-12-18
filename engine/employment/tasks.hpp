#pragma once
#include "engine/economy/piecework.hpp"
#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <string_view>
namespace omg::employment {
using economy::Id;
enum class Occupation {
  IndustrialRobotOperator,
  BusDriver,
  AutomotiveAssembler,
  Miner,
  LabResearcher,
  PowerPlantTechnician,
  MechanicalTechnician,
  MetroDriver,
  HsrDriver,
  AirlinePilot,
  AutomationEngineer,
  ForkliftOperator,
  TruckDriver,
  ConstructionWorker,
  Courier
};
struct Trade {
  std::string_view title;
  economy::Cents base;
  unsigned parts;
};
// Preserve the original occupation indices in world records.
inline constexpr std::array<std::string_view, 15> catalog{
    "IndustrialRobotOperator",
    "BusDriver",
    "AutomotiveAssembler",
    "Miner",
    "LabResearcher",
    "PowerPlantTechnician",
    "MechanicalTechnician",
    "MetroDriver",
    "HsrDriver",
    "AirlinePilot",
    "AutomationEngineer",
    "ForkliftOperator",
    "TruckDriver",
    "ConstructionWorker",
    "Courier"};
inline constexpr Trade robotOperator{catalog[0], 15000, 100};
inline constexpr Trade assembler{catalog[2], 10000, 1};
inline constexpr Trade miner{catalog[3], 12000, 1},
    researcher{catalog[4], 80000, 1}, powerTech{catalog[5], 25000, 1},
    mechanic{catalog[6], 30000, 1}, busDriver{catalog[1], 20000, 1},
    metroDriver{catalog[7], 35000, 1}, hsrDriver{catalog[8], 120000, 1},
    airlinePilot{catalog[9], 600000, 1};
inline constexpr std::array<Trade, 5> waterfrontTrades{
    {{catalog[10], 50000, 1},
     {catalog[11], 5000, 1},
     {catalog[12], 30000, 1},
     {catalog[13], 18000, 1},
     {catalog[14], 2000, 1}}};
inline bool waterfront(Occupation o) {
  return o >= Occupation::AutomationEngineer;
}
inline bool driver(Occupation o) {
  return o == Occupation::BusDriver || o == Occupation::MetroDriver;
}
inline bool technician(Occupation o) {
  return o == Occupation::PowerPlantTechnician ||
         o == Occupation::MechanicalTechnician;
}
inline bool fieldWork(Occupation o) {
  return waterfront(o) || o == Occupation::AirlinePilot ||
         o == Occupation::HsrDriver || driver(o) || technician(o) ||
         o == Occupation::Miner || o == Occupation::LabResearcher;
}
inline const Trade &trade(Occupation o) {
  switch (o) {
  case Occupation::IndustrialRobotOperator:
    return robotOperator;
  case Occupation::AutomotiveAssembler:
    return assembler;
  case Occupation::Miner:
    return miner;
  case Occupation::LabResearcher:
    return researcher;
  case Occupation::PowerPlantTechnician:
    return powerTech;
  case Occupation::MechanicalTechnician:
    return mechanic;
  case Occupation::BusDriver:
    return busDriver;
  case Occupation::MetroDriver:
    return metroDriver;
  case Occupation::AutomationEngineer:
  case Occupation::ForkliftOperator:
  case Occupation::TruckDriver:
  case Occupation::ConstructionWorker:
  case Occupation::Courier:
    return waterfrontTrades[unsigned(o) - 10];
  case Occupation::AirlinePilot:
    return airlinePilot;
  case Occupation::HsrDriver:
    return hsrDriver;
  }
  throw std::logic_error("invalid occupation");
}
inline constexpr std::array<unsigned, 8> thresholds{0,   20,   100,  300,
                                                    800, 1500, 3000, 5000};
struct Career {
  Id qualified{}, xp{};
  unsigned exams{};
  void recordExam(unsigned levelNumber) {
    if (levelNumber < 1 || levelNumber > thresholds.size())
      throw std::out_of_range("exam level");
    exams |= 1u << (levelNumber - 1);
  }
  unsigned level() const {
    return unsigned(
        std::upper_bound(thresholds.begin(), thresholds.end(), qualified) -
        thresholds.begin());
  }
  unsigned skill() const { return 10000 + 500 * (level() - 1); }
  bool operator==(const Career &) const = default;
};
enum class Stage {
  Offered,
  Claimed,
  Reserved,
  Clamped,
  Running,
  AwaitingInspection,
  Rework,
  Accepted,
  Settled,
  Abandoned
};
enum class PauseReason {
  Manual,
  Power,
  Water,
  Sewage,
  Freight,
  Stockout,
  Full,
  Fault,
  Intrusion,
  Shutdown,
  Treatment,
  Waste
};
constexpr unsigned bit(PauseReason r) { return 1u << unsigned(r); }
struct Task {
  Id instance{}, unit{1};
  economy::Quote quote{};
  Stage stage{Stage::Offered};
  unsigned retries{}, quality{}, pauses{};
  Occupation owner{Occupation::IndustrialRobotOperator};
  unsigned fasteners{};
  bool active() const {
    return stage != Stage::Offered && stage != Stage::Settled &&
           stage != Stage::Abandoned;
  }
  bool operator==(const Task &) const = default;
};
struct Employment {
  Id player{1}, nextSequence{1};
  Occupation occupation{Occupation::IndustrialRobotOperator};
  std::array<Career, catalog.size()> careers{};
  Task task;
  economy::Ledger ledger;
  bool switchTo(Occupation);
  economy::Quote offer(unsigned difficulty) const;
  void claim(unsigned difficulty);
  void reject();
  void advance(Stage next);
  economy::Key key() const { return {player, task.instance, task.unit}; }
  const economy::Receipt &accept(unsigned quality);
  bool operator==(const Employment &) const = default;
};
} // namespace omg::employment
