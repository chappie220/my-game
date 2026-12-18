#include "game/industrial/models.hpp"
#include "game/runtime/home_hud_font.hpp"
#include <format>
namespace omg::industrial {
std::shared_ptr<Overlay> transitMap(const transport::Network &n,
                                    const glm::mat4 &projection, int w, int h) {
  using namespace transport;
  using enum Service;
  // Draw the actual stop locations and sampled alignments in the aerial camera.
  auto out = std::make_shared<Overlay>();
  constexpr int width = 1280, height = 720;
  using Pixel = std::uint32_t;
  Overlay::Patch p{0, 0, unsigned(w), unsigned(h),
                   std::vector<Pixel>(size_t(w) * h)};
  auto xy = [&](Point loc) {
    auto v = projection * glm::vec4(V(loc, 7) - mapEye, 1);
    return Point((v.x / v.w + 1.) * .5 * width, (v.y / v.w + 1.) * .5 * height);
  };
  auto plot = [&](int x, int y, Pixel col) {
    if (x >= 0 && x < w && y >= 0 && y < h)
      p.pixels[size_t(y) * w + x] = col;
  };
  auto rectangle = [&](int x, int y, int dx, int dy, Pixel col) {
    for (int j = y * h / height; j < (y + dy) * h / height; j++)
      for (int i = x * w / width; i < (x + dx) * w / width; i++)
        plot(i, j, col);
  };
  auto stroke = [&](Point a, Point b, int r, Pixel col) {
    int steps = int(ceil(distance(a, b))) + 1;
    for (int i = 0; i <= steps; i++) {
      auto k = glm::mix(a, b, double(i) / steps);
      rectangle(int(k.x) - r, int(k.y) - r, r * 2 + 1, r * 2 + 1, col);
    }
  };
  static city::home::hud::Font font;
  auto label = [&](Point at, std::string_view text, Pixel color, int size) {
    int x = int(at.x * w / width);
    for (char ch : text) {
      auto &glyph = font.get(ch, size * h / height);
      for (int j = 0; j < glyph.height; j++)
        for (int i = 0; i < glyph.width; i++) {
          auto coverage = glyph.coverage[j * glyph.width + i];
          if (coverage)
            plot(x + glyph.left + i, int(at.y * h / height) - glyph.top + j,
                 (color & 0xffffffu) | (Pixel(coverage) << 24));
        }
      x += glyph.advance;
    }
  };
  constexpr Pixel paper = 0xfff9faf5, ink = 0xff302114, accent = 0xffd9e554;
  constexpr Pixel codes[]{0xffca84ff, 0xffffad44, 0xff35cbff,
                          0xff9df216, 0xff5575ff, 0xfff1ebe0};
  rectangle(22, 22, 335, 202, 0xef302114);
  rectangle(22, 22, 335, 4, accent);
  label({38, 58}, "INDUSTRIAL CITY", paper, 24);
  label({38, 84}, std::format("9.6 x 9.6 KM   /   {} SITES", n.blocks.size()),
        accent, 14);
  for (unsigned l = 0; l < 6; ++l) {
    int x = 39 + int(l % 2) * 154, y = 119 + int(l / 2) * 33;
    rectangle(x, y - 7, 18, 5, codes[l]);
    label({x + 25., double(y)},
          std::array{"B1  FACTORY", "B2  CENTRAL", "B3  RING", "M1  METRO",
                     "F1  ORE", "HSR RESERVE"}[l],
          paper, 15);
  }
  constexpr double trackOffset[]{0., 10., -19., -2., 20., 0.};
  for (auto k : {HighSpeed, B3, B2, Metro, B1, Freight}) {
    auto &l = n.line(k);
    auto offset = Point(0, trackOffset[unsigned(k)]);
    for (unsigned i = 0; i < l.edges.size(); i++) {
      auto prev = xy(l.stops[i].platform) + offset;
      if (k == B1) {
        for (auto p1 : n.factoryRoad[i]) {
          auto q = xy(p1) + offset;
          stroke(prev, q, 2, codes[0]);
          prev = q;
        }
        continue;
      }
      for (int j = 1; j <= 90; j++) {
        double t = j / 90.;
        auto a = l.stops[i].platform,
             b = l.stops[(i + 1) % l.stops.size()].platform;
        Point pos = glm::mix(a, b, t);
        if (k == B2 || k == B3 || k == Metro)
          pos = Point(n.vehicle(k, Trip{i, 0, t, 0, 0, 0}).origin);
        if (k == Freight)
          pos = Point(freightPose(pos.x).origin);
        Point next = xy(pos) + offset;
        if (k != HighSpeed || j % 3) {
          stroke(prev, next, k == HighSpeed ? 1 : 2, codes[unsigned(k)]);
        }
        prev = next;
      }
    }
    for (auto &stop : l.stops) {
      auto q = xy(stop.platform) + offset;
      rectangle(int(q.x) - 5, int(q.y) - 5, 11, 11, ink);
      rectangle(int(q.x) - 3, int(q.y) - 3, 7, 7, paper);
    }
  }
  for (int j = 0; j < 3; j++) {
    int u = 710 + j * 171;
    rectangle(u, 661, 168, 36, 0xf5302114);
    rectangle(u + 12, 673, 12, 12,
              std::array<Pixel, 3>{0xff87caf0, 0xffbdb84a, 0xff967295}[j]);
    label({u + 33., 684.}, std::array{"HOUSING", "COMMERCE", "INDUSTRY"}[j],
          paper, 16);
  }
  auto callout = [&](Service line, unsigned stop, int x, int y,
                     std::string_view name) {
    Point a = xy(n.line(line).stops[stop].platform) +
              Point(0, trackOffset[unsigned(line)]);
    Point b{x + 8., y + 15.};
    stroke(a, b, 1, ink);
    stroke(a, b, 0, paper);
    rectangle(int(a.x) - 3, int(a.y) - 3, 7, 7, paper);
    rectangle(x, y, 13 + int(name.size()) * 10, 29, ink);
    label({x + 7., y + 20.}, name, paper, 16);
  };
  callout(B1, 0, 42, 482, "B1  RESIDENCE");
  callout(Freight, 0, 249, 659, "F1  IRON MINE");
  callout(Metro, 0, 198, 381, "M1  WORKS");
  callout(Metro, 1, 471, 553, "CENTRAL  B2 / M1");
  callout(Metro, 2, 623, 247, "HSR  INTERCITY NOT YET OPEN (M6)");
  out->patches.push_back(std::move(p));
  return out;
}
} // namespace omg::industrial
