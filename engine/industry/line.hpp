#pragma once
#include "engine/employment/tasks.hpp"
#include "engine/industry/robot.hpp"
#include "engine/settlement/industry.hpp"
namespace omg::industry {
using economy::Id;
using employment::bit;
using employment::PauseReason;
using employment::Stage;
struct Stock {
  Id initial{12}, delivered{}, available{12}, reserved{}, inProgress{},
      awaiting{}, rework{}, finished{}, scrap{}, shipped{};
  Id capacity{12};
  bool conserved() const;
  bool operator==(const Stock &) const = default;
};
struct Supply {
  double power{}, water{}, sewage{};
  bool freight{}, fault{}, intrusion{}, shutdown{};
  unsigned regional{};
  bool operator==(const Supply &) const = default;
};
enum class Action {
  Claim,
  Reserve,
  Clamp,
  Run,
  Submit,
  Abandon,
  Pause,
  SelectPart,
  SelectFixture,
  Offset,
  Tighten,
  Deliver,
  Ship
};
enum class Result {
  Changed,
  WrongStage,
  Mismatch,
  Blocked,
  Rejected,
  Paid,
  Duplicate
};
struct Line {
  Id plant{};
  Stock stock;
  Supply service;
  employment::Employment jobs;
  Robot robot{Robot::at(0)};
  unsigned part{}, fixture{};
  int offsetMicrons{};
  static Line open(const city::Plant &);
  void refresh(const city::Plant &);
  Result act(Action, const city::Plant &, unsigned quality = 10000,
             unsigned difficulty = 10000);
  void step();
  bool operator==(const Line &) const = default;
};
} // namespace omg::industry
