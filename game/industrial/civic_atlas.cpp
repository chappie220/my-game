#include "game/industrial/civic_models.hpp"
#include "game/runtime/home_hud_font.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <tuple>

namespace omg::industrial {
namespace {
using Ink = std::uint32_t;
// Straight-alpha ABGR as stored in Overlay.
constexpr Ink color(Ink rgb) {
  return 0xff000000u | (rgb >> 16) | (rgb & 0xff00) | ((rgb & 255) << 16);
}
constexpr Ink ink = color(0x08151f), paper = color(0xeef7f8),
              dim = color(0xa4beca), rule = color(0x294452),
              rail = color(0xffbd6c), sea = color(0x45ebcc),
              air = color(0x9ecbff);
Ink tint(Ink a, Ink b, double f) {
  auto channel = [&](int s) {
    double c = (a >> s) & 255, d = (b >> s) & 255;
    return Ink(c + (d - c) * f + .5) << s;
  };
  return channel(0) | channel(8) | channel(16) | channel(24);
}

enum Align { Left, Center, Right };
// A 1280 x 720 design grid, rasterised at the output resolution. Limit the
// chart to the renderer's pixel budget on very large presentation surfaces.
struct Sheet {
  double sx, sy;
  Overlay::Patch patch;
  Sheet(int w, int h, int panel = 1280, int height = 720) {
    double budget =
        std::min(1., std::sqrt(double(Overlay::maxPixels) / (w * double(h))));
    unsigned widthPx = unsigned(w * budget), heightPx = unsigned(h * budget);
    sx = widthPx / 1280.;
    sy = heightPx / 720.;
    patch = {unsigned((w - widthPx) / 2),
             unsigned((h - heightPx) / 2),
             (unsigned(panel) * widthPx + 1279) / 1280,
             (unsigned(height) * heightPx + 719) / 720,
             {}};
    patch.pixels.resize(std::size_t(patch.width) * patch.height);
  }
  Ink &at(int x, int y) {
    return patch.pixels[std::size_t(y) * patch.width + x];
  }
  void dot(int x, int y, Ink c, double a = 1.) {
    if (unsigned(x) < patch.width && unsigned(y) < patch.height)
      at(x, y) = a == 1. ? c : tint(at(x, y), c, a);
  }
  void rect(double x, double y, double w, double h, Ink c) {
    int left = std::max(0, int(std::round(x * sx))),
        right = std::min(int(patch.width), int(std::round((x + w) * sx)));
    int top = std::max(0, int(std::round(y * sy))),
        bottom = std::min(int(patch.height), int(std::round((y + h) * sy)));
    for (int j = top; j < bottom; ++j)
      for (int i = left; i < right; ++i)
        at(i, j) = c;
  }
  void disc(Point p, double radius, Ink c) {
    double x = p.x * sx, y = p.y * sy, r = radius * std::min(sx, sy);
    for (int j = int(y - r - 1); j <= y + r + 1; j++)
      for (int i = int(x - r - 1); i <= x + r + 1; i++) {
        double d = r + .5 - std::sqrt((i - x) * (i - x) + (j - y) * (j - y));
        if (d > 0.)
          dot(i, j, c, std::min(d, 1.));
      }
  }
  void line(Point a, Point b, double thickness, Ink c) {
    int steps = 1 + int(distance(a, b) * std::max(sx, sy) * 1.45);
    for (int i = 0; i <= steps; i++)
      disc(glm::mix(a, b, double(i) / steps), thickness * .5, c);
  }
  void text(double x, double y, std::string_view title, Ink c, int size,
            int maxWidth, Align align = Left, double tracking = 0.,
            bool halo = false) {
    static thread_local city::home::hud::Font font;
    font.begin();
    int px = std::max(1, int(std::round(size * std::min(sx, sy))));
    double width = 0.;
    for (char ch : title)
      width += font.get(ch, px).advance + tracking * sx;
    double fit = std::min(1., maxWidth * sx / width);
    for (int pass = halo ? 0 : 1; pass < 2; ++pass) {
      double pen = x * sx - (align == Right    ? width
                             : align == Center ? width * .5
                                               : 0.) *
                                fit;
      for (char ch : title) {
        auto &g = font.get(ch, px);
        int x0 = int(std::round(pen + g.left * fit)),
            y0 = int(std::round(y * sy)) - g.top;
        for (int j = 0; j < g.height; ++j)
          for (int i = 0; i < g.width; ++i) {
            unsigned coverage = g.coverage[j * g.width + i];
            if (!coverage)
              continue;
            int u = x0 + int(i * fit), v = y0 + j;
            if (pass == 0) {
              dot(u - 1, v, ink, coverage / 300.);
              dot(u + 1, v, ink, coverage / 300.);
              dot(u, v - 1, ink, coverage / 300.);
              dot(u, v + 1, ink, coverage / 300.);
            } else
              dot(u, v, c, coverage / 255.);
          }
        pen += (g.advance + tracking * sx) * fit;
      }
    }
  }
  std::shared_ptr<Overlay> finish() {
    auto result = std::make_shared<Overlay>();
    result->patches.push_back(std::move(patch));
    return result;
  }
};

constexpr Point works{147., 232.}, port{459., 232.}, alpine{1102., 232.};
constexpr int top = 72, bottom = 388;

// Relief is sampled in the flight's great-circle frame. Preserve the true
// Harbor / Alpine separation. The short rail leg is expanded schematically.
void relief(Sheet &s, const transport::AirRoute &route) {
  constexpr int step = 4, nx = 1280 / step + 2, ny = (bottom - top) / step + 2;
  std::vector<double> field(nx * ny);
  double metres = route.length / (alpine.x - port.x);
  for (int j = 0; j < ny; ++j)
    for (int i = 0; i < nx; ++i) {
      auto sample = planet::sample(
          route.world, route.up((i * step - port.x) * metres,
                                (port.y - top - j * step) * metres));
      // Water colour carries the generator's shelf-depth ramp. The inverse
      // contrast below is for hatching only, never a navigational depth.
      field[j * nx + i] = sample.water > .5
                              ? -40. - 2600. * (.25 - sample.color.g)
                              : sample.height;
    }
  for (int y = int(std::ceil(top * s.sy)); y < bottom * s.sy; ++y) {
    double v = (y / s.sy - top) / step;
    int j = int(v);
    double b = v - j;
    for (int x = 0; x < int(s.patch.width); ++x) {
      double u = x / s.sx / step;
      int i = int(u);
      double a = u - i;
      auto p = field.data() + j * nx + i;
      double left = std::lerp(p[0], p[nx], b),
             right = std::lerp(p[1], p[nx + 1], b);
      double above = std::lerp(p[0], p[1], a),
             below = std::lerp(p[nx], p[nx + 1], a);
      double elevation = std::lerp(left, right, a);
      double slope = (right - left + below - above) / step;
      double grad = std::sqrt((right - left) * (right - left) +
                              (above - below) * (above - below)) /
                    step;
      bool land = elevation > 0;
      Ink c = land ? tint(color(0x203e45), color(0x6b8e86),
                          std::clamp(elevation / 1900. +
                                         .15 * std::tanh(slope / 22.),
                                     0., 1.))
                   : tint(color(0x0b1e32), color(0x104556),
                          std::clamp(1. + elevation / 560., 0., 1.));
      if (std::abs(elevation) < .85 * grad)
        c = tint(c, color(0x93cdc1), .78);
      else if (std::abs(std::remainder(elevation, land ? 120. : 76.)) <
               std::min(grad * .48, 8.))
        c = tint(c, land ? color(0x749892) : color(0x367685), .34);
      s.at(x, y) = c;
    }
  }
  // Fine chart graticule and marginal ticks.
  for (int x = 40; x < 1280; x += 80) {
    for (int y = top + 1; y < bottom; y += 3)
      s.dot(int(x * s.sx), int(y * s.sy), dim, .24);
    s.rect(x, top, 1, 5, dim);
    s.rect(x, bottom - 5, 1, 5, dim);
  }
  for (int y = top + 40; y < bottom; y += 80)
    for (int x = 0; x < 1280; x += 3)
      s.dot(int(x * s.sx), int(y * s.sy), dim, .24);
}

// Each arc names an actual service. Dashed air line, continuous sea lane
// and sleepered rail stay distinguishable without colour.
void lane(Sheet &s, Point a, Point b, double bend, Ink c) {
  auto along = [&](double t) {
    return glm::mix(a, b, t) + Point(0, 4. * t * (1. - t) * bend);
  };
  int count = int(distance(a, b));
  for (int layer = 0; layer < 2; layer++)
    for (int i = 0; i <= count; ++i) {
      if (c == air && i % 17 > 10)
        continue;
      auto q = along(double(i) / count);
      if (!layer)
        s.disc(q, c == rail ? 3.6 : 2.8, ink);
      else {
        s.disc(q, c == rail ? 2. : 1.38, c);
        if (c == rail && i % 7 == 0)
          s.line(q - Point(0, 3), q + Point(0, 3), 1.4, c);
      }
    }
  auto q = along(.5);
  s.disc(q, 18, ink);
  s.disc(q, 15, c);
  if (c == sea) {
    s.rect(q.x - 6, q.y - 4, 11, 4, ink);
    s.rect(q.x - 4, q.y - 8, 4, 4, ink);
    for (int j = 0; j < 5; ++j)
      s.rect(q.x - 10 + j, q.y + 1 + j, 20 - j * 2, 1, ink);
    s.line(q + Point(-7, 8), q + Point(7, 8), 1, ink);
  } else if (c == air) {
    s.line(q - Point(9, 0), q + Point(10, 0), 3, ink);
    for (int t : {-1, 1}) {
      s.line(q + Point(4, 0), q + Point(-3, 9 * t), 2.6, ink);
      s.line(q - Point(7, 0), q + Point(-10, 4 * t), 2, ink);
    }
  } else {
    s.rect(q.x - 7, q.y - 8, 14, 13, ink);
    s.rect(q.x - 5, q.y - 6, 10, 4, rail);
    for (int t : {-1, 1}) {
      s.disc(q + Point(4 * t, 2), 1, rail);
      s.line(q + Point(4 * t, 4), q + Point(7 * t, 9), 2, ink);
    }
  }
}

void cityPin(Sheet &s, Point p, industry::TradeCity city) {
  const auto &center = industry::tradeCenter(city);
  s.line({p.x, 185}, p, 1.3, dim);
  s.disc(p, 13, ink);
  s.disc(p, 10, paper);
  s.disc(p, 6, ink);
  s.disc(p, 3, sea);
  s.text(p.x, 135, center.name, paper, 23, 240, Center, .2, true);
  s.text(p.x, 163, center.profile.name, sea, 15, 234, Center, .25, true);
}

constexpr Ink residential = color(0x65949f), retail = color(0x47c6ba),
              mill = color(0xd6a16a);
void districts(Sheet &s, const Commute &c) {
  using namespace transport;
  constexpr Ink zones[]{residential,     retail, mill,
                        color(0x92b1dc), rail,   paper};
  // The three windows share an orientation within each local city frame.
  // Plot spacing exposes the actual street reserves between buildings.
  for (int k = 0; k < 3; k++) {
    int x = 32 + 414 * k;
    auto &city = industry::tradeCenter(industry::TradeCity(k));
    double extent = std::array{5600., 3200., 2800.}[k];
    double scale = 388. / extent;
    s.text(x, 517, city.name, paper, 18, 240);
    s.text(x + 388, 517, std::format("{:.1f} KM", extent / 1000.), dim, 13, 110,
           Right, 1);
    s.rect(x, 537, 388, 130, color(0x102634));
    auto block = [&](Point local, Point half, Ink shade) {
      Point p = local * Point(scale, -scale) + Point(194, 65);
      Point r = half * scale;
      double x0 = std::max(0., p.x - r.x), y0 = std::max(0., p.y - r.y);
      double x1 = std::min(388., p.x + r.x), y1 = std::min(130., p.y + r.y);
      if (x1 > x0 && y1 > y0)
        s.rect(x + x0, 537 + y0, x1 - x0, y1 - y0, shade);
    };
    if (!k) {
      Point origin{extent * .5, transport::railY};
      for (auto &b : c.network.blocks)
        block(b.center - origin, b.half, zones[unsigned(b.zone)]);
      auto &line = c.network.line(Service::Metro);
      for (unsigned i = 0; i < line.edges.size(); i++)
        for (int j = 0; j <= 400; ++j) {
          Point q =
              Point(c.network
                        .vehicle(Service::Metro, Trip{i, 0, j / 400., 0, 0, 0})
                        .origin) -
              origin;
          block(q, Point(14.), paper);
        }
    } else if (k == 1) {
      Point origin{c.harbor.terminal, platformY};
      for (auto &b : c.harbor.lots)
        block(b.center - origin + Point(720., 0.), b.half,
              zones[unsigned(b.zone)]);
      block({-430., 0.}, {1160., 8.}, rail);
      block({720., 0.}, {75., 27.}, paper);
      block({Seaway::shore + 720., 0.}, {5., 610.}, sea);
      block(employment::Waterfront::origin + Point(720., 0.), {31., 21.}, mill);
    } else {
      for (auto p : c.air.skyline)
        block({p.x, p.y + 675.}, {25., 22.},
              p.z > 120  ? air
              : p.z > 60 ? retail
                         : residential);
    }
    s.rect(x, 666, 388, 1, rule);
    s.rect(x, 647, 388, 19, 0xee1f1508);
    for (int i = 0; i < 3; i++) {
      auto label = k == 2 ? std::array{"LOW RISE", "MID RISE", "HIGH RISE"}[i]
                          : std::array{"HOUSING", "COMMERCE", "INDUSTRY"}[i];
      s.rect(x + 10 + i * 127, 653, 8, 7, i == 2 && k == 2 ? air : zones[i]);
      s.text(x + 25 + i * 127, 656, label, paper, 11, 95, Left, .8);
    }
    s.text(x, 692,
           std::array{"METRO CORRIDOR", "PORT DISTRICT", "AIRPORT SKYLINE"}[k],
           dim, 13, 210, Left, 1.2);
    int km = k ? 500 : 1000;
    s.text(x + 383 - km * scale, 692, std::format("{} M", km), dim, 12, 72,
           Right);
    s.rect(x + 388 - km * scale, 691, km * scale, 2, paper);
    for (int i = 0; i <= 2; i++)
      s.rect(x + 387 - km * scale * i * .5, 687, 1, 6, paper);
  }
}

void geography(Sheet &s, const Commute &c) {
  std::fill(s.patch.pixels.begin(), s.patch.pixels.end(), ink);
  relief(s, c.air);
  lane(s, works, port, 9., rail);
  lane(s, port, alpine, -83., air);
  lane(s, port, alpine, 80., sea);
  cityPin(s, works, industry::TradeCity::Industrial);
  cityPin(s, port, industry::TradeCity::Harbor);
  cityPin(s, alpine, industry::TradeCity::Alpine);
  s.text(303, 277,
         std::format("F2 RAIL  /  {:.1f} KM", transport::runLength / 1000.),
         rail, 16, 193, Center, .6, true);
  s.text(780, 111, "A1  /  AIR FREIGHT", air, 16, 245, Center, .6, true);
  s.text(780, 351, "C1  /  SEA FREIGHT", sea, 16, 245, Center, .6, true);
  s.text(780, 228, std::format("{:.0f} KM", c.air.length / 1000.), paper, 24,
         215, Center, 1.1, true);
  s.text(780, 254, "OVERSEAS", dim, 13, 170, Center, 2.9, true);
  s.text(32, 360, "SCHEMATIC ROUTES", dim, 12, 240, Left, 1.5, true);
  s.text(1246, 360, "TAB   CLOSE", paper, 13, 151, Right, 1.2, true);
  for (int i = 0; i < 3; i++) {
    double y = 27. + i * 9;
    s.line({34., y}, {51., y}, 3., sea);
    s.line({51., y}, {62., y - 6}, 3., sea);
  }
  s.text(81, 36, "FREIGHT ATLAS", paper, 28, 335, Left, 1.8);
  s.text(1246, 37,
         std::format("{} SECTORS    /    {} PRODUCTS    /    {} CONTRACTS",
                     unsigned(industry::Sector::Count),
                     industry::sectorRecipes().size(),
                     industry::tradeLanes().size()),
         dim, 15, 650, Right, 1);
  s.rect(0, bottom, 1280, 99, color(0x102330));
  s.rect(0, 486, 1280, 1, rule);
  districts(s, c);
}

void flow(Sheet &s, int x, std::string_view name, Ink shade,
          const industry::TradeStatus::Flow &f) {
  s.rect(x, 409, 3, 57, shade);
  s.text(x + 15, 417, name, shade, 13, 124, Left, .3);
  s.text(x + 15, 450, std::format("{} T", f.delivered), paper, 23, 124);
  s.text(x + 151, 417, "IN TRANSIT", dim, 13, 116);
  s.text(x + 151, 450, std::format("{} T", f.inTransit), paper, 19, 116);
  s.text(x + 281, 417, "NEXT ETA", dim, 13, 104);
  std::string eta = f.eta ? std::format("{:02}:{:02}:{:02}", f.eta / 3600,
                                        f.eta / 60 % 60, f.eta % 60)
                          : (f.inTransit ? "DOCKED" : "--");
  s.text(x + 281, 450, eta, paper, 17, 106);
}
} // namespace

std::shared_ptr<Overlay> atlas(const Commute &c, int w, int h) {
  // Single bounded chart cache per rendering thread. Traffic records are
  // composited separately because they can change on every economic step.
  auto status = c.state().civilization.status();
  auto key = [](const industry::TradeStatus::Flow &f) {
    return std::tuple{f.delivered, f.inTransit, f.eta};
  };
  std::array traffic{key(status.rail), key(status.sea), key(status.air)};
  struct Base {
    std::uint64_t layout, seed;
    V source, heading;
    int w, h;
    Sheet map;
    decltype(traffic) readings;
    std::shared_ptr<Overlay> composed;
  };
  static thread_local std::optional<Base> cache;
  if (!cache || cache->layout != c.state().layout ||
      cache->seed != c.air.world.seed || cache->source != c.air.source ||
      cache->heading != c.air.forward || cache->w != w || cache->h != h) {
    Base fresh{c.state().layout,
               c.air.world.seed,
               c.air.source,
               c.air.forward,
               w,
               h,
               Sheet(w, h),
               {},
               {}};
    geography(fresh.map, c);
    cache = std::move(fresh);
  }
  if (cache->composed && cache->readings == traffic)
    return cache->composed;
  auto s = cache->map;
  flow(s, 32, "F2 DELIVERED", rail, status.rail);
  flow(s, 446, "C1 DELIVERED", sea, status.sea);
  flow(s, 860, "A1 DELIVERED", air, status.air);
  cache->composed = s.finish();
  cache->readings = traffic;
  return cache->composed;
}

std::shared_ptr<Overlay> careers(const Commute &c, int w, int h) {
  const auto &jobs = c.state().line.jobs;
  constexpr std::array<std::string_view, employment::catalog.size()> titles{
      "Robot operator",
      "Bus driver",
      "Automotive assembler",
      "Miner",
      "Lab researcher",
      "Power plant technician",
      "Mechanical technician",
      "Metro driver",
      "High-speed rail driver",
      "Airline pilot",
      "Automation engineer",
      "Forklift operator",
      "Truck driver",
      "Construction worker",
      "Courier"};
  if (c.inWaterfront() && jobs.task.owner == employment::Occupation::Courier &&
      jobs.task.stage == employment::Stage::Settled) {
    Sheet proof(w, h);
    const auto &delivery = jobs.ledger.entries().at(jobs.key());
    proof.rect(906, 491, 344, 198, 0xf61e140b);
    proof.rect(906, 491, 344, 4, sea);
    proof.text(928, 520, "DELIVERY RECEIPT", paper, 18, 214, Left, .9);
    proof.text(1229, 520, std::format("N{:04}", jobs.task.instance), dim, 15,
               75, Right);
    proof.rect(928, 539, 300, 1, rule);
    proof.text(928, 562, "FROM   General Hospital", dim, 15, 274);
    proof.text(928, 588, "TO     Robotics Training Hall", paper, 15, 286);
    proof.text(928, 626, "SIGNED", sea, 16, 111, Left, 1.4);
    proof.text(
        1229, 626,
        std::format("+{}.{:02}", delivery.credit / 100, delivery.credit % 100),
        sea, 23, 146, Right);
    for (unsigned k = 0; k < 78; k++) {
      unsigned q = unsigned(jobs.task.instance) * 7919 + k * 1417;
      proof.rect(928 + k * 2, 651, 1 + (q % 3 == 0), 17, dim);
    }
    proof.text(1229, 661, "ENTER   CLOSE", dim, 12, 134, Right);
    return proof.finish();
  }
  Sheet s(w, h, 382, 627);
  s.rect(22, 24, 360, 603, 0xf31e140b);
  s.rect(22, 24, 360, 3, sea);
  s.text(44, 54, "CAREER LEDGER", paper, 19, 239, Left, 1.1);
  auto count = std::ranges::count_if(
      jobs.careers, [](const auto &job) { return job.qualified; });
  s.text(360, 54, std::format("{} / {} PAID", count, titles.size()), sea, 14,
         120, Right);
  auto wallet = jobs.ledger.wallet();
  s.text(44, 96, std::format("{}.{:02}", wallet / 100, wallet % 100), sea, 32,
         210);
  s.text(360, 98, "CREDITS", dim, 13, 103, Right, 1.);
  s.rect(44, 124, 316, 1, rule);
  s.text(44, 145, "OCCUPATION", dim, 13, 172, Left, 1.);
  s.text(294, 145, "JOBS", dim, 13, 56, Right);
  s.text(360, 145, "XP", dim, 13, 48, Right);
  for (unsigned i = 0; i < titles.size(); ++i) {
    auto &job = jobs.careers[i];
    int y = 175 + 26 * i;
    Ink label = dim;
    if (job.qualified) {
      s.rect(33, y - 12, 338, 24, color(0x12383c));
      s.rect(33, y - 12, 3, 24, sea);
      label = paper;
    }
    s.text(44, y, titles[i], label, 15, 202);
    s.text(294, y, std::format("{}", job.qualified), job.qualified ? sea : dim,
           15, 45, Right);
    s.text(360, y, std::format("{}", job.xp), label, 15, 57, Right);
  }
  s.rect(44, 564, 316, 1, rule);
  s.text(44, 595, std::format("{} RECEIPTS", jobs.ledger.entries().size()), sea,
         14, 150, Left, .7);
  s.text(360, 595, "ENTER   CLOSE", dim, 13, 144, Right);
  return s.finish();
}
} // namespace omg::industrial
