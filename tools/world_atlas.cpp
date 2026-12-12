#include "tools/world_atlas.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/access.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <numbers>

namespace omg::city {
namespace {
using S = std::string_view;
using D = glm::dvec3;
enum Layer { Places, LandUseMap, Hierarchy, Farms, Roads, Status };
constexpr std::array files{"settlements", "land",  "urban-rural",
                           "agriculture", "roads", "status"};
constexpr std::array titles{"全球聚落分布", "土地用途规划", "城市与乡村",
                            "农业分布",     "交通网络",     "区域生成状态"};
constexpr std::array notes{
    "按球面坐标显示所有聚落。重叠的卫星聚落可在城乡图中分辨。",
    "底色按自然覆被和耕地占比分类。圆点半径随对应规划面积的对数增长。",
    "每格从左到右标出存在的层级。符号表示分布组合，不代表实际坐标。",
    "按耕地占区域总面积的比例着色。检查页可查询适宜性最高的作物候选。",
    "按实际通行图绘制各级道路、匝道和乡村支线。粗线为受控出入口干线。",
    "未建区域按环境限制与规划条件区分。点选任意格可查询原因与重试次数。"};
constexpr std::array stages{"scan",      "classification", "agriculture",
                            "candidate", "land",           "roads",
                            "reconcile", "settlement",     "detail"};
constexpr std::array states{"waiting", "running", "complete", "failed",
                            "cancelled"};
constexpr std::array types{"Megacity",  "LargeCity", "MediumCity",
                           "SmallCity", "Town",      "SmallTown",
                           "Village",   "Hamlet",    "Farmstead"};
constexpr std::array roles{"Residential", "Industrial", "Port", "Resource",
                           "Agricultural"};
constexpr std::array roadNames{"Motorway",  "Expressway",   "Primary",
                               "Secondary", "Tertiary",     "Local",
                               "Rural",     "Agricultural", "Pedestrian"};
constexpr double pi = std::numbers::pi, width = 1600.;
constexpr S ocean = "#112d42", inland = "#31535b", ice = "#a3bac6";
constexpr std::array<S, 4> ranks{"#ff8561", "#ffdb80", "#90e2d5", "#c0eb76"};
constexpr std::array<S, 5> farms{"#2e4b52", "#316761", "#4f9373", "#a3cc77",
                                 "#ffe28e"};
constexpr std::array<S, 4> roads{"#ff8665", "#ffdf95", "#bbdbec", "#8dc9a4"};
constexpr std::array<S, 5> progress{"#c49cff", "#f4b958", "#4caa95", "#ff5a60",
                                    "#abb3c4"};
constexpr S residential = "#fff5d3", commercial = "#d3b2f8", green = "#98ec96",
            industry = "#ff9979", dry = "#b59c6a", forest = "#396f5d",
            cultivated = "#93b863", noSite = "#965e59", unassigned = "#6f7757";

std::string xml(S text) {
  std::string result;
  for (char c : text) {
    if (c == '&')
      result += "&amp;";
    else if (c == '<')
      result += "&lt;";
    else if (c == '>')
      result += "&gt;";
    else if (c == '"')
      result += "&quot;";
    else if (static_cast<unsigned char>(c) >= 32 || c == '\n')
      result += c;
  }
  return result;
}

std::string quotedCsv(S s) {
  std::string out = "\"";
  for (char ch : s) {
    if (ch == '"')
      out += '"';
    out += ch;
  }
  return out + '"';
}

Point project(D v, double ref = 0.) {
  auto ll = planet::angles(v);
  return Point(.5 + (ref + std::remainder(ll.y - ref, 2 * pi)) / (2 * pi),
               .25 - ll.x / (2 * pi)) *
         width;
}

// The antimeridian is a tile edge at every planning level. Use the tile's
// geometric center, not the surveyed anchor, to resolve longitude at seams.
std::string boundary(planet::Tile tile, unsigned left = 0, unsigned bottom = 0,
                     unsigned right = planet::cells,
                     unsigned top = planet::cells) {
  auto ref = planet::angles(planet::direction(tile)).y;
  std::string d = "M";
  for (unsigned side = 0; side < 4; ++side) {
    unsigned n = (side % 2) ? top - bottom : right - left;
    const auto stride = std::min(n, 1u << (tile.level - 1));
    auto at = [&](unsigned k) {
      return planet::direction(tile,
                               side == 0   ? left + k
                               : side == 1 ? right
                               : side == 2 ? right - k
                                           : left,
                               side == 0   ? bottom
                               : side == 1 ? bottom + k
                               : side == 2 ? top
                                           : top - k);
    };
    for (unsigned k = 0;; k = std::min(n, k + stride)) {
      D v = at(k);
      auto p = project(v, ref);
      if (v.x == 0 && v.z == 0) // two incoming meridians at a pole
        p.x = project(at(n / 2), ref).x;
      else if (k == n)
        break;
      d += std::format("{:.2f},{:.2f} ", p.x, p.y);
      if (k == n)
        break;
    }
  }
  return d + "Z";
}
// Merge contiguous water cells on each survey row. Keep tiny islands visible
// without implying that a single usable anchor turns its whole tile into land.
std::string shoreline(planet::Tile tile, const LandSurvey &survey) {
  std::string d;
  if (!survey.dry || survey.dry == survey.samples)
    return d;
  // These boundaries correspond to the five probe bands in survey.cpp.
  constexpr unsigned border[]{0, 4, 7, 9, 12, 16};
  if (survey.samples != 25)
    throw std::invalid_argument("unknown atlas survey mask");
  for (unsigned y = 0; y < 5; ++y) {
    auto dryAt = [&](unsigned x) {
      return survey.dryMask & (1u << (y * 5 + x));
    };
    for (unsigned x = 0; x < 5;) {
      if (dryAt(x)) {
        ++x;
        continue;
      }
      unsigned left = x;
      while (x < 5 && !dryAt(x))
        ++x;
      d += boundary(tile, border[left], border[y], border[x], border[y + 1]);
    }
  }
  return d;
}
unsigned rank(SettlementType type) {
  return type <= SettlementType::SmallCity   ? 0
         : type <= SettlementType::SmallTown ? 1
         : type <= SettlementType::Hamlet    ? 2
                                             : 3;
}

struct Cell {
  std::vector<const Place *> places;
  std::array<unsigned, 4> counts{};
  Id population{};
  std::string path, water, reason, description;
  S crop{"—"};
  LandSurvey survey;
  RegionProgress job;
  double industrial{}, park{}, housing{}, shops{}, preserve{};
  bool classified() const {
    return job.stage > Stage::Classification ||
           (job.stage == Stage::Classification &&
            job.state == Progress::Complete);
  }
};

S fill(const Cell &c, const RegionProfile &r, const LandUse &l, Layer layer) {
  if (layer == Status && c.job.state != Progress::Complete)
    return progress.at(unsigned(c.job.state));
  if (!c.survey.dry && r.features.cover == Cover::Ocean)
    return ocean;
  if (layer == Status) {
    if (c.population)
      return progress[2];
    return r.excluded.empty() && r.capacity && c.survey.buildableArea > 0
               ? unassigned
               : noSite;
  }
  if (r.features.cover == Cover::Ice)
    return ice;
  const double share = l.farmland / r.features.area;
  if (layer == Farms)
    return farms[(share > 0) + (share >= .05) + (share >= .15) + (share >= .3)];
  if (layer == LandUseMap) {
    if (share >= .15)
      return cultivated;
    if (r.features.cover == Cover::Forest)
      return forest;
    if (r.features.cover == Cover::Bare)
      return dry;
  }
  return inland;
}

void drawRoads(std::ostream &out, const AccessNetwork &net, double scale) {
  out << R"(<g fill="none" stroke-linecap="round">)";
  for (auto &e : net.links) {
    auto a = net.nodes.at(e.a).up, b = net.nodes.at(e.b).up;
    auto ref = planet::angles(a).y;
    unsigned category = e.road <= RoadClass::Expressway  ? 0
                        : e.road <= RoadClass::Secondary ? 1
                        : e.road <= RoadClass::Local     ? 2
                                                         : 3;
    std::string path = "M";
    Point last{};
    for (unsigned j = 0; j <= 4; ++j) {
      last = project(glm::mix(a, b, j * .25), ref);
      path += std::format("{:.3f},{:.3f} ", last.x, last.y);
    }
    auto draw = [&](double shift) {
      out << std::format(
          R"svg(<path data-link="{}" data-corridor="{}" transform="translate({} 0)" d="{}" stroke="{}" stroke-width="{}"><title>{} · {} · {:.2f} km</title></path>
)svg",
          e.id, e.corridor, shift, path, roads[category],
          std::array{3.8, 2.4, 1.6, 1.1}[category] * scale,
          roadNames.at(unsigned(e.road)), e.id, e.meters / 1000.);
    };
    draw(0);
    if (last.x < 0 || last.x > width)
      draw(last.x < 0 ? width : -width);
  }
  out << "</g>";
}

void symbols(std::ostream &out, const GlobalPlan &plan,
             const std::vector<Cell> &cells, Layer layer, double zoom) {
  if (layer == Places) {
    for (auto &p : plan.places) {
      auto q = project(p.up);
      auto radius = std::array{9., 7., 5.5, 4.5, 3.7, 3., 2.3, 1.9, 1.6}.at(
                        unsigned(p.type)) *
                    zoom;
      out << std::format(
          R"(<circle data-place="{}" cx="{:.3f}" cy="{:.3f}" r="{}" fill="{}" stroke="#102630" stroke-width="{}"><title>{} · {} · {} 人 · {} m</title></circle>
)",
          p.id, q.x, q.y, radius, ranks[rank(p.type)], .75 * zoom,
          types.at(unsigned(p.type)), p.id, p.residents, std::round(p.radius));
    }
  } else if (layer == Hierarchy || layer == LandUseMap) {
    for (unsigned i = 0; i < cells.size(); ++i) {
      const auto &c = cells[i];
      const auto q =
          project(c.survey.recovered ? plan.regions[i].up
                                     : planet::direction(plan.regions[i].tile));
      auto dot = [&](double x, S color, double radius) {
        out << std::format(
            R"(<circle cx="{:.2f}" cy="{:.2f}" r="{}" fill="{}"/>)",
            q.x + x * zoom, q.y, radius * zoom, color);
      };
      if (layer == Hierarchy) {
        for (unsigned j = 0; j < 4; ++j)
          if (c.counts[j])
            dot((double(j) - 1.5) * 6.7, ranks[j], 2.5);
      } else {
        auto area = [&](double x, S color, double m2) {
          if (m2 > 0)
            dot(x, color,
                std::min(3.2, 1.2 + .55 * std::log10(1. + m2 * 1.e-5)));
        };
        area(-9.9, residential, c.housing);
        area(-3.3, commercial, c.shops);
        area(3.3, industry, c.industrial);
        area(9.9, green, c.park);
      }
    }
  }
}

