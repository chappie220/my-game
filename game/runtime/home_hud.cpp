#include "game/runtime/home_hud.hpp"
#include "game/runtime/home_hud_font.hpp"
#include <cmath>
#include <format>

namespace omg::city::home {
namespace {
using Patch = Overlay::Patch;
using Color = std::uint32_t;
using Text = std::u32string;
using View = std::u32string_view;
using hud::Font;
using Notice = HudInfo::Notice;

constexpr Color color(unsigned rgb, unsigned alpha = 255) {
  return ((rgb >> 16u) & 255u) | (rgb & 0xff00u) | ((rgb & 255u) << 16u) |
         (alpha << 24u);
}
constexpr auto ink = color(0x0b181b, 221), paper = color(0xfff8e8),
               muted = color(0xcad7d3), jade = color(0x8cedc8),
               dark = color(0x0d2f29), hairline = color(0xd0efe9, 85);
Text ascii(const std::string &s) { return {s.begin(), s.end()}; }

// Composite antialiased marks in each patch while keeping straight alpha.
// The renderer blends the completed patch with the HDR tone pass.
void pixel(Patch &p, int x, int y, Color c, float opacity) {
  if (x < 0 || y < 0 || unsigned(x) >= p.width || unsigned(y) >= p.height ||
      opacity <= 0)
    return;
  auto &d = p.pixels[y * p.width + x];
  unsigned a = unsigned(std::round(float(c >> 24u) * std::min(opacity, 1.f)));
  if (!a)
    return;
  if (a == 255 || !d) {
    d = (a << 24u) | (c & 0xffffffu);
    return;
  }
  unsigned b = ((d >> 24u) * (255 - a) + 127) / 255;
  auto blend = [&](unsigned n) {
    return ((((c >> n) & 255u) * a + ((d >> n) & 255u) * b + (a + b) / 2) /
            (a + b))
           << n;
  };
  d = blend(0) | blend(8) | blend(16) | ((a + b) << 24u);
}
void box(Patch &p, int x, int y, int w, int h, int r, Color c,
         bool background = false) {
  if (x < 0 || y < 0 || w <= 0 || h <= 0 || unsigned(x + w) > p.width ||
      unsigned(y + h) > p.height)
    return;
  r = std::min({r, w / 2, h / 2});
  // A new panel and solid keycaps need blending only at rounded edges.
  for (int j = 0; j < h; ++j) {
    int dy = r - std::min(j, h - 1 - j);
    int inset = dy > 0 ? r : 0;
    if (background || (c >> 24u) == 255u)
      std::fill_n(p.pixels.begin() + std::ptrdiff_t(y + j) * p.width + x +
                      inset,
                  w - 2 * inset, c);
    else
      for (int i = inset; i < w - inset; ++i)
        pixel(p, x + i, y + j, c, 1.f);
    for (int i = 0; i < inset; ++i) {
      float coverage =
          float(r) + .5f - std::hypot(float(r - i) - .5f, float(dy) - .5f);
      pixel(p, x + i, y + j, c, coverage);
      pixel(p, x + w - 1 - i, y + j, c, coverage);
    }
  }
}
void label(Patch &p, Font &font, int x, int y, View text, int size, Color c) {
  for (auto ch : text) {
    auto &g = font.get(ch, size);
    for (int j = 0; j < g.height; ++j)
      for (int i = 0; i < g.width; ++i)
        pixel(p, x + g.left + i, y - g.top + j, c,
              g.coverage[j * g.width + i] / 255.f);
    x += g.advance;
  }
}
void disc(Patch &p, float x, float y, float r, Color c, float stroke = 0) {
  for (int j = int(y - r - 1); j <= y + r + 1; ++j)
    for (int i = int(x - r - 1); i <= x + r + 1; ++i) {
      float d = std::hypot(i + .5f - x, j + .5f - y) - r;
      pixel(p, i, j, c,
            stroke > 0 ? .5f + stroke * .5f - std::abs(d) : .5f - d);
    }
}
void line(Patch &p, float x, float y, float a, float b, float weight, Color c) {
  float dx = a - x, dy = b - y;
  for (int j = int(std::min(y, b) - weight); j <= std::max(y, b) + weight; ++j)
    for (int i = int(std::min(x, a) - weight); i <= std::max(x, a) + weight;
         ++i) {
      float u = i + .5f - x, v = j + .5f - y;
      float t = std::clamp((u * dx + v * dy) / (dx * dx + dy * dy), 0.f, 1.f);
      pixel(p, i, j, c,
            .5f + .5f * weight - std::hypot(u - dx * t, v - dy * t));
    }
}

enum class Icon : std::uint8_t { Address, Clock, Drop };
void pictogram(Patch &p, Icon icon, int x, int y, int size, Color c) {
  float d = size / 20.f;
  auto path = [&](float a, float b, float u, float v) {
    line(p, x + a * d, y + b * d, x + u * d, y + v * d, 1.6f * d, c);
  };
  switch (icon) {
  case Icon::Address:
    // A roof and the two exposed sides of a cutaway floor.
    for (float s : {-1.f, 1.f}) {
      path(0, -9, s * 9, -4);
      path(s * 9, -4, 0, 1);
      path(s * 9, 2, 0, 7);
    }
    break;
  case Icon::Clock:
    disc(p, x, y, 8.4f * d, c, 1.5f * d);
    path(0, -4.6f, 0, 0);
    path(0, 0, 3.3f, 1.9f);
    break;
  case Icon::Drop:
    for (float s : {-1.f, 1.f})
      path(0, -8, s * 5, 0);
    for (int j = y; j <= y + size / 2; ++j)
      for (int i = x - size / 2; i <= x + size / 2; ++i) {
        auto dist = std::hypot(i + .5f - x, j + .5f - y - 2 * d);
        pixel(p, i, j, c, .5f + .8f * d - std::abs(dist - 5.4f * d));
      }
    break;
  }
}
struct Scale {
  double factor;
  int operator()(int n) const {
    return std::max(1, int(std::round(factor * n)));
  }
};

struct Strip {
  Font &font;
  Scale px;
  Patch p;
  int cursor, center;
  Strip(Font &f, Scale scale, int width, int height, int margin)
      : font(f), px(scale), p{0, 0, unsigned(width), unsigned(height), {}},
        cursor(margin), center(height / 2) {
    p.pixels.resize(std::size_t(p.width) * p.height);
    box(p, 0, 0, width, height, px(5), ink, true);
  }
  void text(View s, int size, Color c = paper) {
    label(p, font, cursor, center, s, px(size), c);
    cursor += font.width(s, px(size));
  }
  void icon(Icon i, int size, Color c) {
    pictogram(p, i, cursor + px(size) / 2, center, px(size), c);
    cursor += px(size);
  }
  void gap(int n) { cursor += px(n); }
  void divider() {
    gap(12);
    box(p, cursor, center - px(8), px(1), px(16), 0, hairline);
    gap(12);
  }
  void key(View keyText, bool active = false) {
    int w = std::max(px(21), font.width(keyText, px(13)) + px(10));
    box(p, cursor, center - px(10), w, px(20), px(3), active ? jade : paper);
    int left = cursor + (w - font.width(keyText, px(13))) / 2;
    label(p, font, left, center, keyText, px(13), dark);
    cursor += w;
  }
};

HudInfo displayed(HudInfo h) {
  auto quantize = [](double v, double factor, double limit) {
    return std::isfinite(v)
               ? std::round(std::clamp(v, -limit, limit) * factor) / factor
               : 0.;
  };
  h.hour = std::isfinite(h.hour) ? std::floor(std::clamp(h.hour, 0., 24.) * 60.)
                                 : 0.;
  h.celsius = quantize(h.celsius, 10, 999.) + 0.;
  if (h.tour || h.cutaway) {
    h.target = Target::None;
    h.powered = false;
  }
  if (h.tour)
    h.help = false;
  if (!h.inside || h.cutaway) {
    h.humidity = 0.;
    h.co2 = 0.;
    h.purpose = Purpose::Hall;
    h.powered = false;
  }
  h.humidity = quantize(h.humidity, 100, 1.);
  h.co2 = quantize(h.co2, 1, 999999.);
  if (!h.powered)
    h.lit = false;
  if (h.target == Target::None)
    h.open = false;
  if (h.target != Target::Door || h.open)
    h.locked = false;
  if (h.target != Target::Door || h.open || !h.inside) {
    h.viewer = false;
    h.canBolt = false;
  }
  if (!h.help)
    h.persistent = false;
  return h;
}

class Layout {
  const HudInfo &info;
  Font &font;
  Scale px;
  int w, h, pad, bar;
  Overlay output;
  bool zh;
  View tr(View chinese, View english) const { return zh ? chinese : english; }
  int measure(View text, int size = 14) { return font.width(text, px(size)); }
  int keyWidth(View text) {
    return std::max(px(21), measure(text, 13) + px(10));
  }
  void send(Patch &p, int x, int y) {
    if (x < 0 || y < 0 || x + int(p.width) > w || y + int(p.height) > h)
      return;
    p.x = x;
    p.y = y;
    output.patches.push_back(std::move(p));
  }
  View room() const {
    if (info.cutaway)
      return tr(U"楼层剖面", U"SECTION");
    if (!info.inside)
      return tr(U"室外", U"OUTSIDE");
    switch (info.purpose) {
    case Purpose::Hall:
      return tr(U"门厅", U"HALL");
    case Purpose::Living:
      return tr(U"客厅", U"LOUNGE");
    case Purpose::Kitchen:
      return tr(U"厨房", U"KITCHEN");
    case Purpose::Bedroom:
      return tr(U"卧室", U"BEDROOM");
    case Purpose::Study:
      return tr(U"书房", U"STUDY");
    case Purpose::Bath:
      return tr(U"浴室", U"BATH");
    case Purpose::Shop:
      return tr(U"商铺", U"SHOP");
    case Purpose::Office:
      return tr(U"办公室", U"OFFICE");
    case Purpose::Workshop:
      return tr(U"车间", U"WORKSHOP");
    case Purpose::Warehouse:
      return tr(U"仓库", U"WAREHOUSE");
    case Purpose::Reception:
      return tr(U"接待厅", U"RECEPTION");
    case Purpose::Reading:
      return tr(U"阅览室", U"READING ROOM");
    }
    return tr(U"室内", U"INDOORS");
  }
  void status() {
    Text number = info.building
                      ? ascii(std::format("{:04}", info.building % 10000))
                      : U"";
    if (!number.empty() && zh)
      number += U" 号";
    Text floor;
    if (info.floor && (info.inside || info.cutaway)) {
      floor = ascii(std::to_string(info.floor));
      if (info.cutaway && info.floors)
        floor += ascii(std::format("/{}", info.floors));
      floor += zh ? U" 层" : U"F";
    }
    int minute = int(info.hour) % 1440;
    auto time = ascii(std::format("{:02}:{:02}", minute / 60, minute % 60));
    Text temp =
        ascii(std::format("{:.1f}", info.celsius)) + (zh ? U"°C" : U"C");
    auto rh = ascii(std::format("{}%", int(std::lround(info.humidity * 100.))));
    auto ppm = (zh ? U"CO₂  " : U"CO2 ") +
               ascii(std::to_string(int(info.co2))) + (zh ? U" ppm" : U" PPM");
    int left = 2 * px(13) + px(18) + px(9) + measure(room(), 16);
    int right = 2 * px(13) + px(16) + px(8) + measure(time, 15);
    int free = w - 3 * pad - left - right;
    auto reserve = [&](bool show, int width, int &target) {
      if (!show || width > free)
        return false;
      target += width;
      free -= width;
      return true;
    };
    bool level = reserve(!floor.empty(), px(10) + measure(floor), left);
    bool address = reserve(!number.empty(), 2 * px(12) + measure(number), left);
    bool weather = reserve(true, 2 * px(12) + measure(temp), right);
    bool air = reserve(info.inside && !info.cutaway,
                       px(14) + px(15) + px(6) + measure(rh) + px(14) +
                           measure(ppm, 13),
                       right);
    Strip place(font, px, left, bar, px(13));
    place.icon(Icon::Address, 18, jade);
    place.gap(9);
    place.text(room(), 16);
    if (level) {
      place.gap(10);
      place.text(floor, 14, jade);
    }
    if (address) {
      place.divider();
      place.text(number, 14, muted);
    }
    send(place.p, pad, pad);
    if (free < 0)
      return;
    Strip conditions(font, px, right, bar, px(13));
    conditions.icon(Icon::Clock, 16, jade);
    conditions.gap(8);
    conditions.text(time, 15);
    if (weather) {
      conditions.divider();
      conditions.text(temp, 14);
    }
    if (air) {
      conditions.gap(14);
      conditions.icon(Icon::Drop, 15, jade);
      conditions.gap(6);
      conditions.text(rh, 14);
      conditions.gap(14);
      conditions.text(ppm, 13, muted);
    }
    send(conditions.p, w - right - pad, pad);
  }

