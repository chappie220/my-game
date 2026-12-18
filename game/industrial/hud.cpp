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
  if (game.showReceipts) {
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
    rows.emplace_back("ENTER CLOSE");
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
      rows = {"WEST FIELD ROAD", "LAB / IRON / KARST", "RIVER / BASALT"};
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
      rows.emplace_back(task.pauses ? "PAUSED / CHECK UTILITIES"
                                    : prompts.at(unsigned(stage)));
      rows.emplace_back("J PAUSE  X ABANDON  F5 SAVE");
    }
  } else if (game.atPanel() &&
             line.jobs.occupation != Occupation::IndustrialRobotOperator) {
    rows = {std::string(catalog[unsigned(line.jobs.occupation)]),
            "TAB TO ROBOT OPERATOR"};
  } else if (game.atPanel()) {
    bool own = task.owner == Occupation::IndustrialRobotOperator;
    auto stage = own ? task.stage : Offered;
    auto quote = own && task.instance ? task.quote : line.jobs.offer(10000);
    rows = {"M01 / ROBOT OPERATOR",
            std::format("LV {}   QUALIFIED {}   XP {}", career.level(),
                        career.qualified, career.xp),
            std::format("ORDER {} / {}", own ? task.instance : 0,
                        labels.at(unsigned(stage))),
            "1 BATCH / 100 PARTS",
            std::format("BASE {}  EST {}", money(quote.base),
                        money(economy::piecework(quote, 10000))),
            std::format("PART {}  FIX {}  OFFSET {} UM", line.part,
                        line.fixture, line.offsetMicrons),
            std::format("CYCLE {}%   REWORK {}",
                        line.robot.tick * 100 / industry::Robot::duration,
                        task.retries),
            std::format("QUALITY {}   LIMIT 50 UM", task.quality ? "PASS"
                                                    : line.offsetMicrons > 50
                                                        ? "FAIL"
                                                        : "PENDING"),
            std::format("RAW {}  HELD {}  WIP {}", stock.available,
                        stock.reserved, stock.inProgress),
            std::format("QC {}  REWORK {}  DONE {}", stock.awaiting,
                        stock.rework, stock.finished),
            std::format("SCRAP {}  SHIPPED {}", stock.scrap, stock.shipped),
            std::format("GRID {} / FREIGHT {} / {}",
                        line.service.power ? "ON" : "OFF",
                        line.service.freight ? "ON" : "OFF",
                        line.service.fault ? "FAULT" : "OK"),
            std::format("LEDGER {}  WALLET {}",
                        line.jobs.ledger.entries().size(),
                        money(line.jobs.ledger.wallet()))};
    if (own && task.stage == Settled)
      rows.push_back(
          "BATCH PAID  +" +
          money(line.jobs.ledger.entries().at(line.jobs.key()).credit));
    constexpr std::array reasons{"MANUAL",    "POWER",    "WATER", "SEWER",
                                 "FREIGHT",   "NO STOCK", "FULL",  "FAULT",
                                 "INTRUSION", "OFFLINE"};
    for (unsigned i = 0; i < reasons.size(); ++i)
      if (task.pauses & (1u << i))
        rows.push_back(std::string("PAUSE / ") + reasons[i]);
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
      rows[2] = "WEST / LAB + MINE + CAVES";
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
  int pw = std::min(width,
                    (game.atPanel() || game.atAssembly() ? 204 : 169) * scale),
      ph = std::min(height, step * int(rows.size()) + scale * 11);
  int x = std::min(22, width - pw), y = std::min(24, height - ph);
  Overlay::Patch panel{unsigned(x), unsigned(y), unsigned(pw), unsigned(ph),
                       std::vector<std::uint32_t>(pw * ph, 0xe32a1e12)};
  for (int i = 0; i < ph; ++i)
    panel.pixels[i * pw] = 0xffbde647;
  static city::home::hud::Font font;
  for (unsigned i = 0; i < rows.size(); i++) {
    int left = scale * 6;
    auto color = i == 0 ? 0xffbde647u
                 : i == rows.size() - 1 || rows[i].starts_with("BATCH PAID")
                     ? 0xff5adcfdu
                     : 0xfff9f6e9u;
    for (char c : rows[i]) {
      const auto &glyph = font.get(c, 9 * scale);
      int top = 10 * scale + i * step - glyph.top;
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