void sheet(std::ostream &out, const GlobalPlan &plan,
           const std::vector<Cell> &cells, Layer layer) {
  const auto zoom = std::min(1.4, std::ldexp(1., 4 - int(plan.config.level)));
  out << std::format(
      R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="1720" height="1070" viewBox="0 0 1720 1070" data-plan="{}" font-family="Noto Sans CJK SC,sans-serif" fill="#e7f1ef" font-size="19">
<title>OMG · {}</title>
<rect width="1720" height="1070" fill="#0b1a27"/>
<text x="60" y="42" font-size="17" fill="#80d2c5" letter-spacing="3">OMG  /  WORLD SURVEY    +    0{}</text>
<text x="58" y="95" font-size="39" font-weight="700">{}</text>
<text x="1660" y="45" fill="#a4c2cd" text-anchor="end">世界种子  {}   ·   L{}   ·   {} 个规划区</text>
<text x="1660" y="94" font-size="24" text-anchor="end">{} 个中心     /     {} 处聚落     /     {} 条跨区走廊</text>
<g transform="translate(60 137)">
<clipPath id="frame"><rect width="1600" height="800"/></clipPath>
<g clip-path="url(#frame)">
<g stroke="#122e3e" stroke-width=".45">
)svg",
      plan.id, titles[layer], 1 + unsigned(layer), titles[layer],
      plan.config.world.seed, plan.config.level, cells.size(),
      plan.centers.size(), plan.places.size(), plan.transport.corridors.size());
  for (unsigned i = 0; i < cells.size(); ++i) {
    auto &c = cells[i];
    auto &r = plan.regions[i];
    out << std::format(
        R"(<path data-region="{}" d="{}" fill="{}"><title>{} · {} · {} 人 · {} · {}</title></path>
)",
        r.id, c.path, fill(c, r, plan.land[i], layer), i, r.id, c.population,
        states.at(unsigned(c.job.state)), xml(c.reason));
    if (!c.water.empty() &&
        (layer != Status || c.job.state == Progress::Complete))
      out << std::format(
          R"(<path data-water="{}" pointer-events="none" d="{}" fill="{}" stroke="{}"/>)",
          r.id, c.water, ocean, ocean);
  }
  out << R"(</g><g stroke="#95c2cf" stroke-width=".9" opacity=".26" stroke-dasharray="3 5" pointer-events="none">)";
  for (int i = -2; i <= 2; ++i)
    out << std::format(R"(<path d="M{:.2f} 0v800M0 {:.2f}h1600"/>)",
                       width * (.5 + i / 6.), width * (.25 - i / 12.));
  out << "</g>";
  if (layer == Roads)
    drawRoads(out, buildAccess(plan), zoom);
  symbols(out, plan, cells, layer, zoom);
  out << "</g>";
  for (int i = -2; i <= 2; ++i)
    out << std::format(
        R"(<text y="-7" x="{:.2f}" text-anchor="middle" fill="#8aaeb8" font-size="16">{}°</text><text x="-9" y="{:.2f}" text-anchor="end" fill="#8aaeb8" font-size="16">{}°</text>)",
        width * (.5 + i / 6.), 60 * i, width * (.25 - i / 12.) + 6, 30 * i);
  int x = 0;
  auto key = [&](S color, S label) {
    out << std::format(
        R"(<rect x="{}" y="835" width="16" height="16" rx="3" fill="{}"/><text x="{}" y="850">{}</text>)",
        x, color, x + 26, label);
    x += layer == LandUseMap ? 158 : 171;
  };
  key(ocean, "海洋");
  if (layer == Farms) {
    constexpr std::array labels{"无耕地", "低于 5%", "5–15%", "15–30%",
                                "至少 30%"};
    for (unsigned j = 0; j < 5; ++j)
      key(farms[j], labels[j]);
    key(ice, "冰川");
  } else if (layer == Status) {
    key(progress[2], "有聚落");
    key(unassigned, "可建未落位");
    key(noSite, "不可建");
    key(progress[0], "等待");
    key(progress[1], "执行中");
    key(progress[3], "失败");
    key(progress[4], "已取消");
  } else if (layer == LandUseMap) {
    key(inland, "其他陆地");
    key(forest, "森林");
    key(dry, "裸地");
    key(ice, "冰川");
    key(cultivated, "耕地 ≥15%");
    key(residential, "城郊住宅");
    key(commercial, "商业区");
    key(industry, "工业区");
    key(green, "公共绿地");
  } else {
    key(inland, "陆地");
    key(ice, "冰川");
    constexpr std::array accessLabels{"高速 / 快速", "干道", "区域道路",
                                      "乡村 / 农业"};
    constexpr std::array rankLabels{"城市", "城镇", "村庄 / 小村", "农场"};
    for (unsigned j = 0; j < 4; ++j)
      key(layer == Roads ? roads[j] : ranks[j],
          layer == Roads ? accessLabels[j] : rankLabels[j]);
  }
  out << std::format(
      R"(<text y="900" fill="#a4c2cd">{}</text><text x="1600" y="900" text-anchor="end" fill="#80d2c5">等距圆柱投影   /   规划尺度</text></g></svg>
)",
      notes[layer]);
}

