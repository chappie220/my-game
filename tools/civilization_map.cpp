#include "engine/planet/coordinates.hpp"
#include "engine/settlement/global.hpp"
#include "tools/civilization.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <ostream>

namespace omg::city {
namespace {
constexpr int width = 1440;
constexpr int height = width / 2;
constexpr double scale = height / std::numbers::pi;
constexpr std::array farmland{"#374b52", "#42685f", "#508d6c", "#77b873",
                              "#b7d880"};
constexpr std::array tiers{"Village",     "Town",       "Small city",
                           "Medium city", "Large city", "Megacity"};
constexpr std::array roads{"Highway", "Arterial", "Collector", "Local"};
constexpr std::array radii{1.8, 2.4, 3.2, 4.3, 6., 8.2};

// Unwrap around the cell center. All supported levels have even face
// dimensions, so the antimeridian coincides with cell boundaries.
Point project(glm::dvec3 up, double reference) {
  auto a = planet::angles(up);
  return {width / 2 +
              scale * (reference +
                       std::remainder(a.y - reference, 2 * std::numbers::pi)),
          height / 2 - scale * a.x};
}
std::string polygon(const RegionProfile &r, unsigned stride) {
  std::string d = "M";
  auto side = [&](unsigned x, unsigned y, unsigned u, unsigned v) {
    auto direction = planet::direction(r.tile, x, y);
    auto p = project(direction, r.features.longitude);
    // At a pole give each incoming edge its own limiting longitude.
    if (direction.x == 0 && direction.z == 0)
      p.x = project(planet::direction(r.tile, u, v), r.features.longitude).x;
    d += std::format("{:.1f},{:.1f} ", p.x, p.y);
  };
  constexpr unsigned n = planet::cells;
  for (unsigned k = 0; k <= n; k += stride)
    side(k, 0, n / 2, 0);
  for (unsigned k = 0; k <= n; k += stride)
    side(n, k, n, n / 2);
  for (unsigned k = 0; k <= n; k += stride)
    side(n - k, n, n / 2, n);
  for (unsigned k = 0; k <= n; k += stride)
    side(0, n - k, 0, n / 2);
  return d + "Z";
}
void corridor(std::ostream &out, const Corridor &e, const GlobalPlan &plan,
              unsigned stride, double zoom) {
  const auto &a = plan.regions.at(e.a), &b = plan.regions.at(e.b);
  std::string path = "M";
  Point end{};
  for (unsigned k = 0; k <= planet::cells; k += stride) {
    end = project(glm::mix(a.up, b.up, double(k) / planet::cells),
                  a.features.longitude);
    path += std::format("{:.1f},{:.1f} ", end.x, end.y);
  }
  auto draw = [&](int shift) {
    out << std::format(
        R"svg(<path d="{}" stroke="{}" stroke-width="{}" transform="translate({} 0)"><title>{} · {:.1f} km{} · ID {}</title></path>
)svg",
        path, e.road <= Road::Arterial ? "#ffad57" : "#f7dfad",
        std::array{2.8, 2., 1.3, .9}.at(unsigned(e.road)) * std::max(.4, zoom),
        shift, roads.at(unsigned(e.road)), e.meters / 1000,
        e.bridge ? " · bridge candidate" : "", e.id);
  };
  draw(0);
  if (end.x < 0)
    draw(width);
  if (end.x > width)
    draw(-width);
}
std::string marker(Point p, unsigned tier, double zoom,
                   std::string_view title) {
  return std::format(
      R"svg(<circle cx="{:.1f}" cy="{:.1f}" r="{:.2f}" fill="{}" stroke="#1b2732" stroke-width="{:.2f}"><title>{}</title></circle>
)svg",
      p.x, p.y, radii.at(tier) * zoom, tier >= 4 ? "#ff8957" : "#fff1ce", zoom,
      title);
}
} // namespace

