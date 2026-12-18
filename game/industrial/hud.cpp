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
  } else if (game.atPanel() && line.jobs.occupation == Occupation::BusDriver) {
    rows = {"BUS DRIVER / NO OFFERS", "TAB TO ROBOT OPERATOR"};
  } else if (game.atPanel()) {
    auto quote = task.instance ? task.quote : line.jobs.offer(10000);
    rows = {"M01 / ROBOT OPERATOR",
            std::format("LV {}   QUALIFIED {}   XP {}", career.level(),
                        career.qualified, career.xp),
            std::format("ORDER {} / {}", task.instance,
                        labels.at(unsigned(task.stage))),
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
    if (task.stage == Settled)
      rows.push_back(
          "BATCH PAID  +" +
          money(line.jobs.ledger.entries().at(line.jobs.key()).credit));
    constexpr std::array reasons{"MANUAL",    "POWER",    "WATER", "SEWER",
                                 "FREIGHT",   "NO STOCK", "FULL",  "FAULT",
                                 "INTRUSION", "OFFLINE"};
    for (unsigned i = 0; i < reasons.size(); ++i)
      if (task.pauses & (1u << i))
        rows.push_back(std::string("PAUSE / ") + reasons[i]);
    rows.push_back(instructions.at(unsigned(task.stage)));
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
    if (line.service.intrusion)
      rows.emplace_back("SAFETY STOP / EXIT CELL");
    if (glm::length(q) < 1.48)
      rows.emplace_back("E SLIDE DOOR");
    else if (distance < 1.38)
      rows.emplace_back("E BOARD AT OPEN DOOR");
    else if (k && q.y > 0)
      rows.emplace_back("WALK TO CELL 06");
    else
      rows.emplace_back("WASD WALK / E USE");
  }
  if (!game.notice.empty())
    rows.push_back(game.notice);
  int scale = width >= 850 && height >= 550 ? 2 : 1;
  int step = scale * 11;
  int pw = std::min(width, (game.atPanel() ? 204 : 169) * scale),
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