void indexPage(std::ostream &out, const GlobalPlan &p,
               const std::vector<Cell> &cells) {
  out << R"html(<!doctype html><html lang="zh-CN"><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>OMG / 全球规划检查器</title>
<style>
*{box-sizing:border-box}body{margin:0;color:#e7f1ef;background:#09141e;font:15px/1.6 system-ui,sans-serif}
main{margin:auto;max-width:2100px;padding:20px}nav,header{display:flex;gap:8px;align-items:center;flex-wrap:wrap;margin-bottom:16px}
header{font-size:17px;gap:20px}b{margin-right:auto}a{color:#8edfd0;text-decoration:none}a:hover{text-decoration:underline}
input,button{font:inherit;padding:7px 13px;background:#102938;color:#cfe2eb;border-radius:5px;border:1px solid #345462}
button{cursor:pointer}button:disabled{opacity:.55;cursor:default}aside button{font-size:13px}button[aria-pressed=true],button:hover{background:#96ded1;color:#09141e}
section{display:grid;grid-template-columns:minmax(0,1fr) minmax(310px,22%);gap:16px;align-items:start}
figure{position:relative;margin:0}img{width:100%;display:block}svg{position:absolute;inset:0;width:100%;height:100%}
path{cursor:crosshair;fill:transparent}path:hover,path.selected{fill:#f2edbb44;stroke:white;stroke-width:2}
aside{background:#102330;border-radius:6px;padding:15px;color:#b9d3d9}input{width:100%;margin:9px 0}
pre{font:14px/1.7 system-ui,sans-serif;white-space:pre-wrap;overflow-wrap:anywhere;margin:10px 0 0;color:#dfeced}
@media(max-width:1000px){section{display:block}aside{margin-top:12px}}
</style>
<main><header><b>OMG  /  全球规划检查器</b>
<a href="regions.csv">区域与任务 CSV</a><a href="places.csv">聚落 CSV</a>
<a id="download" href="settlements.svg" target="_blank">打开当前 SVG ↗</a></header>
<nav>)html";
  for (unsigned i = 0; i < files.size(); ++i)
    out << std::format(R"(<button data-src="{}.svg">{}</button>)", files[i],
                       titles[i]);
  out << R"html(</nav><section><figure><img src="settlements.svg" id="map" alt="全球聚落分布">
<svg viewBox="0 0 1720 1070"><g transform="translate(60 137)">
)html";
  for (unsigned i = 0; i < cells.size(); ++i) {
    auto &c = cells[i];
    out << "<path data-probe=\""
        << (c.job.state != Progress::Complete ? "pending"
            : !c.population && c.survey.dry   ? "vacant"
                                              : "done")
        << "\" data-keys=\"" << i << " " << p.regions[i].id;
    for (auto place : c.places)
      out << " " << place->id;
    out << "\" d=\"" << c.path << "\"><desc>" << xml(c.description)
        << "</desc></path>\n";
  }
  out << R"html(</g></svg></figure>
<aside><label for="find">点选地图，或按区域序号、区域或聚落 ID 查找</label>
<input id="find" inputmode="numeric" type="search" placeholder="输入数字并按回车">
<button id="vacant">下一处无人陆地</button> <button id="pending">下一项未完成</button>
<pre id="details" aria-live="polite"></pre></aside></section></main>
<script>
const select=s=>document.querySelector(s), map=select('#map'), buttons=document.querySelectorAll('nav button');
for(const b of buttons)b.onclick=()=>{
  for(const other of buttons)other.setAttribute('aria-pressed',String(b===other));
  map.src=select('#download').href=b.dataset.src;map.alt=b.textContent;
};
buttons[0].click();
const lookup=new Map(), input=select('#find');
let active;
function inspect(path){
  active?.classList.remove('selected');
  active=path;path?.classList.add('selected');
  select('#details').textContent=path?.textContent??'找不到此区域或聚落。';
}
for(const path of document.querySelectorAll('path')){
  for(const key of path.dataset.keys.split(' '))lookup.set(key,path);
  path.onclick=()=>{input.value='';inspect(path)};
}
for(const id of ['pending','vacant']){
  const paths=[...document.querySelectorAll('path[data-probe="'+id+'"]')];
  const button=select('#'+id);
  button.disabled=!paths.length;
  if(!paths.length)button.textContent=id==='pending'?'任务已完成':'无空置陆地';
  button.onclick=()=>inspect(paths[(paths.indexOf(active)+1)%paths.length]);
}
input.onkeydown=e=>{if(e.key==='Enter')inspect(lookup.get(input.value.trim()))};
)html";
  out << "inspect(lookup.get('"
      << (p.centers.empty() ? 0 : p.centers.front().region)
      << "'));</script></html>\n";
}

std::vector<Cell> summarize(const GlobalPlan &p) {
  const auto n = p.regions.size();
  if (p.config.level < 1 || p.config.level > 6 ||
      n != (6u << (2 * p.config.level)) || p.agriculture.size() != n ||
      p.land.size() != n || p.policies.size() != n ||
      (!p.survey.empty() && p.survey.size() != n) ||
      (!p.progress.empty() && p.progress.size() != n) ||
      (!p.reason.empty() && p.reason.size() != n))
    throw std::invalid_argument("incomplete global atlas input");
  std::vector<Cell> cells(n);
  for (const auto &place : p.places) {
    auto &c = cells.at(place.region);
    c.places.push_back(&place);
    ++c.counts[rank(place.type)];
    c.population += place.residents;
  }
  for (unsigned i = 0; i < n; ++i) {
    auto &c = cells[i];
    auto &r = p.regions[i];
    auto &l = p.land[i];
    if (r.tile.level != p.config.level || !(r.features.area > 0))
      throw std::invalid_argument("invalid atlas grid");
    c.path = boundary(r.tile);
    if (!p.survey.empty())
      c.survey = p.survey[i];
    if (!p.progress.empty())
      c.job = p.progress[i];
    auto &s = c.survey;
    auto &j = c.job;
    c.water = shoreline(r.tile, s);
    c.reason = !p.reason.empty() ? p.reason[i] : std::string(r.excluded);
    if (c.reason.empty())
      c.reason = c.population                    ? "有聚落"
                 : j.state == Progress::Complete ? "未分配人口"
                                                 : "任务未完成";
    auto &scores = p.agriculture[i].scores;
    auto best = std::ranges::max_element(scores);
    if (*best > 0)
      c.crop = name(Crop(best - scores.begin()));
    c.industrial = l.area(Land::Industrial);
    c.park = l.area(Land::Green);
    c.housing = l.area(Land::Urban) + l.area(Land::Suburban);
    c.shops = l.area(Land::Commercial);
    c.preserve = l.area(Land::Protected);
    auto area = [](double value) { return value * 1.e-6; };
    c.description = std::format(
        "区域  {}   /   {}\nID  {}\n陆块  {}   /   格内 {} 块\n地块  {}\n\n"
        "{} · {} · {} · 重试 {}\n{}\n"
        "样本 {}   陆地 {}   可建 {}\n勘测陆地 {:.1f} km²\n可建设 {:.1f} km²\n"
        "适宜度 {:.3f}   人口上限 {}\n"
        "耕地 {:.1f} km²   候选 {}\n工业 {:.2f} km²   公园 {:.2f} km²\n"
        "住宅 {:.2f} km²   商业 {:.2f} km²\n自然保留 {:.1f} km²   保护 {:.1f} "
        "km²\n\n{} 处聚落   合计 {} 人",
        i, name(p.policies[i].identity), r.id, s.landmass, s.components.size(),
        r.tile.key(), c.classified() ? "已分类" : "未分类",
        stages.at(unsigned(j.stage)), states.at(unsigned(j.state)), j.retries,
        c.reason + (j.error.empty() ? "" : "  ·  " + j.error), s.samples, s.dry,
        s.usable, area(s.landArea), area(s.buildableArea), r.suitability,
        r.capacity, area(l.farmland), c.crop, area(c.industrial), area(c.park),
        area(c.housing), area(c.shops), area(l.reserve), area(c.preserve),
        c.places.size(), c.population);
    for (auto v : c.places)
      c.description +=
          std::format("\n\n{}  /  {}\n{} 人   服务半径 {:.0f} m\n--center {}",
                      types.at(unsigned(v->type)), roles.at(unsigned(v->role)),
                      v->residents, v->radius, v->id);
  }
  return cells;
}

void tables(std::ostream &regions, std::ostream &places, const GlobalPlan &p,
            const std::vector<Cell> &cells) {
  regions
      << "index,region,tile,landmass,samples,dry,usable,land_m2,buildable_"
         "m2,recovered,stage,state,priority,dependencies,attempts,retries,"
         "error,excluded,reason,population,places,cities,towns,villages,"
         "farms,area_m2,urban_m2,rural_m2,farmland_m2,transport_m2,reserve_"
         "m2,industrial_m2,green_m2,candidate_crop,housing_m2,commercial_m2,"
         "protected_m2,classified,coast,valley,plain,mountain,lakeside,"
         "components,landmass_m2,dry_mask,usable_mask\n";
  for (unsigned i = 0; i < cells.size(); ++i) {
    auto &c = cells[i];
    auto &s = c.survey;
    auto &j = c.job;
    auto &r = p.regions[i];
    auto &l = p.land[i];
    regions << i;
    auto fields = [&](auto &&...args) { ((regions << ',' << args), ...); };
    fields(r.id, r.tile.key(), s.landmass, s.samples, s.dry, s.usable,
           s.landArea, s.buildableArea, s.recovered,
           stages.at(unsigned(j.stage)), states.at(unsigned(j.state)),
           j.priority, j.dependencies, j.attempts, j.retries,
           quotedCsv(j.error), quotedCsv(r.excluded), quotedCsv(c.reason),
           c.population, c.places.size());
    for (auto count : c.counts)
      fields(count);
    fields(r.features.area, l.urban, l.rural, l.farmland, l.transport,
           l.reserve, c.industrial, c.park, c.crop, c.housing, c.shops,
           c.preserve, c.classified(), s.coast, s.valley, s.plain, s.mountain,
           s.lakeside, s.components.size(), s.massArea, s.dryMask,
           s.usableMask);
    regions << '\n';
  }
  places << "place,parent,region,type,role,residents,capacity,radius_m,"
            "latitude_deg,longitude_deg\n";
  for (auto &v : p.places) {
    auto ll = glm::degrees(planet::angles(v.up));
    places << v.id << ',' << v.parent << ',' << p.regions.at(v.region).id << ','
           << types.at(unsigned(v.type)) << ',' << roles.at(unsigned(v.role))
           << ',' << v.residents << ',' << v.capacity << ',' << v.radius << ','
           << ll.x << ',' << ll.y << '\n';
  }
}
} // namespace

void worldAtlas(const GlobalPlan &plan,
                const std::filesystem::path &directory) {
  auto cells = summarize(plan);
  std::filesystem::create_directories(directory);
  if (!std::filesystem::is_empty(directory))
    throw std::runtime_error("atlas requires a new or empty directory");
  auto file = [&](const std::string &name) {
    std::ofstream f;
    f.exceptions(std::ios::badbit | std::ios::failbit);
    f.open(directory / name, std::ios::out | std::ios::noreplace);
    f.precision(17);
    return f;
  };
  for (unsigned i = 0; i < files.size(); ++i) {
    auto f = file(std::string(files[i]) + ".svg");
    sheet(f, plan, cells, Layer(i));
    f.close();
  }
  auto regions = file("regions.csv"), places = file("places.csv");
  tables(regions, places, plan, cells);
  regions.close();
  places.close();
  auto page = file("index.html");
  indexPage(page, plan, cells);
  page.close();
}
} // namespace omg::city
