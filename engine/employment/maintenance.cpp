#include "engine/employment/maintenance.hpp"
namespace omg::employment {
std::string_view ServiceOrder::use(Station at, Employment &j,
                                   energy::Controls &c,
                                   industry::SupplyChain &chain,
                                   const energy::Allocation &a) {
  using enum Stage;
  using enum Station;
  auto &t = j.task;
  bool repair = at == Pump;
  if (j.occupation != (repair ? Occupation::MechanicalTechnician
                              : Occupation::PowerPlantTechnician))
    return "TAB SELECT TRADE";
  if (t.pauses & bit(PauseReason::Manual))
    return "J RESUME";
  if (c.shutdown)
    return "PLANT OFFLINE";
  if (!t.active()) {
    if (repair && !c.pumpFault)
      return "PUMP RUNNING";
    if (!repair && at != Switchyard)
      return "START AT SWITCHYARD";
    auto g = repair ? economy::Good::Spares : economy::Good::Fuel;
    j.claim(economy::offerBP(chain.market, g, chain.bin(g).available));
    *this = {};
    return repair ? "WORK ORDER OPEN" : "CHECKLIST OPEN";
  }
  if (repair && (c.brownout || c.waterCut || c.freightCut))
    return "RESTORE UTILITIES";
  if (t.stage == Claimed && (at == Switchyard || repair)) {
    readings[0] = repair ? 96 : unsigned(100 * a.balance.generated);
    j.advance(Reserved);
    return repair ? "BEARING / 9.6 MM S" : "BUS LOGGED";
  }
  if ((t.stage == Reserved || t.stage == Rework) &&
      (at == Cooling || repair || (t.stage == Rework && at == Control))) {
    if (repair && !chain.issue(economy::Good::Spares))
      return "AWAIT SPARE";
    if (!repair && !a.water)
      return "NO COOLANT";
    readings[1] = repair ? 1 : unsigned(a.water * 1000);
    j.advance(Clamped);
    return repair ? "BEARING REPLACED" : "FLOW VERIFIED";
  }
  if (t.stage == Clamped &&
      (at == Turbine || repair || (at == Control && t.retries))) {
    readings[2] = repair ? 12 : unsigned(100 * a.gas.outputMW);
    j.advance(Running);
    return repair ? "TEST / 1.2 MM S" : "GENERATOR LOGGED";
  }
  if (!repair && at != Control)
    return "CHECK NEXT STATION";
  if (t.stage == Running) {
    j.advance(AwaitingInspection);
    return "E VERIFY AND SUBMIT";
  }
  if (t.stage != AwaitingInspection)
    return "INCOMPLETE CHECKS";
  if (failedTest || !readings[1] || !readings[2]) {
    j.reject();
    failedTest = false;
    return "REJECT / REWORK";
  }
  j.accept(10000);
  if (repair)
    c.pumpFault = false;
  else
    c.brownout = false;
  return repair ? "PUMP RUNNING / PAID" : "GRID ONLINE / PAID";
}
} // namespace omg::employment
