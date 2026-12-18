#include "engine/architecture/power_site.hpp"
#include "game/industrial/view.hpp"
#include "game/runtime/home_hud_font.hpp"
#include <format>
namespace omg::industrial {
std::shared_ptr<Overlay> hud(const Commute &game, int width, int height) {
  auto o = std::make_shared<Overlay>();
  auto &state = game.state();
  auto &line = state.line;
  auto &task = line.jobs.task;
  auto &stock = line.stock;
  auto &career = line.jobs.careers[0];
  auto &bus = state.bus;
  unsigned k = game.nearest();
  using namespace employment;
  using enum Stage;
  constexpr std::array labels{"OFFERED", "CLAIMED",    "RESERVED", "CLAMPED",
                              "RUNNING", "INSPECTION", "REWORK",   "ACCEPTED",
                              "SETTLED", "ABANDONED"};
  constexpr std::array instructions{"E CLAIM",
                                    "R PART / E RESERVE",
                                    "F FIXTURE / O OFFSET / E CLAMP",
                                    "E RUN ROBOT",
                                    "J PAUSE OR RESUME",
                                    "E SUBMIT",
                                    "O CORRECT / E CLAMP",
                                    "ACCEPTED",
                                    "E NEXT / WALK HOME",
                                    "E NEW TASK"};
  std::vector<std::string> rows;
  auto money = [](economy::Cents value) {
    return std::format("{}.{:02}", value / 100, value % 100);
  };
  auto pauseRows = [&](unsigned causes) {
    constexpr std::array reasons{
        "MANUAL", "POWER", "WATER",     "SEWER",   "FREIGHT",      "NO STOCK",
        "FULL",   "FAULT", "INTRUSION", "OFFLINE", "PRETREATMENT", "RECYCLING"};
    for (unsigned i = 0; i < reasons.size(); ++i)
      if (causes & (1u << i))
        rows.push_back(std::string("PAUSE / ") + reasons[i]);
  };
  bool pilot = task.owner == Occupation::AirlinePilot;
  bool expressReceipt = game.showReceipts &&
                        (pilot || task.owner == Occupation::HsrDriver) &&
                        task.stage == Settled;
  if (game.inWaterfront() && !game.showReceipts) {
    auto p = game.waterfrontPoint();
    rows = {"HARBOR  /  NORTH QUAY",
            std::format("STREET {:.0f}   BAY {:.0f}", p.x, p.y)};
    if (task.active() && waterfront(task.owner)) {
      auto &route = order(task.owner);
      auto i = Waterfront::station(task.stage);
      auto delta = route.stations[i] - p;
      rows.push_back(std::string(trade(task.owner).title) + "  " +
                     money(task.quote.base));
      constexpr std::array keys{"", "R", "F", "E", "F", "E", "F"};
      rows.push_back(std::format("{}  {}", keys[unsigned(task.stage)],
                                 task.stage == AwaitingInspection
                                     ? "SIGN AND SUBMIT"
                                     : route.operations[i]));
      rows.push_back(std::format("DX {:+.1f}  DY {:+.1f}", delta.x, delta.y));
      if (Waterfront::driving(task))
        rows.push_back("W S  DRIVE / REVERSE");
      rows.push_back(state.worksite.mismatch ? "O  CORRECT ERROR"
                                             : "O  TEST DEFECT");
      rows.push_back("J PAUSE   X CANCEL");
      pauseRows(task.pauses);
    } else if (auto job = Waterfront::offer(p)) {
      bool truck = *job == Occupation::TruckDriver;
      rows.push_back(std::string(trade(*job).title));
      rows.push_back(
          "E CLAIM  " +
          money(truck ? freightQuote(state.worksite.cargo) : trade(*job).base));
      if (truck)
        rows.push_back("F CHANGE CARGO CLASS");
    } else {
      rows.insert(rows.end(),
                  {"COURIER 0 10   FRAME 304 11", "ROBOT 183 20  LIFT 195 24",
                   "TRUCK 211 -4", "TAB TRADE   SPACE OVERVIEW",
                   "H L REST TO NIGHT / MORNING"});
    }
    rows.push_back(game.notice);
  } else if (expressReceipt) {
    auto &jobs = line.jobs;
    auto &receipt = jobs.ledger.entries().at(jobs.key());
    auto &profile = jobs.careers[unsigned(task.owner)];
    rows = {pilot ? "HBA   /   FLIGHT OPERATIONS" : "G101   /   INTERCITY RAIL",
            pilot ? "AIRLINE PILOT   HANDOFF OK" : "HSR DRIVER    RUN ACCEPTED",
            std::format("+{}", money(receipt.credit)),
            pilot
                ? (state.voyage.flight.returning() ? "HARBOR   >   ALPINE CITY"
                                                   : "ALPINE CITY   >   HARBOR")
            : state.journey.duty.returning ? "HARBOR CITY  >  INDUSTRIAL CITY"
                                           : "INDUSTRIAL CITY  >  HARBOR CITY",
            std::format("ORDER {:04}    QUALITY {:.1f}%", task.instance,
                        task.quality / 100.),
            std::format("LEVEL {}   {} RUN   {} XP", profile.level(),
                        profile.qualified, profile.xp),
            "BALANCE   " + money(jobs.ledger.wallet()),
            "ENTER CLOSE"};
  } else if (game.showReceipts) {
    auto &jobs = line.jobs;
    auto &ledger = jobs.ledger;
    rows = {"PAYMENT HISTORY",
            std::format("BALANCE {}", money(ledger.wallet())),
            "ORDER / UNIT / CREDIT"};
    for (auto it = ledger.entries().rbegin();
         it != ledger.entries().rend() && rows.size() < 12; ++it) {
      auto &[key, r] = *it;
      rows.push_back(
          std::format("{} / {} / {}", key.task, key.unit,
                      r.reversed ? std::string("REVERSED") : money(r.credit)));
    }
    for (unsigned n = 0; n < jobs.careers.size(); ++n)
      if (jobs.careers[n].qualified)
        rows.push_back(std::format("{:<21} LV {}  x{}", catalog[n],
                                   jobs.careers[n].level(),
                                   jobs.careers[n].qualified));
    rows.emplace_back("ENTER CLOSE");
  } else if (state.voyage.aboard() ||
             (game.urban().x > game.network.span &&
              state.journey.aboard == transport::Train::None &&
              game.terminalPoint().y > 78)) {
    auto &v = state.voyage;
    auto &f = v.flight;
    using enum transport::Carrier;
    if (v.mode == Aircraft) {
      constexpr std::array stage{"BOARDING", "PUSHBACK", "TAXI OUT", "TAKEOFF",
                                 "CLIMB",    "CRUISE",   "DESCENT",  "APPROACH",
                                 "ROLLOUT",  "TAXI IN",  "ARRIVED"};
      auto m = game.air.pose(f.tick, f.returning());
      rows = {f.returning() ? "ALP  >  HBA" : "HBA  >  ALP",
              stage[unsigned(m.phase)],
              std::format("{:.0f} M   {:.0f} KT", m.altitude, m.speed * 1.944)};
      if (v.cockpit) {
        rows.push_back("QUOTE " + money(task.quote.base));
        rows.push_back(std::format("CHECKS  {:04b}", f.pilot.checks));
        if (f.pilot.relief || task.stage == Rework)
          rows.push_back("J RERUN AT GATE");
        else if (task.pauses)
          rows.emplace_back("J RESUME  R RELIEF");
        else if (!f.running)
          rows.push_back(f.tick ? "E HANDOFF" : "E RELEASE");
        else
          rows.insert(rows.end(), {"F ROTATE  126 KT", "F CRUISE  10800 M",
                                   "F GEAR    300 M", "F FLARE   12 M",
                                   "J HOLD   R RELIEF   X CANCEL"});
      } else
        rows.insert(rows.end(), {"SPACE SIT   E DEPART", "TAB PILOT AT +13 M",
                                 "E EXIT AT +12 M RIGHT",
                                 std::format("AISLE {:+.1f} M", v.local.x)});
    } else if (v.mode == Ferry)
      rows = {"W1  ISLAND PIER", "E EXIT AT END OF DECK"};
    else if (v.onBus())
      rows = {"A1   AIRPORT EXPRESS", "E EXIT AT FRONT DOOR"};
    else if (game.terminalPoint().x > game.air.length * .5 &&
             game.air.field(true).local(V(game.terminalPoint(), 0)).y < -108)
      rows = {"ALPINE CITY / A1", "E AT FRONT DOOR",
              "TERMINAL - BUSINESS DISTRICT"};
    else if (game.terminalPoint().y < 145)
      rows = {"A1  AIRPORT  E BOARD", "W1  WATERFRONT  EAST"};
    else
      rows = {f.returning() ? "ALPINE   /   ALP" : "HARBOR   /   HBA",
              v.pass == transport::Pass::None      ? "E CHECK IN"
              : v.pass == transport::Pass::Checked ? "E GATE A1"
                                                   : "E AT AIRCRAFT DOOR"};
    if (v.aboard())
      rows.push_back(game.fast ? "G NORMAL   O OUTSIDE" : "G FAST   O OUTSIDE");
  } else if (game.urban().x > game.network.span &&
             game.terminalPoint().x > 470 &&
             state.journey.aboard == transport::Train::None) {
    rows = {"HARBOR PORT", "E LOAD C1 AT QUAY", "E W1 AT GANGWAY",
            std::format("STEEL {} T", state.journey.freight.harborStock),
            std::format("C1 {} T  SENT {} T", state.voyage.ship.tons,
                        state.voyage.ship.delivered)};
  } else if (game.downtown() &&
             (state.journey.aboard != transport::Train::None ||
              (std::abs(game.terminalPoint().x) < 131 && game.urban().y < -45 &&
               game.depth() > -.1))) {
    auto &j = state.journey;
    auto &d = j.duty;
    auto &c = game.corridor;
    bool harbor = game.urban().x > game.network.span;
    using enum transport::Train;
    if (j.train()) {
      auto t = j.motion(c, j.aboard, state.tick);
      rows = {std::string(j.aboard == G101 ? "G101    " : "K201    ") +
                  (t.returning ? "INDUSTRIAL CITY" : "HARBOR CITY"),
              std::format("{:.0f} KM/H    {:.1f} KM LEFT",
                          std::abs(t.velocity) * 3.6,
                          (transport::runLength - t.progress()) / 1000.)};
      if (j.cab) {
        rows.push_back(std::format("ATP  {}   LIMIT {}",
                                   c.cabSignal(t, state.controls.shutdown) ==
                                           transport::Aspect::Stop
                                       ? "RED"
                                       : "CLEAR",
                                   c.limit(t.station)));
        rows.push_back(d.violation       ? "RE-RUN REQUIRED"
                       : d.automaticStop ? "BERTH ARMED"
                       : d.limited       ? "RESTRICTED"
                                         : "HIGH SPEED");
        rows.push_back(task.pauses || task.stage == Rework
                           ? "J RESTART AT TERMINAL"
                       : !d.authorized ? "E AUTHORIZE"
                       : d.returning != t.returning || d.manualStop
                           ? "E HANDOFF"
                           : "F BRAKE   R RELEASE");
        rows.push_back("F BEFORE 7.4 KM / 5.4 LEFT");
        rows.push_back("J RELIEF  X ABANDON");
      } else {
        rows.push_back("SPACE SEAT   O TRACKSIDE");
        rows.push_back("E EXIT AT OPEN DOOR");
        rows.push_back(t.returning ? "TAB CAB -37 M" : "TAB CAB +37 M");
        rows.push_back(std::format("AISLE {:+.1f} M", j.local.x));
      }
    } else if (j.aboard == Shuttle)
      rows = {"H6 WATERFRONT", "E EXIT AT FRONT DOOR"};
    else {
      bool ordinary = game.terminalPoint().y < -19;
      auto t = j.motion(c, ordinary ? K201 : G101, state.tick);
      double u = game.terminalPoint().x;
      unsigned leg = ordinary ? c.local.cycle() / 2 : c.express.cycle() / 2;
      unsigned phase = leg - t.remaining;
      unsigned wait =
          t.returning == harbor && phase < 72
              ? 72 - phase
              : t.remaining + (t.returning == harbor ? leg : 0) + 72;
      bool here = t.returning == harbor && t.open();
      rows = {
          harbor ? "HARBOR CITY / H6" : "INDUSTRIAL CITY",
          ordinary ? "K201 / CONVENTIONAL" : "INTERCITY OPEN / G101",
          ordinary ? "TAP AT DOOR   R TOP UP"
          : game.terminalPoint().y < 17 && !j.ticket
              ? "FREE EXIT / TAP FOR RETURN"
          : j.ticket ? "TICKET VERIFIED"
                     : "E TAP GATE   R TOP UP",
          "G101 20.00   K201 10.00",
          ordinary
              ? std::format("BAY {:+.1f} M", 4. - u)
              : std::format("GATE {:+.1f} M   BAY {:+.1f} M", 1.66 - u, 4. - u),
          here ? "E BOARD"
               : std::format("NEXT {:02}:{:02}", wait / 3600, wait / 60 % 60),
          std::format("F2 STEEL {} T", j.freight.harborStock)};
    }
    rows.push_back("PASS " + money(state.mobility.card));
  } else if (game.downtown()) {
    using enum transport::Service;
    auto &a = state.mobility.ride;
    auto &m = state.mobility;
    auto &n = game.network;
    auto p = game.urban();
    auto station = n.metro.nearest(p.x);
    if (a.aboard()) {
      auto t = game.trip(a.line, a.vehicle);
      auto &l = n.line(a.line);
      rows = {a.line == Metro ? "M1   /  METRO"
              : a.line == B2  ? "B2   /  CENTRAL"
                              : "B3   /  RING",
              std::string(l.stops[t.leg].name),
              std::format("NEXT {}    {} S", l.stops[(t.leg + 1) % 4].name,
                          t.until / 60),
              std::format("LOAD {} / {}", t.load + 1, l.capacity)};
      if (driver(task.owner) && task.active()) {
        rows.push_back(
            std::format("DUTY {} / 2   {}", m.duty.legs,
                        money(economy::piecework(task.quote, 10000))));
        rows.push_back(task.pauses         ? "J RESUME  /  NPC RELIEF"
                       : m.duty.dispatched ? "E VERIFY AT NEXT STOP"
                                           : "E AUTHORIZE DISPATCH");
        rows.emplace_back("J RELIEF  X RELEASE");
      } else {
        rows.emplace_back("E EXIT AT OPEN DOOR");
        rows.emplace_back("TAB DRIVE AT TERMINAL");
      }
    } else if (game.depth() < -.1) {
      rows = {"M1 / " + std::string(n.line(Metro).stops[station].name),
              m.paid ? "TICKET VERIFIED" : "E TAP AT GATE  /  3.00",
              "E AT ANY OPEN DOOR"};
    } else {
      rows = {"INDUSTRIAL CITY  /  9.6 KM", "B1  B2  B3     M1    F1",
              std::format("M1 ENTRANCE   {:.0f} M",
                          distance(p, Point(n.metro.x[station], 15)))};
      for (auto route : {B2, B3}) {
        auto &l = n.line(route);
        for (unsigned i = 0; i < l.stops.size(); i++) {
          auto stop = n.stop(route, i);
          if (distance(p, stop) < 60)
            rows.push_back(std::format(
                "B{}  {:.1f} M   NEXT {} S", unsigned(route) + 1,
                distance(p, stop),
                transport::nextArrival(l, m.elapsed(route, state.tick), i) /
                    60));
        }
      }
      if (std::abs(p.x - n.metro.x[2]) < 234)
        rows.emplace_back("G101 OPEN / HARBOR CITY");
      rows.emplace_back("E BOARD   R PASS   O MAP");
    }
    rows.push_back("TRANSIT CARD " + money(m.card));
    rows.push_back("F1 ORE " + std::to_string(state.chain.rail.delivered) +
                   " T");
  } else if (game.atPower()) {
    auto a = game.power();
    auto &s = state;
    auto &j = line.jobs;
    auto p = architecture::powerSite::local(game.position());
    auto at = game.station();
    bool repairing = at == Station::Pump;
    auto job = repairing ? Occupation::MechanicalTechnician
                         : Occupation::PowerPlantTechnician;
    auto &careerAt = j.careers[unsigned(job)];
    auto stage = task.owner == job ? task.stage : Offered;
    rows = {repairing ? "P-04 / FEED PUMP" : "NORTH / POWER DISTRICT",
            std::format("GAS {:.1f}   PV {:.1f} MW", a.gas.outputMW,
                        a.solar.outputMW),
            std::format("220 / 35 KV    {:.1f} MW", a.balance.generated)};
    if (a.balance.shortage > 0) {
      rows.emplace_back(a.balance.generated ? "BROWNOUT / M01 PAUSED"
                                            : "BLACKOUT");
      rows.push_back(std::format("DEFICIT {:.1f} MW", a.balance.shortage));
    }
    if (p.x > 16) {
      auto &b = s.chain.bin(economy::Good::Steel);
      rows.emplace_back("REGIONAL FREIGHT");
      rows.push_back(std::format("ORE CARTS {}  STEEL {} T", s.chain.playerOre,
                                 b.produced));
      rows.push_back(
          std::format("ON HAND {}  INBOUND {}", b.available, b.inTransit));
      rows.push_back(std::format("DISPATCHED {}", s.chain.route.next - 1));
    } else {
      rows.emplace_back(catalog[unsigned(job)]);
      rows.push_back(std::format("LV {}  XP {}  OK {}", careerAt.level(),
                                 careerAt.xp, careerAt.qualified));
      auto item = repairing ? economy::Good::Spares : economy::Good::Fuel;
      auto quote =
          task.owner == job && task.active()
              ? task.quote
              : economy::Quote{trade(job).base,
                               economy::offerBP(s.chain.market, item,
                                                s.chain.bin(item).available),
                               careerAt.skill()};
      rows.push_back(std::format("{} / {}", labels.at(unsigned(stage)),
                                 money(economy::piecework(quote, 10000))));
      auto r =
          task.owner == job ? s.inspection.readings : std::array<unsigned, 3>{};
      if (repairing) {
        rows.emplace_back(s.controls.pumpFault ? "FAULT / BEARING P-04"
                                               : "PUMP RUNNING");
        rows.push_back(
            std::format("RMS {:.1f} -> {:.1f} MM/S", r[0] / 10., r[2] / 10.));
        rows.push_back(
            std::format("REWORK {} / SPARES {}", task.retries,
                        s.chain.bin(economy::Good::Spares).available));
        rows.emplace_back("V FAULT  TAB SELECT");
        rows.emplace_back(stage == AwaitingInspection
                              ? "E ACCEPT REPAIR"
                              : "E DIAGNOSE / FIT / TEST");
      } else {
        rows.push_back(
            std::format("LOG {:.1f} MW / {} L/H", r[0] / 100., r[1]));
        rows.push_back(std::format("SAMPLE GT {:.1f} MW", r[2] / 100.));
        constexpr std::array prompts{"TAB + E AT SWITCHYARD",
                                     "E RECORD BUS",
                                     "E COOLING / EAST",
                                     "E TURBINE / HALL",
                                     "E CONTROL / REPORT",
                                     "E ACCEPT / RESTORE",
                                     "E RECHECK",
                                     "",
                                     "CHECKLIST PAID",
                                     "TAB + E AT SWITCHYARD"};
        rows.emplace_back(prompts.at(unsigned(stage)));
        if (at == Station::Control) {
          rows.emplace_back("G GRID  H WATER  L SEWER");
          rows.emplace_back("C FREIGHT  [ TREAT  ] WASTE");
          rows.emplace_back("R MINE   F DEMAND");
          rows.emplace_back("V STATION SHUTDOWN");
        }
      }
      if (task.active())
        rows.emplace_back(task.pauses ? "PAUSED / J RESUME"
                                      : "J PAUSE  O TEST  X CANCEL");
    }
    if (s.controls.shutdown)
      rows.emplace_back("STATION OFFLINE");
    if (s.chain.market.demandBP != 10000)
      rows.emplace_back("MARKET / HIGH DEMAND");
    if (s.controls.waterCut)
      rows.emplace_back("WATER CUT");
    if (s.controls.sewerCut)
      rows.emplace_back("SEWER FULL");
    if (s.controls.noTreatment)
      rows.emplace_back("PRETREATMENT OFFLINE");
    if (s.controls.wasteFull)
      rows.emplace_back("RECYCLING FULL");
    if (s.controls.freightCut)
      rows.emplace_back("FREIGHT BLOCKED");
    if (!s.chain.mineOpen)
      rows.emplace_back("ORE MINE STOPPED");
    if (s.chain.work[unsigned(economy::Good::Steel)].blockage &
        bit(PauseReason::Stockout))
      rows.emplace_back("STEEL / INPUT SHORTAGE");
    rows.push_back("BALANCE " + money(j.ledger.wallet()));
  } else if (game.inField()) {
    auto q = game.position();
    auto &f = game.field;
    auto &j = line.jobs;
    Point l = q - Point(f.lab.lobby);
    bool lab = std::abs(l.x) < 14;
    auto i = f.branch(q);
    if (lab || i == 3) {
      auto job = lab ? Occupation::LabResearcher : Occupation::Miner;
      auto &c = j.careers[unsigned(job)];
      rows = {lab ? std::string(f.lab.labels[state.lift.level + 2])
                  : "FE1 / IRON DRIFT",
              std::string(catalog[unsigned(job)]),
              std::format("LV {}  XP {}  OK {}", c.level(), c.xp, c.qualified)};
      rows.push_back(lab ? "B4 / 800.00 PER REPORT" : "120.00 PER ORE CART");
      if (lab) {
        rows.push_back("[ UP   ] DOWN   IN LIFT");
        rows.push_back("B4 / RIGHT AISLE TERMINAL");
        if (state.lift.level == 4)
          rows.push_back(state.miscalibrated ? "AX17 / BIAS +90  LIMIT 50"
                                             : "AX17 / BIAS 0  LIMIT 50");
      } else {
        double run = q.y - f.mine.drift.portal.y;
        rows.push_back(
            std::format("RESERVE {} T", f.mine.seam.remaining(state.mined)));
        if (task.owner == job && task.stage == Running)
          rows.push_back(std::format("SCALE {:+.1f} M", run + 6.55));
        else
          rows.push_back(std::format("FACE {:+.1f} M", 27. - run));
      }
      if (lab && task.owner == job &&
          (task.stage == Running || task.stage == AwaitingInspection ||
           task.stage == Rework || task.stage == Settled)) {
        auto reading = underground::scan(task.instance, state.miscalibrated);
        rows.push_back(
            std::format("PEAK ERROR {} / LIMIT 50", reading.peakError()));
      }
      rows.push_back("BALANCE " + money(j.ledger.wallet()));
      if (j.occupation != job)
        rows.emplace_back("TAB SELECT AT WORKSITE");
      else {
        auto stage = task.owner == job ? task.stage : Offered;
        rows.emplace_back(labels.at(unsigned(stage)));
        constexpr std::array assay{"E CLAIM",          "E VERIFY SAMPLE",
                                   "O BIAS / E LOCK",  "E RUN SCAN",
                                   "E WRITE REPORT",   "E SUBMIT",
                                   "O RESET / E LOCK", "",
                                   "E NEXT TEST",      "E CLAIM"};
        constexpr std::array haul{
            "E CLAIM AT FACE",     "E EXTRACT", "E LOAD", "",
            "YARD LINE / E WEIGH", "E SUBMIT",  "",       "",
            "RETURN TO FACE",      "E CLAIM"};
        rows.emplace_back((lab ? assay : haul).at(unsigned(stage)));
      }
    } else if (i)
      rows.emplace_back(
          std::array{"K01 KARST", "K02 RIVER", "K03 BASALT"}.at(*i));
    else
      rows = {"WEST FIELD ROAD", "POWER SOUTH AT X -216", "LAB / IRON / KARST",
              "RIVER / BASALT"};
  } else if (game.atAssembly()) {
    auto &jobs = line.jobs;
    auto &c = jobs.careers[unsigned(Occupation::AutomotiveAssembler)];
    bool current = task.owner == Occupation::AutomotiveAssembler;
    auto stage = current ? task.stage : Offered;
    constexpr std::array prompts{"E CLAIM UNIT",       "R KIT / E RESERVE",
                                 "F SOCKET / E LOCK",  "E START",
                                 "E TORQUE NEXT BOLT", "E INSPECT / SUBMIT",
                                 "O RESET / E LOCK",   "ACCEPTED",
                                 "E NEXT UNIT",        "E NEW UNIT"};
    rows = {"A03 / FINAL ASSEMBLY", "AutomotiveAssembler",
            std::format("LV {}   XP {}   OK {}", c.level(), c.xp, c.qualified),
            "1 MODULE / BASE 100.00"};
    if (jobs.occupation != Occupation::AutomotiveAssembler)
      rows.emplace_back("TAB SELECT ASSEMBLER");
    else {
      rows.push_back(std::format("ORDER {} / {}", current ? task.instance : 0,
                                 labels.at(unsigned(stage))));
      rows.push_back(std::format(
          "KIT {}  SOCKET {}  BOLTS {}/4", current ? line.part : 0,
          current ? line.fixture : 0, current ? task.fasteners : 0));
      rows.push_back(std::format("OFFSET {} UM / LIMIT 50",
                                 current ? line.offsetMicrons : 0));
      rows.push_back(std::format("WALLET {}   PAID {}",
                                 money(jobs.ledger.wallet()),
                                 jobs.ledger.entries().size()));
      if (stage == Settled)
        rows.push_back("UNIT PAID +" +
                       money(jobs.ledger.entries().at(jobs.key()).credit));
      pauseRows(task.pauses | line.service.regional);
      rows.emplace_back(prompts.at(unsigned(stage)));
      rows.emplace_back("J PAUSE  X ABANDON  F5 SAVE");
    }
  } else if (game.atPanel() &&
             line.jobs.occupation != Occupation::IndustrialRobotOperator) {
    rows = {std::string(catalog[unsigned(line.jobs.occupation)]),
            "TAB TO ROBOT OPERATOR"};
  } else if (game.atPanel()) {
    bool own = task.owner == Occupation::IndustrialRobotOperator;
    auto stage = own ? task.stage : Offered;
    auto next = line.jobs.offer(
        economy::offerBP(state.chain.market, economy::Good::Machinery,
                         state.chain.bin(economy::Good::Machinery).available));
    auto quote = own && task.active() ? task.quote : next;
    rows = {
        "M01 / ROBOT OPERATOR",
        std::format("LV {}   QUALIFIED {}   XP {}", career.level(),
                    career.qualified, career.xp),
        std::format("ORDER {} / {}", own ? task.instance : 0,
                    labels.at(unsigned(stage))),
        "1 BATCH / 100 PARTS",
        std::format("BASE {}  EST {}", money(quote.base),
                    money(economy::piecework(quote, 10000))),
        std::format("PART {}  FIX {}  OFFSET {} UM", line.part, line.fixture,
                    line.offsetMicrons),
        std::format("CYCLE {}%   REWORK {}",
                    line.robot.tick * 100 / industry::Robot::duration,
                    task.retries),
        std::format("QUALITY {}   LIMIT 50 UM", task.quality ? "PASS"
                                                : line.offsetMicrons > 50
                                                    ? "FAIL"
                                                    : "PENDING"),
        std::format("RAW {}  HELD {}  WIP {}", stock.available, stock.reserved,
                    stock.inProgress),
        std::format("QC {}  REWORK {}  DONE {}", stock.awaiting, stock.rework,
                    stock.finished),
        std::format("SCRAP {}  SHIPPED {}", stock.scrap, stock.shipped),
        std::format("GRID {} / FREIGHT {} / {}",
                    line.service.power &&
                            !(line.service.regional & bit(PauseReason::Power))
                        ? "ON"
                        : "OFF",
                    line.service.freight &&
                            !(line.service.regional & bit(PauseReason::Freight))
                        ? "ON"
                        : "OFF",
                    line.service.fault ||
                            (line.service.regional & bit(PauseReason::Fault))
                        ? "FAULT"
                        : "OK"),
        std::format("LEDGER {}  WALLET {}", line.jobs.ledger.entries().size(),
                    money(line.jobs.ledger.wallet()))};
    if (own && task.stage == Settled)
      rows.push_back(
          "BATCH PAID  +" +
          money(line.jobs.ledger.entries().at(line.jobs.key()).credit));
    pauseRows(task.pauses | line.service.regional);
    rows.push_back(instructions.at(unsigned(stage)));
    if (task.active() && task.stage != Running)
      rows.emplace_back("J PAUSE   X ABANDON");
    rows.emplace_back("ENTER LEDGER   F5 SAVE");
  } else if (state.rider) {
    rows = {"B1 / CITY SHUTTLE", bus.leg ? "WORKS TO HOMES" : "HOMES TO WORKS",
            std::format("{:.1f} KM/H   {}", bus.speed * 3.6,
                        state.rider->seated ? "SEATED" : "STANDING"),
            "SPACE SIT / STAND", "E EXIT AT FRONT DOOR"};
  } else {
    auto &r = game.site.rooms[k];
    auto q = r.local(Point(state.feet));
    double distance =
        glm::distance(Point(state.feet), game.site.bus.stops[k].platform);
    rows = {k ? "M01 / ASSEMBLY" : "NORTH / RESIDENCE",
            std::format("B1 {}   {} M", k ? "TO HOMES" : "TO WORKS",
                        int(std::ceil(distance))),
            std::format("NEXT BUS / {} S",
                        int(std::ceil(bus.eta(game.site.bus, k))))};
    if (k && q.y > 1 && !game.atPanel()) {
      for (auto &h : game.campus.halls) {
        auto p = h.local(q);
        if (p.y > 0 && p.y < h.depth && std::abs(p.x) < h.width / 2)
          rows[0] = std::array{
              "M01 / BODY IN WHITE", "P02 / PRESS SHOP", "A03 / FINAL ASSEMBLY",
              "W04 / LOGISTICS",     "R05 / OFFICE",     "E06 / MAINTENANCE",
              "C07 / MACHINING",     "F08 / COLD CHAIN"}[unsigned(h.program)];
      }
      auto target = game.campus.hall(architecture::Program::Assembly)
                        .yard(architecture::assemblyTerminal) -
                    q;
      rows[1] = std::format("A03 / ASSEMBLY {} M", int(glm::length(target)));
      rows[2] = "WEST / POWER + LAB + MINE";
    }
    if (line.service.intrusion)
      rows.emplace_back("SAFETY STOP / EXIT CELL");
    if (glm::length(q) < 1.48)
      rows.emplace_back("E SLIDE DOOR");
    else if (distance < 1.38)
      rows.emplace_back("E BOARD AT OPEN DOOR");
    else if (k && q.y > 0 && q.y < game.site.rooms[1].depth &&
             std::abs(q.x) < game.site.rooms[1].width / 2)
      rows.emplace_back("WALK TO CELL 06");
    else
      rows.emplace_back("WASD WALK / E USE");
  }
  if (!game.notice.empty())
    rows.push_back(game.notice);
  int scale = width >= 850 && height >= 550 ? 2 : 1;
  int step = scale * 11;
  int pw = std::min(width, (game.atPanel() || game.atAssembly() ||
                                    game.showReceipts || game.downtown()
                                ? 204
                                : 169) *
                               scale),
      ph = std::min(height, step * int(rows.size()) +
                                scale * (expressReceipt ? 43 : 11));
  int x = std::min(22, width - pw), y = std::min(24, height - ph);
  if (!game.showReceipts && game.atPower() && game.station() == Station::Pump)
    x = width - pw - x;
  Overlay::Patch panel{unsigned(x), unsigned(y), unsigned(pw), unsigned(ph),
                       std::vector<std::uint32_t>(pw * ph, 0xe32a1e12)};
  for (int i = 0; i < ph; ++i)
    panel.pixels[i * pw] = 0xffbde647;
  if (expressReceipt) {
    for (int j = 0; j < ph; ++j)
      for (int i = 0; i < pw; ++i) {
        auto &pixel = panel.pixels[j * pw + i];
        pixel = j < scale * 17 ? 0xff706213u : 0xf32a1b10u;

        if (j < scale * 17 && i > pw - 27 * scale && i < pw - 7 * scale &&
            std::abs(j / scale - 8) < 2)
          pixel = 0xffdddfde;
      }
  }
  static city::home::hud::Font font;
  for (unsigned i = 0; i < rows.size(); i++) {
    int left = scale * 6;
    auto color = i == 0 ? 0xffbde647u
                 : i == rows.size() - 1 || rows[i].starts_with("BATCH PAID")
                     ? 0xff5adcfdu
                     : 0xfff9f6e9u;
    int baseline = 10 * scale + i * step;
    int size = 9 * scale;
    if (expressReceipt) {
      baseline = (i == 0   ? 12
                  : i == 1 ? 30
                  : i == 2 ? 49
                  : i < 6  ? 62 + int(i - 3) * 10
                           : 94 + int(i - 6) * 11) *
                 scale;
      size = (i == 2 ? 17 : i == 0 || i == 6 ? 9 : 8) * scale;
      left = 9 * scale;
      color = i == 2             ? 0xffade77fu
              : i == 0 || i == 6 ? 0xffffffffu
                                 : 0xffe5d6bbu;
    }
    for (char c : rows[i]) {
      const auto &glyph = font.get(c, size);
      int top = baseline - glyph.top;
      for (int j = 0; j < glyph.height && top + j < ph; ++j)
        for (int a = 0; a < glyph.width && left + a < pw; ++a) {
          auto alpha = glyph.coverage[j * glyph.width + a];
          auto &pixel = panel.pixels[(top + j) * pw + left + a];
          unsigned result = 0;
          for (unsigned shift = 0; shift < 32; shift += 8) {
            unsigned fg = (color >> shift) & 255, bg = (pixel >> shift) & 255;
            result |= ((alpha * fg + (255 - alpha) * bg) / 255) << shift;
          }
          pixel = result;
        }
      left += glyph.advance;
    }
  }
  o->patches.push_back(std::move(panel));
  return o;
}
} // namespace omg::industrial
