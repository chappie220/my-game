#include "tools/inspector.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/global.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <ostream>
#include <stdexcept>

namespace omg::city {
namespace {
// Keep IDs as strings. JavaScript numbers lose the low bits of 64-bit keys.
void quote(std::ostream &out, std::string_view s) {
  out << '"';
  for (unsigned char c : s) {
    if (c < 32 || c == '<') {
      constexpr auto hex = "0123456789abcdef";
      out << "\\u00" << hex[c >> 4] << hex[c & 15];
    } else {
      if (c == '"' || c == '\\')
        out << '\\';
      out << c;
    }
  }
  out << '"';
}

void number(std::ostream &out, double x) {
  if (!std::isfinite(x))
    throw std::invalid_argument("invalid atlas sample");
  char buf[48];
  auto [end, ec] =
      std::to_chars(buf, buf + sizeof(buf), x, std::chars_format::general, 10);
  if (ec != std::errc{})
    throw std::runtime_error("atlas number");
  out.write(buf, end - buf);
}

void array(std::ostream &out, std::span<const double> xs) {
  out << '[';
  bool first = true;
  for (double x : xs) {
    if (!first)
      out << ',';
    number(out, x);
    first = false;
  }
  out << ']';
}

void demand(std::ostream &out, const Preferences &p) {
  array(out, std::array{p.urban, p.agriculture, p.industry, p.commerce,
                        p.housing, p.green, p.protection});
}

// Unwrap around the owner so antimeridian routes can repeat across the seam.
Point project(glm::dvec3 u, double reference) {
  auto a = planet::angles(u);
  constexpr double pi = std::numbers::pi;
  return {900. +
              900. * (reference + std::remainder(a.y - reference, 2 * pi)) / pi,
          450. - 900. * a.x / pi};
}
void vertex(std::ostream &out, Point p) {
  number(out, p.x);
  out << ' ';
  number(out, p.y);
  out << ' ';
}
void boundary(std::ostream &out, const RegionProfile &p) {
  const unsigned stride = std::min(16u, 1u << (p.tile.level - 1));
  constexpr unsigned n = planet::cells;
  auto side = [&](unsigned i, unsigned j, unsigned ti, unsigned tj) {
    auto u = planet::direction(p.tile, i, j);
    auto xy = project(u, p.features.longitude);
    if (u.x == 0 && u.z == 0)
      xy.x = project(planet::direction(p.tile, ti, tj), p.features.longitude).x;
    vertex(out, xy);
  };
  out << "\"M";
  for (unsigned i = 0; i <= n; i += stride)
    side(i, 0, 8, 0);
  for (unsigned j = 0; j <= n; j += stride)
    side(n, j, n, 8);
  for (unsigned i = 0; i <= n; i += stride)
    side(n - i, n, 8, n);
  for (unsigned j = 0; j <= n; j += stride)
    side(0, n - j, 0, 8);
  out << "Z\"";
}

void region(std::ostream &out, const RegionProfile &p, const Policy &a,
            const LandUse &l, const Center *center,const Agronomy &ag) {
  const auto &f = p.features;
  const auto &b = a.architecture;
  auto xy = project(p.up, f.longitude);
  out << "{\"id\":\"" << p.id << "\",\"tile\":\"" << p.tile.key()
      << "\",\"version\":" << p.version << ",\"policy\":" << a.version
      << ",\"year\":" << a.year << ",\"source\":";
  quote(out, a.source);
  out << ",\"style\":";
  quote(out, name(a.identity));
  out << ",\"path\":";
  boundary(out, p);
  out << ",\"xy\":";
  array(out, std::array{xy.x, xy.y});
  out << ",\"population\":" << (center ? center->population : 0)
      << ",\"capacity\":" << p.capacity << ",\"center\":";
  if (center)
    out << '"' << center->id << '"';
  else
    out << "null";
  out << ",\"exclude\":";
  quote(out, p.excluded);
  out << ",\"score\":";
  number(out, p.suitability);
  out << ",\"agro\":";
  number(out, p.agriculture);
  out << ",\"confidence\":";
  number(out, a.confidence);
  out << ",\"area\":";
  number(out, f.area);
  out << ",\"cover\":" << unsigned(f.cover) << ",\"soil\":" << unsigned(f.soil)
      << ",\"basin\":" << f.watershed << ",\"receiver\":" << f.receiver
      << ",\"observations\":";
  array(out, std::array{f.latitude * 180 / std::numbers::pi,
                        f.longitude * 180 / std::numbers::pi,
                        f.elevation,
                        f.slope,
                        f.curvature,
                        f.temperature - 273.15,
                        f.precipitation,
                        f.humidity,
                        f.seasonality,
                        glm::length(f.wind),
                        f.flow,
                        f.river,
                        f.coast,
                        f.water,
                        f.moisture,
                        f.nutrients,
                        f.depth,
                        f.drainage,
                        f.vegetation,
                        f.resources,
                        f.protection,
                        f.flood,
                        f.accessibility,
                        f.geologicalRisk,
                        f.summerRain,
                        f.winterRain,
                        f.evaporation,
                        p.density,
                        p.waterPerCapita,
                        p.powerPerCapita,
                        p.drainage});
  out << ",\"terms\":";
  array(out, p.terms);
  out << ",\"demand\":";
  demand(out, a.demand);
  out << ",\"groups\":[";
  bool comma = false;
  for (auto &v :
       {p.climate, p.geography, p.geological, p.agroEcology, p.settlement,
        p.morphology, p.industrial, p.culture, p.ecological, p.roads}) {
    if (comma)
      out << ',';
    comma = true;
    array(out, v);
  }
  for (auto &v : {b.height, b.footprint, a.blockSize, a.density,
                  std::array{b.pitched, b.timber, b.lightness}}) {
    out << ',';
    array(out, v);
  }
  out << "],\"crops\":";
  array(out, ag.scores);
  out << ",\"admins\":[";
  comma = false;
  for (auto &level : a.levels) {
    if (comma)
      out << ',';
    comma = true;
    out << "{\"id\":\"" << level.id << "\",\"parent\":\"" << level.parent
        << "\",\"tile\":\"" << level.tile.key() << "\",\"name\":";
    quote(out, name(level.identity));
    out << ",\"weight\":";
    number(out, level.weight);
    out << ",\"demand\":";
    demand(out, level.demand);
    out << '}';
  }
  out << "],\"zones\":[";
  // Gnomonic projection preserves straight edges between these coordinates.
  const auto axes = glm::transpose(planet::Tangent::at(p.up).axes);
  comma = false;
  for (auto &z : l.zones) {
    if (comma)
      out << ',';
    comma = true;
    out << "[\"" << z.id << "\"," << unsigned(z.use) << ',';
    number(out, z.area);
    out << ',';
    quote(out, z.reason);
    for (auto direction : z.boundary) {
      auto local = axes * direction;
      out << ',';
      number(out, local.x / local.z);
      out << ',';
      number(out, -local.y / local.z);
    }
    out << ']';
  }
  out << "]}";
}

void payload(std::ostream &out, const GlobalPlan &plan) {
  const auto count = plan.regions.size();
  if (plan.config.level < 1 || plan.config.level > 6 ||
      count != (6u << (2 * plan.config.level)) || count != plan.land.size() ||
      count != plan.policies.size() || count != plan.agriculture.size())
    throw std::invalid_argument("incomplete atlas");
  std::vector<const Center *> centers(count);
  for (auto &c : plan.centers)
    centers.at(c.region) = &c;
  out << "{\"plan\":\"" << plan.id << "\",\"seed\":\"" << plan.config.world.seed
      << "\",\"level\":" << plan.config.level
      << ",\"residents\":" << plan.config.population - plan.unallocated
      << ",\"regions\":[";
  for (unsigned i = 0; i < count; ++i) {
    if (i)
      out << ",\n";
    region(out, plan.regions[i], plan.policies[i], plan.land[i], centers[i],plan.agriculture[i]);
  }
  out << "],\"places\":[";
  for (size_t i = 0; i < plan.places.size(); ++i) {
    const auto &p = plan.places[i];
    if (i)
      out << ',';
    const auto xy = project(p.up, plan.regions.at(p.region).features.longitude);
    out << "{\"id\":\"" << p.id << "\",\"parent\":\"" << p.parent
        << "\",\"region\":" << p.region << ",\"type\":" << unsigned(p.type)
        << ",\"role\":" << unsigned(p.role) << ",\"jobs\":" << p.jobs
        << ",\"homes\":" << p.homes << ",\"residents\":" << p.residents
        << ",\"xy\":";
    array(out, std::array{xy.x, xy.y});
    out << '}';
  }
  out << "],\"routes\":[";
  bool comma = false;
  for (auto &e : plan.transport.corridors) {
    const auto &a = plan.regions.at(e.a), &b = plan.regions.at(e.b);
    if (comma)
      out << ",\n";
    comma = true;
    out << "{\"id\":\"" << e.id << "\",\"a\":" << e.a << ",\"b\":" << e.b
        << ",\"class\":" << unsigned(e.road)
        << ",\"candidate\":" << int(e.bridge) << ",\"bridges\":" << e.bridges
        << ",\"tunnels\":" << e.tunnels << ",\"km\":";
    number(out, e.meters * .001);
    out << ",\"path\":\"M";
    for (unsigned k = 0; k <= 8; ++k)
      vertex(out, project(glm::mix(a.up, b.up, k / 8.), a.features.longitude));
    out << "\"}";
  }
  out << "]}";
}
} // namespace

void inspect(std::ostream &out, const GlobalPlan &plan) {
  out << R"html(<!doctype html>
<html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>OMG · 全球文明图集</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#101c24;color:#ecf3f3;font:14px/1.58 system-ui,sans-serif;font-variant-numeric:tabular-nums}
header,section,footer,form,.row,#legend{display:flex;align-items:center;gap:12px;flex-wrap:wrap}
header,footer{padding:16px 2vw;justify-content:space-between}header{border-bottom:1px solid #334954}
h1,h2,h3{margin:0;font-weight:600}h1{font-size:21px}h2{font-size:17px}h3{font-size:14px}
small,footer,.muted,#hover{color:#aec5ca}small{font-size:12px;letter-spacing:1px}
strong{color:#91dbc6}b{color:#ffdb96;font-weight:600}
main{display:grid;grid-template-columns:minmax(0,1fr) 374px}
article,aside{padding:20px 2vw}aside{background:#172832;padding:20px;overflow:auto;height:calc(100vh - 80px)}
button,input{font:inherit;color:inherit;background:#213945;padding:6px 10px;border:1px solid #375360;border-radius:6px}
button,label,input[type=checkbox]{cursor:pointer}button:hover{border-color:#91dbc6}
input[type=checkbox]{accent-color:#85d9b8;margin:0 6px 0 0}
section{gap:6px 15px;margin:16px 0}label{display:flex;align-items:center;color:#a4bdc5}
label:has(:checked){color:#94e5c9}
.row{justify-content:space-between}form{gap:5px}#query{width:210px}
#map{touch-action:none;cursor:crosshair;background:#102936;border:1px solid #32505c;width:100%;display:block;border-radius:7px}
#map path{vector-effect:non-scaling-stroke}
#legend{margin:11px 0;gap:8px 16px;font-size:13px}
i{display:inline-block;width:11px;height:11px;border-radius:2px;margin-right:6px}
#hover{min-height:23px}
details{border-top:1px solid #36505b;padding:10px 0}summary{cursor:pointer;font-weight:600}
p{margin:7px 0}code{font:13px monospace;overflow-wrap:anywhere;color:#bdd4d9}
dl{display:grid;grid-template-columns:1fr auto;gap:5px;margin:8px 0}dd{margin:0;text-align:right}dt{color:#b5cdd3}
#zones{display:block;width:100%;height:184px;margin:8px 0;background:#10212b;border-radius:6px}
#zones polygon:hover{fill:white}#zones polygon{cursor:pointer}
#zoneInfo{min-height:72px;font-size:13px}#bars{display:flex;height:10px;border-radius:3px;overflow:hidden;margin:12px 0}
footer{border-top:1px solid #36505b;font-size:12px}
@media(max-width:950px){main{grid-template-columns:1fr}aside{height:auto}}
</style>
<header><h1><strong>OMG</strong>　全球文明图集</h1><div id="stats"></div>
<form><input id="query" aria-label="区域查询" placeholder="格号、区块地址或稳定 ID" required><button>定位</button></form></header>
<main><article>
<div class="row"><h2>区域规划</h2><div><button id="minus">−</button> <button id="reset">全球</button> <button id="plus">＋</button> <button id="clear">清除图层</button></div></div>
<section id="layers"></section>
<svg id="map" viewBox="0 0 1800 900" aria-label="全球分布">
<g id="viewport"><g id="cells"></g><g id="routes" pointer-events="none"></g><g id="dots" pointer-events="none"></g>
<path id="focus" stroke="#ffffff" stroke-width="2" fill="none" pointer-events="none"/></g></svg>
<div id="legend"></div>
<div id="hover"></div>
<p class="muted">拖动平移，滚轮缩放，单击查看区域。多个底图等权叠色。土地用途显示占比最大地类，点选可放大区内各类边界。</p>
</article><aside id="panel"></aside></main>
<footer><span id="version"></span><span>等距圆柱投影　·　天气预演 48 h　·　规划值仅用于游戏</span></footer>
<script id="data" type="application/json">)html";
  payload(out, plan);
  out << R"html(</script>
<script>
'use strict'
const $=id=>document.getElementById(id), D=JSON.parse($('data').textContent), R=D.regions
const fmt=n=>n.toLocaleString('zh-CN',{maximumFractionDigits:2}), pct=n=>fmt(100*n)+'%', km=n=>fmt(n/1e6)+' km²'
const land='城区 郊区 乡居 商业 工业 公服 绿地 农业 交通 保护地 森林 湿地 草地 荒漠 冰川 水域 裸岩'.split(' ')
const colors='d46e60 e8986c edc486 df98ca 9a90dc 69d6ed 69d369 c6bd62 e2ddd0 305f56 347661 3b9896 74945d c29961 c7e1f0 143445 816d66'.split(' ').map(c=>'#'+c)
const demand='城市化 农业 工业 商业 住宅 绿地 保护'.split(' ')
const groups=['气候 寒冷 温和 炎热 干旱','地理 平原 高地 河谷 海岸','地质 基岩 沉积 沙地 冰成','农业生态 牧草 雨养 灌溉 边际',
 '聚落 农业 商贸 工业 稀疏','城市形态 紧凑 带状 分散 台地','产业 制造 物流 加工 低活动','风格 木构 砌体 院落 架高',
 '生态 林地 水系 旱地 保护','道路 干线 主干 集散 支路','楼高 低 中 高','基底 小 中 大','街区 小 中 大','密度 低 中 高','材料与屋顶 坡屋面 木材 明度'].map(s=>s.split(' '))
const crops='小麦 水稻 玉米 大麦 甘蔗 果树 蔬菜 茶 牧草 林木'.split(' ')
const types='超大城市 大城市 中等城市 小城市 城镇 小镇 村庄 小聚落 农庄'.split(' ')
const roles='住宅 工业 港口 资源 农业'.split(' ')
const reasons=['中心区可达性与服务需求','住宅服务范围','核心容量与可开发面积','密度逐级降低','公园配额与用地隔离','货运、水源、能源与地基安全','区域交通路权','低密度住户','土壤、气候、水源与邻近市场','栖息地与流域缓冲','地表覆盖']
const reasonIndex=[2,3,7,0,5,1,4,8,6,9]
const labels='区域分类 行政区 城市化 聚落密度 人口容量 土地用途 农业适宜度 作物潜力 工业区 公共绿地 全球干线 隧道 桥梁 住宅密度代理 建筑风格'.split(' ')
const index=v=>v.indexOf(Math.max(...v)), active=new Set([0,3,10])
const peak=[0,0,1,0,0,0,1,0,0,0,0,0,0,0]
const value=(r,k)=>({2:r.demand[0],3:r.population*1e6/r.area,4:r.capacity,6:r.agro,8:r.sums[4],9:r.sums[6],13:r.homes*1e6/r.area})[k]
for(const r of R){r.places=[];r.homes=0}
for(const p of D.places){R[p.region].places.push(p);R[p.region].homes+=p.homes}
for(const r of R){
 r.sums=Array(land.length).fill(0)
 for(const z of r.zones)r.sums[z[1]]+=z[2]
 for(const k of [3,4,8,9,13])peak[k]=Math.max(peak[k],value(r,k))
}
const cropColors=['#f1cd6c','#92d9db','#e68c52','#d7b781','#85b927','#eb8275','#6cd384','#117657','#cac688','#275e40']
const palette=['#6896b9','#70ae8c','#cba267','#b77d6a'], ramp=['#29434b','#365b5b','#38766b','#57a681','#a6ce86','#ebd87b']
const base=k=>k!==3 && (k<10 || k>12)
function paint(r,k){
 if(k===1)return 'hsl('+Number(r.admins[0].id.slice(-6))%360+' 32% 44%)'
 if(k===5)return colors[index(r.sums)]
 if(r.cover===0)return colors[15]
 if(r.cover===1)return colors[14]
 if(k===0 || k===14)return palette[index(r.groups[k===0?0:7])]
 if(k===7)return r.sums[7]?cropColors[index(r.crops)]:'#324d54'
 const ratio=value(r,k)/(peak[k]||1)
 return ramp[Math.min(5,Math.floor(Math.sqrt(ratio)*6))]
}
function swatch(c,t){return '<span><i style="background:'+c+'"></i>'+t+'</span>'}
function legend(k){
 if(k===0 || k===14 || k===7)return (k===7?cropColors:palette).map((c,i)=>swatch(c,(k===7?crops:groups[k===0?0:7].slice(1))[i])).join('')
 if(k===1)return '同一省级身份同色'
 if(k===5)return land.map((t,i)=>swatch(colors[i],t)).join('')
 if(k===3)return swatch('#fff0b7','聚落 · 人/km²')
 if(k===10)return swatch('#ffc477','高速 / 主干')+swatch('#b4ccda','区域道路')
 if(k===11)return swatch('#d68cff','含隧道的走廊')
 if(k===12)return swatch('#5fe9ff','含桥梁的走廊')+swatch('#47aab6','待勘测桥位')
 return labels[k]+'　0 '+ramp.map(c=>swatch(c,'')).join('')+' '+([8,9].includes(k)?km(peak[k]):k===4?fmt(peak[k])+' 人':k===13?fmt(peak[k])+' 户/km²':'100%')
}
const map=$('map'), paths=R.map((r,i)=>'<path data-i="'+i+'" d="'+r.path+'" stroke="#132e3a" stroke-width=".4"/>')
$('cells').innerHTML=paths.join('')
const cells=[...$('cells').children]
const rgb=new Map()
const ctx=document.createElement('canvas').getContext('2d')
function blend(r,keys){
 if(!keys.length)return r.cover===0?colors[15]:'#38535a'
 if(keys.length===1)return paint(r,keys[0])
 const result=[0,0,0]
 for(const k of keys){
   const c=paint(r,k)
   if(!rgb.has(c)){
     ctx.fillStyle=c
     const h=ctx.fillStyle
     rgb.set(c,[1,3,5].map(n=>parseInt(h.slice(n,n+2),16)))
   }
   rgb.get(c).forEach((x,i)=>result[i]+=x)
 }
 return 'rgb('+result.map(n=>Math.round(n/keys.length)).join(',')+')'
}
$('dots').innerHTML=D.places.map(r=>'<circle cx="'+r.xy[0]+'" cy="'+r.xy[1]+'" r="'+(r.parent==='0'?1+6*Math.pow(value(R[r.region],3)/peak[3],.35):1)+'" fill="#fff0b7" stroke="#75523d"/>').join('')
function draw(){
 const keys=[...active], layers=keys.filter(base)
 cells.forEach((el,i)=>{
   const r=R[i]
   el.style.fill=blend(r,layers)
 })
 $('dots').style.display=active.has(3)?'':'none'
 let roads=''
 for(const k of [10,12,11])if(active.has(k)){
  for(const e of D.routes){
   if(k===11&&!e.tunnels || k===12&&!e.bridges&&!e.candidate)continue
   const c=k===11?'#d68cff':k===12?e.bridges?'#5fe9ff':'#47aab6':e.class<2?'#ffc477':'#b4ccda'
   for(const x of (Math.abs(R[e.a].xy[0]-R[e.b].xy[0])>900?[-1800,0,1800]:[0])) roads+='<path transform="translate('+x+')" d="'+e.path+'" stroke="'+c+'" stroke-width="'+(k===11?2:k===12?4:e.class<2?1.65:.75)+'" fill="none"/>'
  }
 }
 $('routes').innerHTML=roads
 $('legend').innerHTML=keys.map(legend).join('　')
}
labels.forEach((s,i)=>{
 const l=document.createElement('label'), b=document.createElement('input')
 b.type='checkbox';b.checked=active.has(i)
 b.onchange=()=>{if(b.checked)active.add(i);else active.delete(i);draw()}
 l.append(b,s);$('layers').append(l)
})
$('clear').onclick=()=>{active.clear();document.querySelectorAll('input[type=checkbox]').forEach(b=>b.checked=false);draw()}
$('stats').textContent=R.length+' 个区域　'+D.places.length+' 处聚落　'+fmt(D.residents)+' 人　'+D.routes.length+' 条走廊'
$('version').textContent='种子 '+D.seed+'　L'+D.level+'　规划 '+D.plan
const safe=s=>String(s).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;')
const table=a=>'<dl>'+a.map(([t,v])=>'<dt>'+t+'</dt><dd>'+v+'</dd>').join('')+'</dl>'
const detail=(t,v,open=false)=>'<details '+(open?'open':'')+'><summary>'+t+'</summary>'+v+'</details>'
const series=(names,v)=>names.map((s,i)=>s+' '+pct(v[i])).join('　')
const obs='纬度° 经度° 海拔m 坡度 曲率/m 气温°C 降雨mm/日 湿度 季节性 风速m/s 流量m³/s 河流 海岸 水源 土壤水分 养分 土层m 排水 植被 资源 保护 洪涝 可达性 地质风险 夏雨 冬雨 蒸散mm/日 密度人/ha 供水L/人日 供电W/人 排水mm/h'.split(' ')
function select(i){
 const r=R[i], s=r.sums, links=D.routes.filter(e=>e.a===i||e.b===i)
 $('focus').setAttribute('d',r.path)
 const extent=Math.max(...r.zones.flatMap(z=>z.slice(4).map(Math.abs)))*1.02
 const veto={ocean:'海洋',ice:'冰盖',habitat:'生态保护',slope:'陡坡',flood:'洪灾风险'}[r.exclude]
 const info=r.center?'中心 '+r.center:veto?'禁建 · '+veto:'未分配中心'
 $('panel').innerHTML='<small>区域画像　/　'+i+'</small><div class="row"><h2>'+safe(r.style==='Auto'?'自动识别':r.style)+' · '+r.tile+'</h2><strong>置信 '+pct(r.confidence)+'</strong></div>'+
 '<code>ID '+r.id+'<br>'+info+'</code>'+table([['分配人口',fmt(r.population)],['人口容量',fmt(r.capacity)],['可建适宜度',pct(r.score)],['农业适宜度',pct(r.agro)]])+
 detail('规划用地　'+km(r.area),'<div class="row"><button id="all">全域</button><button id="core">中心放大</button><button id="zin">＋</button><button id="zout">−</button></div>'+
 '<svg id="zones">'+r.zones.map((z,n)=>'<polygon data-z="'+n+'" fill="'+colors[z[1]]+'" points="'+z.slice(4).join(' ')+'"/>').join('')+'</svg><div id="zoneInfo"></div>'+
 '<div id="bars">'+s.map((v,n)=>'<div style="width:'+100*v/r.area+'%;background:'+colors[n]+'"></div>').join('')+'</div>'+
 table(s.map((v,n)=>[swatch(colors[n],land[n]),km(v),v]).filter(t=>t[2])),true)+
 detail('选址与约束','<p>'+series(['地形','水源','气候','资源','可达','保护扣分'],r.terms)+'</p>'+
 '<p>作物候选 · '+series(crops,r.crops)+'</p><p>产业 · 水源 '+pct(r.observations[13])+'，交通 '+pct(r.observations[22])+'，地质风险 '+pct(r.observations[23])+'</p>'+
 '<p>建筑 · '+series(groups[7].slice(1),r.groups[7])+'</p>',true)+
 detail('聚落与住宅代理　'+r.places.length,r.places.map(p=>'<p><strong>'+types[p.type]+' · '+roles[p.role]+'</strong><br><code>'+p.id+'</code><br>'+fmt(p.residents)+' 人 · '+fmt(p.jobs)+' 岗位 · '+fmt(p.homes)+' 户'+(p.parent==='0'?'':'<br>上级 <code>'+p.parent+'</code>')+'</p>').join(''))+
 detail('发展倾向与四级继承','<p>'+series(demand,r.demand)+'</p>'+r.admins.map((a,n)=>'<p><strong>'+['省域','地市','区县','功能区'][n]+' · '+safe(a.name)+'</strong>　'+a.tile+'　权重 '+pct(a.weight)+'<br><code>'+a.id+'</code><br>'+series(demand,a.demand)+'</p>').join(''))+
 detail('分类与形态权重',groups.map(([t,...names],j)=>'<p><strong>'+t+'</strong><br>'+series(names,r.groups[j])+'</p>').join(''))+
 detail('环境与基础设施',table([['地表',['海洋','冰盖','湿地','森林','草地','裸地'][r.cover]],['土类',['砂','黏','壤','岩','冻','有机'][r.soil]],['流域',r.basin],['下游格',r.receiver],...obs.map((t,n)=>[t,n===4?r.observations[n].toExponential(3):fmt(r.observations[n])])]))+
 detail('连接走廊　'+links.length,links.map(e=>'<p><code>'+e.id+'</code><br>至 '+(e.a===i?e.b:e.a)+' 格 · '+fmt(e.km)+' km · 桥 '+e.bridges+' · 隧 '+e.tunnels+'</p>').join(''))+
 '<p class="muted">'+safe(r.source)+' · '+r.year+'<br>画像 v'+r.version+'　行政模型 v'+r.policy+'</p>'
 const svg=$('zones')
 let size=extent
 function zoom(x){size=Math.max(extent/1e5,Math.min(extent,x));svg.setAttribute('viewBox',[-size,-size,2*size,2*size].join(' '))}
 function show(n){
  const z=r.zones[n]
  $('zoneInfo').innerHTML=swatch(colors[z[1]],land[z[1]])+' · '+km(z[2])+'<br><code>'+z[0]+'</code><br><span title="'+safe(z[3]).replaceAll('"','&quot;')+'">'+reasons[reasonIndex[z[1]]??10]+'</span>'
 }
 $('all').onclick=()=>zoom(extent)
 $('core').onclick=()=>zoom(1.4*Math.max(...r.zones[0].slice(4).map(Math.abs)))
 $('zin').onclick=()=>zoom(size/2);$('zout').onclick=()=>zoom(size*2)
 svg.onpointerover=e=>{if(e.target.dataset.z!==undefined)show(+e.target.dataset.z)}
 show(0);zoom(extent);$('panel').scrollTop=0
}
let x=0,y=0,k=1,drag
function move(a,b,z){
 k=Math.max(1,Math.min(48,z))
 x=Math.min(0,Math.max(1800*(1-k),a));y=Math.min(0,Math.max(900*(1-k),b))
 $('viewport').setAttribute('transform','translate('+x+' '+y+') scale('+k+')')
}
function zoom(f,a=900,b=450){
 const n=Math.max(1,Math.min(48,k*f))
 move(a+(x-a)*n/k,b+(y-b)*n/k,n)
}
const pos=e=>new DOMPoint(e.clientX,e.clientY).matrixTransform(map.getScreenCTM().inverse())
map.onwheel=e=>{e.preventDefault();const p=pos(e);zoom(e.deltaY>0?.8:1.25,p.x,p.y)}
map.onpointerdown=e=>{drag={p:pos(e),x,y,i:e.target.dataset.i};map.setPointerCapture(e.pointerId)}
map.onpointermove=e=>{
 if(!drag){const i=e.target.dataset.i;if(i!==undefined)$('hover').textContent='格 '+i+'　'+R[i].tile+'　'+fmt(R[i].population)+' 人　'+land[index(R[i].sums)];return}
 const p=pos(e);move(drag.x+p.x-drag.p.x,drag.y+p.y-drag.p.y,k)
}
map.onpointerup=e=>{if(drag && drag.i!==undefined && Math.hypot(x-drag.x,y-drag.y)<3)select(+drag.i);drag=null}
map.onpointercancel=()=>{drag=null}
$('reset').onclick=()=>move(0,0,1);$('plus').onclick=()=>zoom(1.5);$('minus').onclick=()=>zoom(.66)
document.querySelector('form').onsubmit=e=>{
 e.preventDefault()
 locate($('query').value.trim())
}
function locate(q){
 const i=R.findIndex((r,n)=>[r.tile,r.id,r.center,String(n)].includes(q)||r.places.some(p=>p.id===q))
 if(i<0){$('hover').textContent='未找到该格号、区块地址或 ID';return}
 select(i);move(900-R[i].xy[0]*5,450-R[i].xy[1]*5,5)
}
draw();select(R.reduce((i,r,j)=>r.population>R[i].population?j:i,0))
if(location.hash) locate(location.hash.slice(1))
</script></html>)html";
  if (!out)
    throw std::runtime_error("atlas write failed");
}
} // namespace omg::city