  void reticle() {
    int n = px(7);
    Patch p{0, 0, unsigned(2 * n), unsigned(2 * n), {}};
    p.pixels.resize(std::size_t(p.width) * p.height);
    bool focus = info.target != Target::None;
    disc(p, n, n, px(3), color(0x041319, 138));
    disc(p, n, n, px(2), focus ? jade : paper);
    if (focus)
      disc(p, n, n, px(5), color(0x91f6d3, 226), px(1));
    send(p, w / 2 - n, h / 2 - n);
  }

  void controls() {
    using Hint = std::pair<View, View>;
    std::vector<Hint> hints;
    auto add = [&](View key, View chinese, View english) {
      hints.emplace_back(key, tr(chinese, english));
    };
    if (info.help) {
      bool compact = h < px(411);
      add(U"WASD", U"移动", U"MOVE");
      if (!compact)
        add(U"SHIFT", U"快跑", U"RUN");
      add(tr(U"左键拖动", U"DRAG"), U"转动视角或用方向键",
          U"LOOK OR ARROW KEYS");
      add(U"E", U"开关门窗或按门铃", U"DOOR, WINDOW OR BELL");
      add(U"F", U"从屋内反锁或解锁", U"TURN ENTRY LOCK");
      add(tr(U"滚轮", U"WHEEL"), U"调节开门角度", U"ADJUST DOOR ANGLE");
      add(tr(U"按住右键", U"HOLD RMB"), U"从屋内看猫眼",
          U"LOOK THROUGH VIEWER");
      add(U"L", U"开关灯光", U"LIGHTS");
      add(U"TAB", U"楼层剖面", U"SECTION");
      add(U"[  ]", U"切换楼层", U"CHANGE FLOOR");
      if (info.persistent && !compact)
        add(U"F5", U"保存进度", U"SAVE");
      if (!compact)
        add(U"F2", U"隐藏或显示界面", U"TOGGLE HUD");
      if (!compact)
        add(U"ESC", U"退出", U"QUIT");
      add(U"H", U"收起帮助", U"CLOSE HELP");
      int keys{}, labels{};
      for (auto [key, name] : hints) {
        keys = std::max(keys, keyWidth(key));
        labels = std::max(labels, measure(name));
      }
      int width = 2 * px(15) + keys + px(15) + labels;
      int pitch = std::min(px(29), (h - 3 * pad - bar - 2 * px(10)) /
                                       int(hints.size()));
      if (pitch >= px(21) && width <= w - 2 * pad) {
        int height = 2 * px(10) + pitch * int(hints.size());
        Strip table(font, px, width, height, px(15));
        table.center = px(10) + pitch / 2;
        for (auto [key, name] : hints) {
          table.cursor = px(15) + (keys - keyWidth(key)) / 2;
          table.key(key, key == U"H");
          table.cursor = 2 * px(15) + keys;
          table.text(name, 14, key == U"H" ? jade : paper);
          table.center += pitch;
        }
        send(table.p, pad, h - height - pad);
        return;
      }
      hints.clear();
    }
    if (info.cutaway) {
      add(U"TAB", U"返回", U"EXIT");
      if (info.floors > 1)
        add(U"[  ]", U"楼层", U"FLOOR");
    } else {
      add(U"H", U"操作", U"HELP");
      if (info.powered)
        add(U"L", info.lit ? U"关灯" : U"开灯",
            info.lit ? U"LIGHT OFF" : U"LIGHT ON");
      else if (info.building)
        add(U"TAB", U"剖面", U"SECTION");
    }
    int width = 2 * px(12) - px(15);
    for (auto [key, name] : hints)
      width += px(15) + keyWidth(key) + px(8) + measure(name);
    Strip panel(font, px, width, bar, px(12));
    for (auto [key, name] : hints) {
      panel.key(key);
      panel.gap(8);
      panel.text(name, 14);
      panel.gap(15);
    }
    send(panel.p, pad, h - pad - bar);
  }

