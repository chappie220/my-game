#include "engine/employment/waterfront.hpp"
#include <algorithm>
#include <cassert>
#include <glm/geometric.hpp>
namespace omg::employment {
using enum Occupation;
using enum Stage;
const Order &order(Occupation job) {
  static constexpr std::array<Order, 5> orders{
      {{AutomationEngineer,
        {{{183, 20}, {183, 25}, {183, 30}, {183, 35}}},
        {"ISOLATE CELL 01", "ZERO AXIS 02", "RUN STATION 03",
         "COMPARE MASTER 04"}},
       {ForkliftOperator,
        {{{195.25, 24}, {195.25, 27}, {195.25, 37}, {195.25, 37}}},
        {"CHECK FORKS", "LIFT PALLET", "STOW AT RACK 12", "VERIFY SLOT 12"}},
       {TruckDriver,
        {{{211, -4}, {211, -4}, {1, -4}, {1, -4}}},
        {"LOAD MANIFEST", "SEAL CONTAINER", "UNLOAD AT MEDICAL",
         "SIGN CONSIGNMENT"}},
       {ConstructionWorker,
        {{{304, 11}, {311, 11}, {317, 11}, {324, 11}}},
        {"CHECK REBAR", "SURVEY ANCHORS", "SECURE BRACING", "INSPECT SPAN 04"}},
       {Courier,
        {{{0, 10}, {0, 10}, {55, 10}, {55, 10}}},
        {"SCAN PARCEL", "VERIFY ADDRESS", "HAND OVER AT COLLEGE",
         "RECIPIENT SIGNATURE"}}}};
  return orders.at(unsigned(job) - 10);
}
economy::Cents freightQuote(CargoClass load) {
  constexpr std::array<economy::Cents, 3> rates{30000, 120000, 300000};
  return rates.at(unsigned(load));
}
bool Waterfront::contains(Stop p) {
  return p.x >= -108 && p.x < 468 && p.y >= -84 && p.y < 396;
}
bool Waterfront::passable(Stop p) {
  if ((p.x >= 216.7 && p.x <= 275.3 && p.y >= -39.3 && p.y <= -8.7) ||
      (p.x >= 215.7 && p.x <= 222.3 && p.y >= 8.7 && p.y <= 20.3) ||
      (p.x >= 279.7 && p.x <= 292.3 && p.y >= 16.7 && p.y <= 52.3) ||
      (p.x >= 334.7 && p.x <= 349.3 && p.y >= 21.7 && p.y <= 47.3) ||
      (p.x >= 414.7 && p.x <= 466.3 && p.y >= 13.7 && p.y <= 93.3) ||
      (p.x >= 332.7 && p.x <= 460.3 && p.y >= -38.3 && p.y <= -13.7))
    return false;
  if (p.y >= 96) {
    auto dx = std::remainder(p.x + 72., 72.);
    auto dy = std::remainder(p.y - 126., 60.);
    if (p.x < 468 && std::abs(dx) < 24.3 && std::abs(dy) < 20.3)
      return false;
  }
  // Reserve the waterfront frontage, leaving an open service aisle in the
  // cleanroom.
  if (p.y >= 14 && p.y <= 56) {
    if (std::abs(p.x) < 24.3 || std::abs(p.x - 55) < 18.3 ||
        std::abs(p.x - 108) < 18.3 || std::abs(p.x - 251) < 24.3 ||
        std::abs(p.x - 314) < 18.3 || std::abs(p.x - 377) < 24.3)
      return false;
    if (std::abs(p.x - 186) < 18.3 && p.y < 44.3) {
      if (p.y > 43 || std::abs(p.x - 186) > 17.28)
        return false;
      if (p.y < 15 && std::abs(p.x - 186) > 3.52)
        return false;
      if (p.y >= 17 && p.y <= 40) {
        if (p.x < 182 || p.x > 200.1 || (p.x > 187 && p.x < 193.7))
          return false;
        if (p.x > 193.7 && p.y >= 38.25)
          return false;
      }
    }
  }
  return !(p.y > 56 && p.y < 96 && std::abs(p.x - 377) < 24.3);
}
std::optional<Occupation> Waterfront::offer(Stop p) {
  for (unsigned i = 0; i < waterfrontTrades.size(); i++) {
    auto job = Occupation(10 + i);
    if (distance(p, order(job).stations.front()) < 1.38)
      return job;
  }
  return {};
}
unsigned Waterfront::station(Stage stage) {
  switch (stage) {
  case Claimed:
    return 0;
  case Reserved:
    return 1;
  case Clamped:
  case Rework:
    return 2;
  case Running:
  case AwaitingInspection:
    return 3;
  default:
    throw std::logic_error("no active work station");
  }
}
bool Waterfront::driving(const Task &t) {
  return t.active() &&
         (t.owner == TruckDriver || t.owner == ForkliftOperator) &&
         (t.stage == Reserved || t.stage == Clamped);
}
Stop Waterfront::vehicle(Occupation o) const {
  assert(o == TruckDriver || o == ForkliftOperator);
  return o == TruckDriver ? truckBay - Stop(truck, 0) : forkBay + Stop(0, fork);
}
void Waterfront::throttle(const Task &t, double input) {
  assert(driving(t));
  if (t.pauses)
    return;
  // Physical end stops at the loading dock and rack face.
  if (t.owner == TruckDriver) {
    if (t.stage == Clamped)
      truck = std::clamp(truck + .18 * input, 0., 210.);
  } else
    fork = std::clamp(fork + .035 * input, 0., t.stage == Reserved ? 3. : 13.);
}
std::string_view Waterfront::act(Employment &jobs, Stop pos, WorkInput cmd) {
  auto &t = jobs.task;
  using enum WorkInput;
  if (!t.active()) {
    auto job = offer(pos);
    if (!job)
      return "MOVE TO AN ORDER POINT";
    if (*job == TruckDriver && cmd == Measure) {
      cargo = CargoClass((unsigned(cargo) + 1) % 3);
      return "CARGO SELECTED";
    }
    if ((*job == TruckDriver && truck > 0) ||
        (*job == ForkliftOperator && fork > 0))
      return "VEHICLE RETURNING";
    if (cmd != Claim)
      return "E CLAIM";
    if (!jobs.switchTo(*job))
      throw std::logic_error("unassigned waterfront job");
    jobs.claim(10000);
    if (*job == TruckDriver)
      t.quote.base = freightQuote(cargo);
    mismatch = false;
    return "QUOTE LOCKED";
  }
  assert(waterfront(t.owner));
  if (cmd == Cancel) {
    jobs.advance(Abandoned);
    t.pauses = 0;
    mismatch = false;
    return "ORDER RELEASED";
  }
  if (cmd == Pause) {
    t.pauses ^= bit(PauseReason::Manual);
    return t.pauses ? "ON HOLD" : "RESUMED";
  }
  if (t.pauses)
    return "ORDER PAUSED";
  if (cmd == Defect) {
    mismatch = !mismatch;
    return mismatch ? "OUT OF SPEC" : "ALIGNED";
  }
  if (distance(order(t.owner).stations[station(t.stage)], pos) > 1.38)
    return "MOVE TO NEXT STATION";
  if (t.stage == Claimed && cmd == Prepare) {
    jobs.advance(Reserved);
    return "RESERVED";
  }
  if ((t.stage == Reserved || t.stage == Rework) && cmd == Measure) {
    if (t.owner == ForkliftOperator && fork < 2.96)
      return "ALIGN FORKS";
    jobs.advance(Clamped);
    return "INTERLOCK OK";
  }
  if (t.stage == Clamped && cmd == Execute) {
    if (t.owner == ForkliftOperator && fork < 12.96)
      return "ALIGN RACK";
    if (t.owner == TruckDriver && truck < 209.9)
      return "STOP AT BAY";
    jobs.advance(Running);
    return "VERIFY UNIT";
  }
  if (t.stage == Running && cmd == Check) {
    jobs.advance(AwaitingInspection);
    if (mismatch) {
      jobs.reject();
      return "REJECTED / CORRECT THEN F";
    }
    return "E SIGN AND SUBMIT";
  }
  if (t.stage == AwaitingInspection && cmd == Sign) {
    jobs.accept(10000);
    return "RECEIPT ISSUED";
  }
  return "CHECK PROCEDURE";
}
} // namespace omg::employment
