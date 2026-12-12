#include "tools/study_maps.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/scenarios.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <map>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace omg::city {
namespace {
using S = std::string_view;
using D = glm::dvec3;
enum LayerMap {
  Usage,
  Profile,
  Settlements,
  Roads,
  Agriculture,
  Industry,
  Green,
  Density
};
constexpr std::array names{"land",        "profile",  "settlements", "roads",
                           "agriculture", "industry", "green",       "density"};
constexpr std::array titles{"土地用途", "区域画像", "聚落分布", "道路等级",
                            "农业分布", "工业分布", "公共绿地", "建筑密度"};
constexpr std::array uses{
    "城市住宅", "郊区住宅", "乡村住宅", "商业",     "工业", "公共服务",
    "公共绿地", "农业",     "交通",     "生态保留", "森林", "湿地",
    "草原",     "荒漠",     "冰川",     "水域",     "岩地"};
constexpr std::array land{"#86bfc9", "#9abeaf", "#d1bb81", "#ff9568", "#ce8ef0",
                          "#7c9efa", "#51cd84", "#dbbc54", "#a8aeae", "#518964",
                          "#377856", "#4b9297", "#809963", "#b5906f", "#bad7df",
                          "#39728e", "#a29383"};
constexpr std::array crops{"小麦", "水稻", "玉米", "大麦", "甘蔗", "果树",
                           "蔬菜", "茶树", "牧草", "林木", "休耕"};
constexpr std::array crop{"#e8c972", "#78ddde", "#ff995c", "#d7b781",
                          "#add333", "#f06d73", "#62da86", "#25967a",
                          "#c0c770", "#42875a", "#977f70"};
constexpr std::array roads{"快速干线", "主干道", "次干道",
                           "街巷",     "服务路", "步行道"};
constexpr std::array road{"#ff9162", "#ffbd65", "#f6e1b4",
                          "#aec0d7", "#bb9cdd", "#78d7c8"};
constexpr std::array ramp{"#364d5c", "#31696b", "#348688",
                          "#56b49c", "#bad579", "#f3cd70"};
constexpr S white = "#eef4ec", muted = "#a5babb", ink = "#0e2130",
            accent = "#92e2c6";
constexpr Point center{364, 436};
unsigned bin(double value) { return unsigned(std::clamp(value * 6., 0., 5.)); }
unsigned dominant(const auto &v) {
  return std::ranges::max_element(v) - v.begin();
}
std::string xy(Point q) { return std::format("{:.1f},{:.1f}", q.x, q.y); }
std::string line(const auto &points, auto project) {
  std::string s;
  for (auto p : points) {
    s += s.empty() ? 'M' : 'L';
    s += xy(project(p));
  }
  return s;
}
std::string xml(S input) {
  std::string result;
  for (char c : input) {
    if (c == '&')
      result += "&amp;";
    else if (c == '<')
      result += "&lt;";
    else if (c == '>')
      result += "&gt;";
    else if (c == '\'')
      result += "&apos;";
    else if (c == '"')
      result += "&quot;";
    else
      result.push_back(c);
  }
  return result;
}
struct Sheet {
  std::ostream &o;
  bool world;
  unsigned row{}, swatch{};
  void text(int x, int y, S str, int size = 16, S color = white,
            S align = "start", int weight = 450) {
    o << std::format("<text x='{}' y='{}' font-size='{}' text-anchor='{}' "
                     "fill='{}' font-weight='{}'>{}</text>\n",
                     x, y, size, align, color, weight, xml(str));
  }
  void label(S key, S value) {
    int x = world ? 32 + int(row % 3) * 329 : 728;
    int y = world ? 624 + int(row / 3) * 34 : 135 + int(row) * 36;
    text(x, y, key, 15, muted);
    text(x + (world ? 290 : 264), y, value, 17, white, "end", 600);
    ++row;
  }
  void legend(S color, S value) {
    int x = world ? 32 + int(swatch % 6) * 162 : 728 + int(swatch % 2) * 137;
    int y = world ? 707 + int(swatch / 6) * 29 : 456 + int(swatch / 2) * 32;
    o << std::format(
        "<rect x='{}' y='{}' width='13' height='13' rx='3' fill='{}'/>", x,
        y - 12, color);
    text(x + 21, y, value, 14);
    ++swatch;
  }
  void path(S d, S fill, S stroke, double width, S note = {}, Id id = 0) {
    if (d.empty())
      return;
    o << std::format("<path d='{}' fill='{}' stroke='{}' stroke-width='{:.2f}'",
                     d, fill, stroke, width);
    if (id)
      o << " data-id='" << id << "'";
    if (note.empty())
      o << "/>\n";
    else
      o << "><title>" << xml(note) << "</title></path>\n";
  }
  void dot(Point q, double r, S fill, S note = {}) {
    o << std::format(
        "<circle cx='{:.1f}' cy='{:.1f}' r='{:.1f}' fill='{}' stroke='#0d2534' "
        "stroke-width='.8'><title>{}</title></circle>\n",
        q.x, q.y, r, fill, xml(note));
  }
  void bar(double scale, double meters, S units) {
    auto x = int(std::round(meters * scale));
    o << std::format("<rect x='40' y='710' width='{}' height='45' rx='5' "
                     "fill='#0e2130' fill-opacity='.8'/>",
                     std::max(80, x + 22));
    o << std::format("<path d='M51 737v7h{}v-7' fill='none' stroke='white' "
                     "stroke-width='2'/>",
                     x);
    text(51, 729, std::format("{:.0f} {}", meters, units), 14);
  }
};

// Sample a bounded subset of the common 2 m grid. Interpolate isolines
// within triangles on the same diagonal as the local terrain mesh.
struct Relief {
  std::string contours, water;
  double lo{1e12}, hi{-1e12}, step{};
  explicit Relief(const Grid &g) {
    constexpr int n = 44;
    std::array<Ground, (n + 1) * (n + 1)> cells;
    auto pos = [](int k) {
      return Point(k % (n + 1), k / (n + 1)) * (664. / n) - 332.;
    };
    for (unsigned k = 0; k < cells.size(); ++k) {
      Point q = pos(k) * Point(1, -1) * (g.extent() / 332.);
      auto &a = cells[k] =
          g(glm::clamp(q, Point(-g.extent()), Point(g.extent())));
      lo = std::min(lo, a.height);
      hi = std::max(hi, a.height);
    }
    step = std::max(.25, std::ceil((hi - lo) / 4.) * .25);
    for (int y = 0; y < n; ++y)
      for (int x = 0; x < n; ++x) {
        int k = y * (n + 1) + x;
        auto &c = cells[k];
        if (c.river >= .5 || c.water >= .5)
          water += "M" + xy(pos(k) + center) + "h15.2v15.2h-15.2Z";
        auto triangle = [&](std::array<int, 3> v) {
          double first = std::min(
              {cells[v[0]].height, cells[v[1]].height, cells[v[2]].height});
          double last = std::max(
              {cells[v[0]].height, cells[v[1]].height, cells[v[2]].height});
          for (double z = std::ceil(first / step) * step; z < last; z += step) {
            bool start = true;
            int a = v.back();
            for (int b : v) {
              double za = cells[a].height, zb = cells[b].height;
              if ((za <= z) != (zb <= z)) {
                contours += start ? 'M' : 'L';
                start = false;
                contours +=
                    xy(center + glm::mix(pos(a), pos(b), (z - za) / (zb - za)));
              }
              a = b;
            }
          }
        };
        triangle({k, k + 1, k + n + 1});
        triangle({k + 1, k + n + 1, k + n + 2});
      }
  }
};
void local(Sheet &a, LayerMap mode, const Config &c, const Snapshot &s,
           const Relief &relief) {
  double scale = 332. / s.grid->extent();
  auto project = [=](Point p) { return center + p * Point(1, -1) * scale; };
  a.path(relief.water, "#367694", "none", 0);
  a.path(relief.contours, "none", "#31505a", .88);
  double green = 0, industrial = 0, ha = 0;
  for (auto &z : s.zones) {
    bool show = mode == Usage || (mode == Green && z.use == Land::Green) ||
                (mode == Industry && z.use == Land::Industrial);
    bool buffer = mode == Industry && z.constraint;
    S fill = show ? land.at(unsigned(z.use)) : buffer ? "#588c76" : "#334c54";
    a.path(line(z.boundary, project) + "Z", fill, ink, .85,
           std::format("{} · {} · {:.0f} m² · {}", z.subtype, z.id, z.area,
                       z.reason),
           z.id);
    if (z.use == Land::Green)
      green += z.area;
    if (z.use == Land::Industrial)
      industrial += z.area;
  }
  for (auto &f : s.fields) {
    auto k = f.practice == Practice::Fallow ? 10u : unsigned(f.crop);
    a.path(line(f.boundary, project) + "Z",
           mode == Agriculture ? crop.at(k)
           : mode == Usage     ? land[7]
                               : "#476059",
           ink, .5,
           std::format("{} · {:.0f} m² · {}", crops.at(k), f.area, f.id), f.id);
    ha += f.area / 1e4;
  }
  if (mode == Agriculture)
    for (auto &e : s.irrigation.links) {
      auto p = s.irrigation.nodes.at(e.from).p,
           q = s.irrigation.nodes.at(e.to).p;
      a.path(line(std::array{p, q}, project), "none", "#57c4ff", 1.35,
             std::format("{:.0f} L/d", e.flow), e.id);
    }
  std::map<std::pair<int, int>, unsigned> density;
  if (mode == Density) {
    for (auto &b : s.buildings) {
      Point q =
          std::accumulate(b.footprint.begin(), b.footprint.end(), Point{}) /
          double(b.footprint.size());
      ++density[{int(std::floor(q.x / 50)), int(std::floor(q.y / 50))}];
    }
    for (auto &[cell, n] : density) {
      auto p = Point(cell.first, cell.second) * 50.;
      auto d = line(std::array{p, p + Point(50, 0), p + 50., p + Point(0, 50)},
                    project);
      a.path(d + "Z", ramp[std::min(n, 6u) - 1], ink, .65,
             std::format("{} 栋", n));
    }
  }
  for (auto &e : s.graph.edges) {
    auto i = unsigned(e.road);
    a.path(line(e.line, project), "none",
           mode == Roads ? road.at(i) : "#162a38",
           std::max(1., scale * e.width * (mode == Roads ? .59 : .68)),
           std::format("{} · {:.1f} m · {}", roads.at(i), e.width, e.id), e.id);
  }
  if (mode == Roads)
    for (auto &j : s.graph.intersections)
      a.path(line(j.exclusion, project) + "Z", "none", "#ee8e92", 1.1,
             "路口禁建边界", j.id);
  for (auto &b : s.buildings) {
    S fill = mode == Industry && b.use == Use::Factory ? "#ffe6af"
             : mode == Density                         ? "#173043"
             : mode == Usage                           ? "#304253"
                                                       : "#526976";
    a.path(line(b.footprint, project) + "Z", fill, "none", 0,
           std::format("{} 层 · {:.1f} m · {}", b.floors, b.height, b.id),
           b.id);
    if (mode == Industry && !b.serviceBay.empty() && b.use == Use::Factory)
      a.path(line(b.serviceBay, project) + "Z", "#ef9580", "none", 0, "装卸场");
  }
  const auto *route = c.region->alignment.get();
  if (route) {
    auto xyRoad = [&](const AlignmentNode &n) {
      return project(Point(n.position));
    };
    a.path(line(route->nodes, xyRoad), "none", road.at(unsigned(route->road)),
           6.5, "线路中心线", route->id);
    for (auto &x : route->structures) {
      auto section =
          std::span(route->nodes).subspan(x.first, x.last - x.first + 1);
      auto tint = x.kind == Crossing::Tunnel ? "#eca0fb" : "#70dfdf";
      a.path(line(section, xyRoad), "none", tint, 5,
             std::format("{} · {:.1f} m · {}",
                         x.kind == Crossing::Tunnel ? "隧道" : "桥梁", x.meters,
                         x.id),
             x.id);
      for (auto &n : {section.front(), section.back()})
        a.dot(xyRoad(n), 5, tint);
    }
  }
  double m = scale > 1.8 ? 50 : 100;
  a.o << "</g>";
  a.bar(scale, m, "m");
  a.label("测区宽度", std::format("{:.0f} m", s.grid->extent() * 2));
  a.label("海拔范围", std::format("{:.0f} – {:.0f} m", relief.lo, relief.hi));
  a.label("等高距", std::format("{:.2f} m", relief.step));
  if (route) {
    a.label("勘测线长", std::format("{:.1f} m", route->meters));
    a.label("最大纵坡", std::format("{:.2f}%", route->grade * 100));
    a.label("桥隧构筑物", std::to_string(route->structures.size()));
  } else {
    a.label("街区 / 建筑",
            std::format("{} / {}", s.zones.size(), s.buildings.size()));
    a.label("工业用地", std::format("{:.2f} ha", industrial / 1e4));
    a.label("公共绿地", std::format("{:.2f} ha", green / 1e4));
  }
  a.label("田块面积", std::format("{:.2f} ha", ha));
  a.label("灌溉供水", std::format("{:.0f} L/d", s.irrigation.delivered));
  if (mode == Usage) {
    for (unsigned i = 0; i < uses.size(); ++i)
      if (std::ranges::any_of(
              s.zones, [i](const auto &z) { return unsigned(z.use) == i; }) ||
          (i == 7 && !s.fields.empty()))
        a.legend(land[i], uses[i]);
    if (!relief.water.empty())
      a.legend("#367694", "水域");
    if (!s.buildings.empty())
      a.legend("#304253", "建筑");
    a.legend("#31505a", "等高线");
  }
  if (mode == Industry) {
    a.legend(land[4], "工业用地");
    a.legend("#588c76", "隔离绿带");
    a.legend("#ffe6af", "厂房");
    a.legend("#ef9580", "装卸场");
  }
  if (mode == Green) {
    a.legend(land[6], "公共绿地");
    a.legend("#526976", "建筑");
  }
  if (mode == Roads) {
    for (int i = 0; i < 6; ++i)
      a.legend(road[i], roads[i]);
    a.legend("#ee8e92", "路口禁建区");
  }
  if (mode == Agriculture) {
    for (int i = 0; i < 11; ++i)
      a.legend(crop[i], crops[i]);
    a.legend("#57c4ff", "灌排线路");
  }
  if (mode == Density)
    for (int i = 0; i < 6; ++i)
      a.legend(ramp[i], std::format("{}{} 栋", i + 1, i == 5 ? "+" : ""));
  if (route) {
    a.legend("#eca0fb", "隧道");
    a.legend("#70dfdf", "桥梁");
  }
  S detail = mode == Density       ? "每格 50 × 50 m，按建筑中心计数"
             : mode == Green       ? "公园与生态缓冲按规划边界绘制"
             : mode == Agriculture ? "显示实际田界，缺水休耕单列"
             : mode == Industry    ? "工业选址先于建筑生成"
             : mode == Roads       ? "线宽按实际路权等比缩窄"
                                   : "分区取自局部用地规划";
  a.text(728, 728, detail, 14, muted);
  a.text(728, 753,
         s.zones.empty() && s.fields.empty() && !route
             ? "自然地形 · 本测区未分配建设用地"
             : "仅标绘本测区实际存在的对象",
         14, muted);
}
void atlas(Sheet &a, LayerMap mode, const Study &s, const GlobalPlan &p,
           const Snapshot &snapshot) {
  auto &r = p.regions.at(s.region);
  auto &policy = p.policies.at(s.region);
  auto tangent = planet::Tangent::at(r.up);
  constexpr auto pi = std::numbers::pi;
  const double span = std::sqrt(r.features.area) * 2.1;
  auto project = [&](D v) {
    if (a.world) {
      auto ll = planet::angles(v);
      return Point{512. + 480. * ll.y / pi, 344. - 480. * ll.x / pi};
    }
    auto uv = tangent.local(v);
    return center +
           Point(uv) * Point(1, -1) * (332. * p.config.world.radius / span);
  };
  auto visible = [&](D v) { return a.world || glm::dot(v, r.up) > .7; };
  std::vector<Id> homes(p.regions.size());
  for (auto &q : p.places)
    homes.at(q.region) += q.homes;
  auto shade = [&](unsigned i) -> S {
    auto &z = p.regions[i];
    auto &l = p.land.at(i);
    if (z.features.cover == Cover::Ocean)
      return mode == Usage ? land[unsigned(Land::Water)] : "#142f44";
    if (mode == Roads)
      return "#325760";
    if (mode == Usage) {
      double most = -1.;
      unsigned use = 0;
      for (unsigned j = 0; j < land.size(); ++j) {
        double area = l.area(Land(j));
        if (area > most) {
          most = area;
          use = j;
        }
      }
      return land[use];
    }
    if (mode == Agriculture)
      return l.farmland ? crop[dominant(p.agriculture.at(i).scores)]
                        : "#344d57";
    double x = mode == Profile ? p.policies.at(i).demand.urban
               : mode == Density
                   ? std::log10(1. + homes[i] * 1e6 / z.features.area) / 2.
               : mode == Industry || mode == Green
                   ? std::log10(1. + l.area(mode == Industry ? Land::Industrial
                                                             : Land::Green) /
                                         1.e6) /
                         3.
                   : z.suitability;
    return ramp[bin(x)];
  };
  for (unsigned i = 0; i < p.regions.size(); ++i) {
    auto &z = p.regions[i];
    if (!visible(z.up))
      continue;
    auto poly = p.policies[i].levels.back().boundary;
    Polygon shape;
    for (unsigned j = 0; j < 4; ++j) {
      auto u = poly[j], v = poly[(j + 1) % 4];
      auto q = project(u);
      if (a.world) {
        auto x = project(z.up).x;
        q.x = x + std::remainder(q.x - x, 960.);
        // At the poles retain the two limiting longitudes independently.
        if (std::abs(u.y) == 1) {
          auto prev = project(poly[(j + 3) % 4]).x;
          shape.emplace_back(x + std::remainder(prev - x, 960.), q.y);
          q.x = x + std::remainder(project(v).x - x, 960.);
        }
      }
      shape.push_back(q);
    }
    a.path(line(shape, [](Point v) { return v; }) + "Z", shade(i),
           !a.world && i == s.region ? white : ink,
           !a.world && i == s.region ? 3.
           : a.world                 ? .32
                                     : 1.2,
           z.tile.key(), z.id);
  }
  if (mode == Settlements || mode == Roads) {
    for (auto &e : p.transport.corridors) {
      auto u = p.regions[e.a].up, v = p.regions[e.b].up;
      if (!visible(u) || !visible(v))
        continue;
      Point first = project(u), last = project(v);
      if (a.world)
        last.x = first.x + std::remainder(last.x - first.x, 960.);
      auto draw = [&](double shift) {
        auto offset = Point(shift, 0.);
        a.path("M" + xy(first + offset) + "L" + xy(last + offset), "none",
               mode == Roads ? road[unsigned(e.road)] : "#9bafaf",
               mode == Roads ? 1.55 - .28 * unsigned(e.road) : .85,
               roads[unsigned(e.road)], e.id);
      };
      draw(0);
      if (a.world && last.x < 32)
        draw(960);
      else if (a.world && last.x > 992)
        draw(-960);
    }
  }
  Id residents = 0;
  unsigned places = 0;
  for (auto &v : p.places) {
    if (a.world || v.region == s.region) {
      residents += v.residents;
      ++places;
    }
    if (mode == Settlements && visible(v.up)) {
      auto q = project(v.up);
      S col = v.type <= SettlementType::SmallCity   ? "#ff9b6f"
              : v.type <= SettlementType::SmallTown ? "#ffe1a4"
                                                    : "#a6f4db";
      a.dot(q,
            (a.world ? .6 : 1.4) * std::max(1.4, std::log10(1. + v.residents)),
            col, std::format("{} · {} 人", v.id, v.residents));
    }
  }
  if (!a.world) {
    if (mode == Profile)
      for (auto &v : p.regions)
        if (visible(v.up)) {
          auto q = project(v.up);
          if (q.x > 60 && q.x < 665 && q.y > 131 && q.y < 723)
            a.text(int(q.x), int(q.y) - 13,
                   std::to_string(v.id == r.id
                                      ? s.region
                                      : unsigned(&v - p.regions.data())),
                   16,
                   bin(p.policies[&v - p.regions.data()].demand.urban) >= 3
                       ? ink
                       : white,
                   "middle", 700);
        }
    auto q =
        project(snapshot.site.candidates.at(snapshot.site.chosen.value()).up);
    a.o << std::format("<circle cx='{:.1f}' cy='{:.1f}' r='14' "
                       "stroke='#fcfaee' stroke-width='2' fill='none'/>",
                       q.x, q.y);
  }
  a.o << "</g>";
  if (a.world) {
    a.label("全球人口", std::to_string(residents));
    a.label("聚落数量", std::to_string(places));
    a.label("区域数量", std::to_string(p.regions.size()));
    a.label("交通走廊", std::to_string(p.transport.corridors.size()));
    a.label("规划层级", std::format("L{}", p.config.level));
    a.label("投影", "等距圆柱");
  } else {
    a.label("区域画像", name(policy.identity));
    a.label("区域人口", std::to_string(residents));
    a.label("区内聚落", std::to_string(places));
    a.label("城镇化倾向", std::format("{:.1f}%", 100 * policy.demand.urban));
    a.label("农业倾向",
            std::format("{:.1f}%", 100 * policy.demand.agriculture));
    a.label("工业倾向", std::format("{:.1f}%", 100 * policy.demand.industry));
    a.label("生态保护", std::format("{:.1f}%", 100 * policy.demand.protection));
    a.label("分类置信度", std::format("{:.1f}%", 100 * policy.confidence));
    a.bar(332000. / span, std::pow(10., std::floor(std::log10(span / 2000.))),
          "km");
    a.text(728, 733, "白圈标记局部测区 · 区域正射投影", 14, muted);
    a.text(728, 757, "区域编号仅对应程序化星球", 14, muted);
  }
  if (mode == Usage)
    for (unsigned i = 0; i < uses.size(); ++i)
      a.legend(land[i], uses[i]);
  if (mode == Roads)
    for (int i = 0; i < 4; ++i)
      a.legend(road[i], roads[i]);
  if (mode == Agriculture)
    for (int i = 0; i < 10; ++i)
      a.legend(crop[i], crops[i]);
  if (mode == Settlements) {
    a.legend("#ff9b6f", "城市");
    a.legend("#ffe1a4", "城镇");
    a.legend("#a6f4db", "村庄与农场");
  }
  if (mode == Profile || mode == Settlements || mode == Green ||
      mode == Density || mode == Industry) {
    for (unsigned i = 0; i < ramp.size(); ++i) {
      double t = i / 6.;
      auto label = mode == Density ? std::format("≥ {:.1f} 户/km²",
                                                 std::pow(10., 2 * t) - 1)
                   : mode == Industry || mode == Green
                       ? std::format("≥ {:.1f} km²", std::pow(10., 3 * t) - 1)
                       : std::format("≥ {:.1f}%", 100 * t);
      a.legend(ramp[i], label);
    }
  }
}
} // namespace
void writeStudyMaps(const std::filesystem::path &directory, const Study &s,
                    const GlobalPlan &p, const Config &c,
                    const Snapshot &snapshot) {
  if (!snapshot.grid || !snapshot.site.chosen || !c.region ||
      c.region->plan != p.id || c.key() != snapshot.site.layout.id)
    throw std::invalid_argument("study maps require matching complete survey");
  std::filesystem::create_directories(directory);
  bool world = s.key == "world";
  Relief relief(*snapshot.grid);
  for (unsigned i = 0; i < names.size(); ++i) {
    auto mode = LayerMap(i);
    bool regional = world || mode == Profile || mode == Settlements;
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(directory / (std::string(names[i]) + ".svg"));
    Sheet a{out, world};
    out << std::format(
        R"(<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="820" viewBox="0 0 1024 820" font-family="Noto Sans CJK SC, sans-serif" data-study="{}" data-plan="{}" data-layout="{}">
<title>{} · {}</title>
<defs><clipPath id="map"><rect x="32" y="104" width="{}" height="{}" rx="5"/></clipPath></defs>
<rect width="1024" height="820" fill="#0e2130"/>
)",
        xml(s.key), p.id, snapshot.site.layout.id, titles[i], xml(s.key),
        world ? 960 : 664, world ? 480 : 664);
    a.text(32, 34,
           std::format("OMG   /   06     ＋     {}     /     {:02}  —  08",
                       s.key, i + 1),
           15, accent);
    a.text(32, 79, titles[i], 33, white, "start", 700);
    S scale = world ? "全球规划" : regional ? "区域规划" : "局部测区";
    S metric = mode == Profile                ? "城镇化倾向"
               : mode == Settlements          ? "聚落规模与选址适宜度"
               : world && mode == Usage       ? "面积最大地类"
               : world && mode == Density     ? "统计住宅户数密度"
               : world && mode == Agriculture ? "最适宜作物候选"
               : world && (mode == Industry || mode == Green) ? "分区面积"
               : world ? "走廊骨架"
                       : "地形采样间隔 2 m";
    a.text(992, 38, std::format("{}  /  {}", scale, metric), 16, accent, "end");
    a.text(992, 79,
           std::format("种子 {}   ·   区域 {}   ·   {}", p.config.world.seed,
                       s.region, p.regions.at(s.region).tile.key()),
           16, muted, "end");
    if (!world)
      a.text(728, 421, "图例", 16, accent);
    out << "<g clip-path='url(#map)' stroke-linejoin='round' "
           "stroke-linecap='round'><rect width='1024' height='820' "
           "fill='#1c3643'/>";
    if (regional)
      atlas(a, mode, s, p, snapshot);
    else
      local(a, mode, c, snapshot, relief);
    a.text(32, 802,
           std::format("规划 {}    /    区域画像 v{}    /    测区 {}", p.id,
                       p.regions[s.region].version, snapshot.site.layout.id),
           14, muted);
    a.text(992, 802, "N   ↑", 16, accent, "end", 600);
    out << "</svg>\n";
    out.close();
  }
}
} // namespace omg::city