  void prompt() {
    View text{};
    Text door;
    switch (info.notice) {
    case Notice::Saved:
      text = tr(U"进度已保存", U"SAVED");
      break;
    case Notice::SaveFailed:
      text = tr(U"保存失败，请检查存档", U"SAVE FAILED");
      break;
    case Notice::Loaded:
      text = tr(U"已载入进度", U"LOADED");
      break;
    case Notice::Recovered:
      text = tr(U"已恢复上次存档", U"BACKUP LOADED");
      break;
    case Notice::NoSlot:
      text = tr(U"未指定存档位置", U"NO SAVE SLOT");
      break;
    case Notice::Blocked:
      text = tr(U"请让开门扇", U"STEP CLEAR OF DOOR");
      break;
    case Notice::None:
      break;
    }
    bool interact = text.empty();
    View key = U"E";
    if (interact) {
      if (info.target == Target::Door) {
        // Keep the primary binding on a narrow display. Fallback glyphs
        // can be substantially wider than the localised text.
        auto append = [&](View extra, View compact) {
          auto fits = [&](View part) {
            auto previous = door.size();
            door += part;
            int width = 2 * px(14) + keyWidth(key) + px(10) + measure(door, 16);
            if (width <= w)
              return true;
            door.resize(previous);
            return false;
          };
          if (!fits(extra) && !compact.empty())
            fits(compact);
        };
        door =
            info.open ? tr(U"关门", U"CLOSE DOOR") : tr(U"开门", U"OPEN DOOR");
        if (info.locked && info.canBolt) {
          key = U"F";
          door = tr(U"解锁", U"UNLOCK");
        } else if (info.locked) {
          door = tr(U"已从屋内反锁", U"LOCKED FROM INSIDE");
          interact = false;
        } else if (info.canBolt)
          append(tr(U"     F  反锁", U"     F  LOCK"),
                 tr(U"  F 反锁", U"  F LOCK"));
        if (info.viewer)
          append(tr(U"     按住右键  看猫眼", U"     HOLD RMB  PEEPHOLE"),
                 tr(U"  右键 猫眼", U"  RMB PEEK"));
        else if (w >= px(540) && !info.locked) {
          Text wheel{tr(U"     滚轮  ", U"     WHEEL  ")};
          wheel += ascii(std::to_string(info.degrees));
          wheel += tr(U"度", U" DEG");
          append(wheel, {});
        }
        text = door;
      } else if (info.target == Target::Bell)
        text = tr(U"按门铃", U"RING BELL");
      else if (info.target == Target::Window)
        text = info.open ? tr(U"关窗", U"CLOSE WINDOW")
                         : tr(U"开窗", U"OPEN WINDOW");
      else
        return;
    }
    int width = 2 * px(14) + measure(text, 16) +
                (interact ? keyWidth(key) + px(10) : 0);
    Strip hint(font, px, width, bar, px(14));
    if (interact) {
      hint.key(key, true);
      hint.gap(10);
    }
    hint.text(text, 16, interact ? paper : jade);
    send(hint.p, (w - width) / 2, h - pad - 2 * bar - px(12));
  }

public:
  Layout(const HudInfo &i, Font &f)
      : info(i), font(f),
        px{std::clamp(std::min(i.width / 960., i.height / 640.), .80, 3.5)},
        w(int(std::min(i.width, 65535u))), h(int(std::min(i.height, 65535u))),
        pad(px(24)), bar(px(38)), zh(f.chinese()) {}
  Overlay draw() {
    if (w < 2 * px(7) || h < 2 * px(7))
      return {};
    if (h >= 2 * (pad + bar) + px(18))
      status();
    if (!info.tour && h >= 2 * (pad + bar) + px(18))
      controls();
    if (!info.cutaway && !info.tour && !info.help)
      reticle();
    if (!info.help && h >= 2 * (pad + 2 * bar + px(12)) + px(18))
      prompt();
    return std::move(output);
  }
};
} // namespace

struct Hud::Impl {
  Font font;
  HudInfo previous;
  std::shared_ptr<const Overlay> image;
};
Hud::Hud() : impl_(std::make_unique<Impl>()) {}
Hud::~Hud() = default;

std::shared_ptr<const Overlay> Hud::draw(const HudInfo &input) {
  auto info = displayed(input);
  if (!impl_->image || info != impl_->previous) {
    impl_->font.begin();
    auto value = Layout(info, impl_->font).draw();
    impl_->image = std::make_shared<const Overlay>(std::move(value));
    impl_->previous = info;
  }
  return impl_->image;
}
} // namespace omg::city::home