void writeMap(std::ostream &out, const GlobalPlan &plan) {
  unsigned level = plan.config.level;
  if (level < 1 || level > 6 || plan.regions.size() != (6u << (2 * level)) ||
      plan.land.size() != plan.regions.size())
    throw std::invalid_argument("incomplete global settlement map");
  unsigned stride = std::min(16u, 1u << (level - 1));
  double zoom = std::min(1.35, std::ldexp(1., 4 - int(level)));
  out << R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="1560" height="986" viewBox="0 0 1560 986">
<title>OMG · Global settlement atlas</title>
<style>
text{font-family:system-ui,sans-serif;fill:#dbe9ed;font-size:15px}
.label{font-size:13px;letter-spacing:1.8px;fill:#93b9bf}
.stat{font-size:24px;font-weight:600}
path.region:hover{fill:#f9dfa1}
circle:hover{stroke:#ff673e;stroke-width:3px}
</style>
<rect width="1560" height="986" fill="#111e29"/>
<text class="label" x="60" y="37">OH MY GAME   /   PHASE 6</text>
<text x="59" y="78" style="font-weight:650;font-size:34px">Settlement atlas</text>
)svg";
  auto stat = [&](int x, std::string_view name, Id value) {
    out << std::format(
        R"svg(<text class="label" x="{}" y="40">{}</text><text class="stat" x="{}" y="77">{}</text>
)svg",
        x, name, x, value);
  };
  stat(590, "WORLD SEED", plan.config.world.seed);
  stat(940, "RESIDENTS", plan.config.population - plan.unallocated);
  stat(1170, "CENTERS", plan.centers.size());
  stat(1360, "CORRIDORS", plan.transport.corridors.size());
  out << R"svg(<g transform="translate(60 113)">
<clipPath id="frame"><rect width="1440" height="720"/></clipPath>
<g clip-path="url(#frame)">
<g stroke="#152e3f" stroke-width=".45">
)svg";
  for (unsigned i = 0; i < plan.regions.size(); ++i) {
    auto &r = plan.regions[i];
    double share = plan.land[i].farmland / r.features.area;
    auto color = r.features.cover == Cover::Ocean ? "#19374a"
                 : r.features.cover == Cover::Ice ? "#a9c3cc"
                 : !r.excluded.empty()
                     ? "#615c61"
                     : farmland[(share > 0) + (share >= .1) + (share >= .25) +
                                (share >= .4)];
    out << std::format(
        R"svg(<path class="region" fill="{}" d="{}"><title>Region {} · {} · {:.1f}% farmland · capacity {} · suitability {:.2f}</title></path>
)svg",
        color, polygon(r, stride), r.id, r.tile.key(), share * 100, r.capacity,
        r.suitability);
  }
  out << R"svg(</g>
<g stroke="white" opacity=".19" stroke-width=".8" pointer-events="none">
)svg";
  for (int x = 120; x < width; x += 120)
    out << std::format("<path d=\"M{} 0v720\"/>", x);
  for (int y = 120; y < height; y += 120)
    out << std::format("<path d=\"M0 {}h1440\"/>", y);
  out << "</g><g fill=\"none\">\n";
  for (auto &e : plan.transport.corridors)
    corridor(out, e, plan, stride, zoom);
  out << "</g>\n";
  for (auto &c : plan.centers) {
    auto &r = plan.regions.at(c.region);
    auto t = unsigned(c.tier);
    out << marker(project(r.up, r.features.longitude), t, zoom,
                  std::format("{} · {} residents · --center {}", tiers.at(t),
                              c.population, c.id));
  }
  out << "</g>\n";
  for (int i = -2; i <= 2; ++i)
    out << std::format(
        R"svg(<text x="-10" y="{}" text-anchor="end">{}°{}</text>)svg",
        365 - i * 120, std::abs(i) * 30,
        i > 0   ? "N"
        : i < 0 ? "S"
                : "");
  for (int i = -2; i <= 2; ++i)
    out << std::format(
        R"svg(<text x="{}" y="-9" text-anchor="middle">{}°{}</text>)svg",
        720 + i * 240, std::abs(i) * 60,
        i > 0   ? "E"
        : i < 0 ? "W"
                : "");
  out << R"svg(</g>
<text class="label" x="60" y="871">FARMLAND SHARE</text>
<text class="label" x="580" y="871">SETTLEMENT SIZE</text>
<text class="label" x="1210" y="871">CORRIDOR HIERARCHY</text>
)svg";
  constexpr std::array keys{"0%", "&lt;10%", "10–25%", "25–40%", "≥40%"};
  for (unsigned i = 0; i < keys.size(); ++i)
    out << std::format(
        R"svg(<rect x="{}" y="893" width="18" height="15" fill="{}"/><text x="{}" y="907">{}</text>)svg",
        60 + i * 100, farmland[i], 85 + i * 100, keys[i]);
  constexpr std::array keysX{588, 668, 745, 846, 967, 1072};
  for (unsigned i = 0; i < tiers.size(); ++i) {
    out << marker({double(keysX[i]), 901.}, i, zoom, tiers[i])
        << std::format(R"svg(<text x="{}" y="907">{}</text>)svg", keysX[i] + 15,
                       tiers[i]);
  }
  out << R"svg(<path d="M1210 901h32" stroke="#ffad57" stroke-width="3"/>
<text x="1250" y="907">Major</text>
<path d="M1340 901h32" stroke="#f7dfad" stroke-width="2"/>
<text x="1380" y="907">Minor</text>
<path d="M60 929h1440" stroke="#38505b"/>
)svg";
  out << std::format(
      R"svg(<text x="60" y="960">Equirectangular  ·  L{}  ·  {} regions    /    Ocean in blue  ·  Ice in pale blue  ·  Excluded land in grey</text>
<text x="1500" y="960" text-anchor="end">Hover over a center for its runtime ID</text>
</svg>
)svg",
      level, plan.regions.size());
  if (!out)
    throw std::runtime_error("failed to write global settlement map");
}
} // namespace omg::city
