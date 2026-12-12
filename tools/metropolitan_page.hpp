#pragma once
#include <string_view>

namespace omg::city::metro {
// Standalone page: no server, remote scripts, fonts, tile providers or CDN.
inline constexpr std::string_view pageHead = R"HTML(<!doctype html>
<html lang="zh-CN">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>OMG 都市图集</title>
<style>
*{box-sizing:border-box}
:root{--ink:#193d3b;--dark:#104744;--muted:#56706d;--line:#d9e1dd;--paper:#fffefa;
--font:Inter,"Noto Sans CJK SC","Microsoft YaHei",sans-serif}
body{margin:0;background:var(--paper);color:var(--ink);font:14px/1.55 var(--font);font-variant-numeric:tabular-nums}
header,nav,.tools,.pair,.mark,.facts,.topline,.files,.key{display:flex;align-items:center}
header{height:66px;justify-content:space-between;padding:0 25px;border-bottom:1px solid var(--line)}
.mark{gap:11px;font-weight:750;font-size:16px;letter-spacing:.06em}
.mark b{letter-spacing:.12em}
.mark small{margin-left:12px;padding-left:22px;border-left:1px solid var(--line);font:12px monospace;letter-spacing:0;color:var(--muted)}
a{color:var(--dark);text-decoration:none;font-size:12px;padding:5px 2px}
a:hover{text-decoration:underline}
.files{gap:16px}
main{height:calc(100dvh - 66px);display:grid;grid-template-columns:minmax(0,1fr) 347px}
.map{position:relative;overflow:hidden;background-color:#edf1eb;
background-image:radial-gradient(#bacbc8 .7px,transparent .8px);background-size:18px 18px}
canvas{display:block;width:100%;height:100%;touch-action:none;cursor:grab}
canvas:active{cursor:grabbing}
canvas:focus-visible{outline:2px solid #116d5e;outline-offset:-3px}
nav,.tools,.legend,.zoom,.readout{position:absolute;background:var(--paper);border:1px solid #d2dad5;
box-shadow:0 2px 6px #122d2420;border-radius:8px}
nav{top:18px;left:18px;max-width:calc(100% - 36px);padding:4px;overflow:auto;white-space:nowrap}
button,select{font:inherit;cursor:pointer;color:var(--ink)}
button{font-size:13px;background:none;border:none;font-weight:550;padding:8px 12px;border-radius:5px}
button:hover{background:#e8efeb}
button[aria-pressed=true]{background:var(--dark);color:white;font-weight:700}
.tools{top:79px;left:18px;gap:6px;padding:7px 10px;flex-wrap:wrap;max-width:calc(100% - 36px);font-size:12px}
.tools[hidden]{display:none}
input{accent-color:var(--dark);vertical-align:middle;margin-block:0}
.legend{left:18px;bottom:18px;max-width:min(290px,calc(100% - 105px));padding:11px 13px;font-size:12px}
summary{list-style:none;cursor:pointer;font-weight:650}
summary::after{content:"+";float:right;color:var(--muted);padding-left:14px}
details[open]>summary::after{content:"−"}
summary::-webkit-details-marker{display:none}
.keys{margin-top:10px;display:grid;grid-template-columns:repeat(2,minmax(90px,1fr));gap:5px 14px}
.key{gap:7px;white-space:nowrap}
.key i{display:block;width:13px;height:10px;flex:none;border-radius:2px}
.legend p{font-size:11px;margin:7px 0 0;color:var(--muted)}
.zoom{right:18px;top:83px;display:grid;padding:3px}
.zoom button{width:36px;height:35px;padding:0;font:23px/1 sans-serif}
.zoom svg{display:block;margin:auto}
.north{position:absolute;right:26px;top:218px;text-align:center;font:bold 12px Arial;color:#153e39;text-shadow:0 1px #fff;pointer-events:none}
.north svg{display:block}
.scale{position:absolute;right:19px;bottom:15px;text-align:right;padding:4px 7px;font-size:12px;color:#173e3a;background:#fffefad9;border-radius:4px;pointer-events:none}
.scale div{margin-top:2px;border:solid #1e4945;border-width:0 2px 2px;height:6px}
.readout{pointer-events:none;max-width:225px;padding:8px 11px;font-size:12px;white-space:pre-line;background:#143734ed;color:white;border:0}
aside{min-width:0;overflow:auto;border-left:1px solid var(--line);padding:25px 24px}
small,.muted{font-size:12px;color:var(--muted)}
.tag{border-radius:4px;background:#e9f1ec;padding:4px 8px;color:#246153;font-weight:600;font-size:11px}
.topline,.pair,.facts{justify-content:space-between;gap:10px}
h1{font-size:24px;line-height:1.4;letter-spacing:.025em;margin:8px 0 5px}
p{margin:0}
section{padding-top:18px;margin-top:18px;border-top:1px solid var(--line)}
.hero{font:600 38px/1.1 Arial,sans-serif;letter-spacing:-.035em;margin:8px 0;color:var(--dark)}
.hero small{font:16px var(--font);letter-spacing:0}
.facts{align-items:start;margin:16px 0 4px}
.facts strong{font:600 21px/1.6 Arial,sans-serif;display:block}
.pair{font-size:13px;margin-top:7px}
.pair span{color:var(--muted)}
.pair b{font-weight:620}
.strip{height:5px;background:#ebefec;margin:9px 0;position:relative}
.strip i{position:absolute;height:100%}
table{width:100%;font-size:13px;border-spacing:0;text-align:right;line-height:1.9}
th{font-size:12px;font-weight:400;color:var(--muted)}
th:first-child,td:first-child{text-align:left;color:var(--muted)}
td:last-child{font-weight:650}
select{width:100%;margin:8px 0 4px;padding:7px 10px;border:1px solid #bdceca;border-radius:6px;background:white;font-weight:650}
aside details{padding-top:12px;margin-top:12px;border-top:1px solid var(--line)}
aside details p{margin:8px 0}
#identity{overflow-wrap:anywhere}
#launch{background:#edf3ef;border-radius:6px;padding:5px 10px 9px;margin:6px 0 10px}
#launch button{padding:3px 5px;font-size:12px;text-decoration:underline}
#command{display:block;overflow-wrap:anywhere;user-select:all;font:12px/1.5 monospace}
@media(max-width:1100px){
 main{grid-template-columns:minmax(0,1fr) 304px}aside{padding:20px}nav button{padding:8px}
 .files{gap:9px}.keys{gap:4px 8px}
}
@media(max-height:680px),(max-width:850px){
 .legend[open]{max-height:44%;overflow:auto}.north{display:none}
}
@media(max-width:850px){
 .mark small,.files span{display:none}header{height:54px;padding:0 13px}.mark{font-size:14px;gap:7px}
 main{height:auto;display:flex;flex-direction:column}.map{height:max(448px,65dvh)}
 aside{border-left:0;border-top:1px solid var(--line)}.legend{left:10px;bottom:10px}
 nav{top:10px;left:10px;max-width:calc(100% - 20px)}.zoom{right:10px;top:111px}
 .tools{top:62px;left:10px;max-width:calc(100% - 20px)}.scale{right:10px;bottom:10px}
}
@media(max-width:540px){.files a:nth-child(n+3){display:none}}
@media(max-width:460px){
 nav{display:grid;grid-template-columns:repeat(12,minmax(0,1fr));width:calc(100% - 20px)}
 nav button{grid-column:span 3;padding:8px 1px}
 nav button:nth-child(n+5){grid-column:span 4}
 .tools{top:96px;display:grid;grid-template-columns:1fr 1fr}
 .tools label{white-space:nowrap}
 .tools:not([hidden])~.zoom{top:162px}
}
</style>
<header>
  <div class="mark">
    <svg width="32" height="32" viewBox="0 0 32 32" aria-hidden="true">
      <rect width="32" height="32" fill="#104744" rx="8"/>
      <path d="M4 23L12 8L22 11L28 5M4 13L17 18L28 14M12 28L18 17L23 27" stroke="#fffcf0" stroke-width="2" fill="none"/>
      <circle cx="17" cy="18" r="4" fill="#ffb273" stroke="#104744" stroke-width="1.6"/>
    </svg>
    <b>OMG</b> 都市图集 <small id="meta"></small>
  </div>
  <div class="files"><span class="muted">导出数据</span><a href="summary.json" download>总表 JSON ↓</a>
    <a href="districts.csv" download>城区 CSV ↓</a><a href="centers.csv" download>中心 CSV ↓</a><a href="boundaries.csv" download>边界 CSV ↓</a></div>
</header>
<main>
  <div class="map">
    <canvas tabindex="0" id="map" aria-label="都市图集。点击选区，拖动或方向键平移，加减键缩放，Home 键显示完整范围"></canvas>
    <nav aria-label="图层" id="layers"></nav>
    <div class="tools" id="measure" hidden>
      <label><input type="radio" name="measure" value="0" checked>建筑数</label>
      <label><input type="radio" name="measure" value="1">覆盖率</label>
      <label><input type="radio" name="measure" value="2">规划强度</label>
      <label><input type="radio" name="measure" value="3">平均楼高</label>
    </div>
    <div class="tools" id="overlays" hidden>
      <label><input type="checkbox" value="2">公交走廊</label>
      <label><input type="checkbox" value="4" checked>轨道预留</label>
      <label><input type="checkbox" value="8">货运通道</label>
      <label><input type="checkbox" value="32">机耕道</label>
    </div>
    <div class="zoom">
      <button id="plus" aria-label="放大">+</button><button id="minus" aria-label="缩小">−</button>
      <button id="home" title="完整范围" aria-label="完整范围">
        <svg width="18" height="18" viewBox="0 0 18 18" fill="none" stroke="currentColor" stroke-width="2">
          <path d="M2 7V2H7M11 2H16V7M16 11V16H11M7 16H2V11"/></svg>
      </button>
    </div>
    <div class="north">N<svg width="26" height="31" viewBox="0 0 26 31"><path d="M13 1L23 27L13 21L3 27Z" stroke="#193d3b" fill="#fffefa"/><path d="M13 1L3 27L13 21Z" fill="#193d3b"/></svg></div>
    <div class="legend"><details id="legend" open><summary id="legendTitle"></summary><div id="legendBody"></div></details></div>
    <div class="scale"><span id="length"></span><div id="rule"></div></div>
    <div id="tip" class="readout" hidden></div>
  </div>
  <aside>
    <div class="topline"><span class="tag">程序生成样区</span><small id="place"></small></div>
    <h1 id="heading"></h1>
    <p class="muted">点击城区聚焦，滚轮缩放，Home 键返回全域。</p>
    <section id="areas"></section>
    <section>
      <label for="district"><b>人口与就业</b></label>
      <select id="district"><option value="-1">全域统计</option></select>
      <div id="launch" hidden>
        <div class="topline"><small id="launchLabel"></small><button id="copy">复制</button></div>
        <code id="command" tabindex="0"></code>
      </div>
      <div id="stats"></div>
      <details><summary>就业结构</summary><div id="jobs"></div></details>
    </section>
    <section id="network"></section>
    <details id="farm" hidden><summary>农林用地、运输与需水量</summary><div id="holdings"></div><div id="crops"></div>
      <a href="farm_routes.csv" download>从农田到市场的分段路线 CSV ↓</a></details>
    <section id="seams"></section>
    <section id="regional" hidden></section>
    <a href="core_lots.csv" download>核心街坊地块 CSV ↓</a>
    <details><summary>统计口径与生成记录</summary>
      <p class="muted">本图取自 OMG 生成的行星。地名表示规模或风格参考，图上位置和人口分布由引擎生成。面积由引擎按球面计算，屏幕坐标仅用于显示。</p>
      <p class="muted">主城区计入桥梁接通的街廓，卫星和外围组团单独规划。海岸图保留行政范围外的海域采样。人口与就业按容量分配，尚未开展逐人模拟。</p>
      <p id="identity" class="muted"></p>
    </details>
  </aside>
</main>
<noscript>请启用 JavaScript 查看地图，或下载 CSV 表格。</noscript>
<script id="plan" type="application/json">)HTML";

inline constexpr std::string_view pageTail = R"HTML(</script>
<script>
'use strict';
const el=id=>document.getElementById(id);
const data=JSON.parse(el('plan').textContent);
el('plan').remove();
const S=data.summary,A=S.area_km2,N=S.counts,C=S.continuity;
const {nodes,blocks,cells,districts,roads,centers}=data;
const studies={guangzhou:'广州级沿江都市',river:'沿江多中心城市',coast:'沿海大型城市',
  mountain:'山地边缘城市',satellites:'都市与卫星城',farms:'都市与农业腹地',xiangzhou:'香洲式滨海城区',shenzhen:'深圳级滨海都市',
  zhuhai:'珠海全市尺度',jinwan:'金湾式滨海城区',doumen:'斗门式河网城区',
  guilin:'桂林式山水城区',liuzhou:'柳州式沿江工业城市',nanning:'南宁式河谷城市'};
const roles=['中央商务区','历史城区','高密住宅','中密住宅','低密住宅','商业区','工业区','物流区',
  '教育区','医疗区','行政服务区','滨水区','生态区','交通枢纽','卫星城','乡村聚落','农业区'];
const districtsInk=['#b73f43','#b48457','#dd7a52','#efaf71','#f2d1a1','#bd6e95','#9585b6','#6b6196',
  '#748eb4','#db96a2','#98afc6','#42aea4','#69ad71','#696e8e','#d9a442','#c0926d','#a5bb69'];
const terrain=['自然用地','海域','河流','湿地','山地','保护区'];
const earth=['#c9d9bf','#8ebccc','#64aac2','#7db5a0','#87a389','#93b882'];
const patterns=['范围外','自然用地','农田','主城区','卫星城','村庄','农场','产业园','物流枢纽'];
const land=['','#c9d9bf','#dbd08c','#7d9392','#e49857','#bb8257','#a5b165','#9d85b6','#67649a'];
const rural=['','耕地','园地','林地'],ruralInk=['','#e5c96d','#8cb647','#32765b'];
const ref=S.rural_reference;
const spaces=['一般街廓','中央公园','城区公园','社区公园','邻里绿地','滨水公园','绿色廊道','公共广场','体育设施'];
const parks=['#e2e4d5','#106542','#409259','#82bc70','#b5cc7b','#188c96','#6ab4a1','#d38959','#5678b5'];
const roadNames=['都市快速路','城市快速路','主干道','次干道','集散路','支路','住宅街道','匝道','桥梁','隧道','公交走廊','轨道预留','货运通道','机耕道'];
const roadInk=['#a4382b','#d87439','#a3823c','#5b7367','#81988e','#a6b1a6','#bcc2b7','#c8683b','#156684','#62577c','#046851','#a82577','#5331a1','#866239'];
const streetWidth=[2.7,2.1,1.45,1.15,.84,.68,.55,1.34,2.65,2.1,2,1.95,1.95,.95];
const uses=['住宅','商业','工业','公共服务','农业','混合用途'];
const sector=['商业','工业','公共服务','交通','农业'];
const layerNames=['城区分区','建筑密度','道路层级','人口','就业','公共空间','城乡腹地'];
const fmt=(n,k=0)=>n.toLocaleString('zh-CN',{minimumFractionDigits:k,maximumFractionDigits:k});
const pct=x=>fmt(x*100,1)+'%';
const pair=(a,b)=>'<div class="pair"><span>'+a+'</span><b>'+b+'</b></div>';
const dName=i=>roles[districts[i].role]+' · '+String(i+1).padStart(2,'0');
const canvas=el('map'), ctx=canvas.getContext('2d'), select=el('district');
let layer=0, selected=-1;
el('heading').textContent=studies[S.study]||'全球聚落 · 区域 '+S.region;
el('meta').textContent='SEED '+S.seed+'   /   REGION '+S.region;
el('place').textContent=S.identity+'  ·  v'+S.generator;
const sources={model:'模型推算',reference:'参考值',user:'自定义'};
el('areas').innerHTML='<b>模型建成区</b><div class="hero">'+fmt(A.built,2)+' <small>km²</small></div>'+
  '<div class="strip"><i style="background:#9cbba4;width:'+pct(A.development/A.jurisdiction)+'"></i>'+
  '<i style="background:#206759;width:'+pct(A.built/A.jurisdiction)+'"></i></div>'+
  '<table><tr><th>面积 · km²</th><th>规划目标</th><th>球面实算</th></tr>'+
  [['built','建成区'],['development','开发边界内'],['jurisdiction','行政范围']].map(([key,title])=>
    '<tr><td>'+title+'<br><small>'+sources[S.budget_source[key]]+'</small></td><td>'+fmt(S.budget_km2[key],2)+'</td><td>'+fmt(A[key],2)+'</td></tr>').join('')+'</table>'+
  '<div class="facts">'+[['城区',N.districts],['次中心',N.secondary_centers],['街廓',N.blocks]].map(
    ([title,n])=>'<div><small>'+title+'</small><strong>'+fmt(n)+'</strong></div>').join('')+'</div>';
if(S.initial_target_km2>S.budget_km2.built+1e-6)el('areas').insertAdjacentHTML('beforeend',
  '<p class="muted">初始需求为 '+fmt(S.initial_target_km2,2)+' km²，已按可达的建设用地调整。</p>');
if(S.reference_urban_percent!=null)el('areas').insertAdjacentHTML('beforeend',
  '<p class="muted">2025 年末常住人口 '+fmt(S.reference_population/1e4,2)+' 万，城镇化率 '+fmt(S.reference_urban_percent,2)+'%。'+
  (S.study==='shenzhen'?'土地和建成区范围不含深汕。面积与人口各自取自独立来源。':
   S.study==='guangzhou'?'建成区基准截至 2025 年 10 月 31 日。':
   (S.study==='zhuhai'?'全市含三区，开发边界取自总体规划。':'与珠海全市分别生成，开发面积由模型推算。')+
   '建成面积由模型推算。')+'城镇化率反映人口构成。</p>');
else if(S.reference_population)el('areas').insertAdjacentHTML('beforeend',
  '<p class="muted">2024 年市区口径，按城建统计人口和建成区校准。不含辖县和县级市，开发面积由模型推算。</p>');
el('network').innerHTML='<b>连续性分析</b>'+
  pair('含桥连通主城',fmt(A.main,2)+' km²')+pair('最大陆地连片',fmt(A.largest_dry,2)+' km²')+
  pair('陆地连片数',fmt(C.dry_components))+pair('接桥后连片数',fmt(C.main_components))+
  pair('道路连通分量',fmt(C.road_components))+pair('未接入中心',fmt(C.unreachable_centers))+
  pair('跨行星分块路段',fmt(C.cross_tile_edges))+pair('路网总长',fmt(C.road_length_km,1)+' km')+
  pair('农业用地',fmt(A.farmland,2)+' km²')+pair('林地',fmt(A.woodland,2)+' km²')+
  pair('河道与湿地',fmt(A.water,2)+' km²');
if(A.woodland||A.farmland||ref.year){
  el('farm').hidden=false;
  const scope=ref.basis==='survey'?ref.year+' 年国土调查':
    ref.basis==='protection_and_orchards'?'按 '+ref.year+' 年播种面积分配全市耕地保有量，园地仅计年末果园、茶园':'按气候、地形与农业需求推算';
  el('holdings').innerHTML='<p class="muted">'+scope+'。没有参考值的林地由生境推算。面积按整块地统计。</p>'+
    '<table><tr><th>用地 · km²</th><th>参考</th><th>球面实算</th></tr>'+
    [['cropland','耕地'],['garden','园地'],['woodland','林地']].filter(([key])=>ref.year||key==='woodland').map(([key,title])=>{
      const target=ref[key+'_km2'];
      return '<tr><td>'+title+'</td><td>'+(target==null?'—':fmt(target,2))+'</td><td>'+fmt(A[key],2)+'</td></tr>';
    }).join('')+'</table>';
}
if(S.crops.length){
  el('farm').hidden=false;
  const cropNames={wheat:'小麦',rice:'水稻',maize:'玉米',barley:'大麦',sugarcane:'甘蔗',fruit:'果树',vegetables:'蔬菜',tea:'茶树',forage:'牧草',timber:'用材林'};
  el('crops').innerHTML=pair('扣除田埂与道路',fmt(S.crops.reduce((sum,c)=>sum+c.planted_km2,0),2)+' km²')+
    pair('机耕道',fmt(C.farm_track_km,1)+' km')+
    pair('已接入市场的耕作单元',fmt(C.farm_haul_m.contacts))+
    pair('未接入市场',fmt(C.unreachable_fields))+
    pair('到市场的路程 · P95',fmt(C.farm_haul_m.p95/1000,2)+' km')+
    pair('到市场的最远路程',fmt(C.farm_haul_m.maximum/1000,2)+' km')+
    '<p class="muted">从田间路口沿分配路线到服务点。95% 的耕作单元路程不超过 P95。道路层可以单独显示机耕道。</p>'+
    '<table><tr><th>作物</th><th>种植 km²</th><th>需灌溉 m³/日</th></tr>'+
    S.crops.map(c=>'<tr><td>'+cropNames[c.crop]+'</td><td>'+fmt(c.planted_km2,2)+'</td><td>'+fmt(c.irrigation_l_day/1000,0)+'</td></tr>').join('')+'</table>'+
    '<p class="muted">按作物日需水量扣除区域降雨，尚未核算实际供水。</p>';
}
el('seams').innerHTML='<b>街道两侧的变化</b><p class="muted">比较共用街边的相邻街坊。表格显示绝对差的第 95 百分位。楼高、容积率只比较两侧都有建筑的街坊。</p>'+
  '<table><tr><th>指标</th><th>同城区</th><th>跨城区</th></tr>'+
  [['density_delta','规划强度',3],['height_delta_m','均高（米）',1],['far_delta','容积率',2]].map(([key,title,digits])=>
    '<tr><td>'+title+'</td>'+['within_','district_'].map(prefix=>{
      const metric=C[prefix+key];return '<td>'+(metric.contacts?fmt(metric.p95,digits):'—')+'</td>';
    }).join('')+'</tr>').join('')+'</table>'+
  pair('跨区相邻街边',fmt(C.district_density_delta.contacts))+
  pair('不完整临街边界',fmt(C.incomplete_frontages));
const journey=S.external_route;
if(journey){
  el('regional').hidden=false;
  el('regional').innerHTML='<b>通往邻区的车行路线</b>'+
    pair('区域锚点至中心',fmt(S.core_offset_m,1)+' m')+pair('目的区域',fmt(journey.region))+pair('行驶距离',fmt(journey.meters/1000,1)+' km')+
    pair('无拥堵估时',fmt(journey.seconds/3600,2)+' 小时')+
    '<p class="muted">始于城内中心，沿实际街路和跨区走廊抵达相邻区域。层级间地址交接不计里程。</p>'+
    '<a href="access.csv" download>沿途路段 CSV ↓</a>';
}
el('identity').textContent='都市 ID '+S.metro_id+'　修订 '+S.revision+'　规划耗时 '+fmt(S.timing_ms.planning,1)+' ms';
districts.forEach((d,i)=>select.add(new Option(dName(i),String(i))));
// Fixed studies choose their own seed. A global export may have overrides
// that the summary cannot fully reconstruct. Keep the uint64 ID as text.
const fixed=S.study!=='global'&&!Object.values(S.budget_source).includes('user');
const prefix=fixed?'./build/release/omg_runtime --settlement metro-'+S.study+' ':'';
el('launchLabel').textContent=fixed?'在游戏中查看城区':'当前世界的城区参数';
el('copy').onclick=async()=>{
  const command=el('command'),text=command.textContent;
  try{
    await navigator.clipboard.writeText(text);
    if(command.textContent===text)el('copy').textContent='已复制';
  }catch{
    if(command.textContent!==text)return;
    getSelection().selectAllChildren(command);
    el('copy').textContent='按 Ctrl+C 复制';
  }
};
function stats(){
  select.value=String(selected);
  const d=districts[selected], t=d?d.totals:S.totals;
  el('launch').hidden=!d;
  el('command').textContent=d?prefix+'--district '+d.id:'';
  el('copy').textContent='复制';
  const deficit=(d||S.place_residents===t.residents&&S.place_jobs===t.jobs)?'':
    pair('未分配人口',fmt(S.place_residents-t.residents))+pair('未分配岗位',fmt(S.place_jobs-t.jobs));
  el('stats').innerHTML=(d?pair('城区面积',fmt(d.area,2)+' km²'):'')+deficit+
    pair('规划人口',fmt(t.residents))+pair('居住容量',fmt(t.resident_capacity))+
    pair('分配岗位',fmt(t.jobs))+pair('就业容量',fmt(t.job_capacity))+
    pair('规划建筑',fmt(t.buildings)+' 栋')+pair('公共空间',fmt(t.public_space_m2/1e6,2)+' km²');
  el('jobs').innerHTML='<p class="muted">分配岗位 / 岗位容量</p>'+
    t.sectors.map((v,i)=>pair(sector[i],fmt(v.assigned)+' / '+fmt(v.capacity))).join('');
}
stats();

// Use rounded rendering coordinates only for hit testing and screen placement.
// Block densities derive from the spherical area field, not projected pixels.
const perKm=(count,area)=>count*1e6/Math.max(area,1);
let measure=0;
const byBlock=b=>measure===0?perKm(b[5],b[4]):b[measure===1?6:measure===2?8:9];
const byCell=(c,id)=>perKm(c[id===3?15:16],c[12]);
function ramp(id){
  const a=(id===1?blocks.map(byBlock):cells.map(c=>byCell(c,id))).filter(x=>x>0).sort((a,b)=>a-b);
  const colors=id===1?['#f5e2bf','#efc181','#ea9559','#d3624d','#a73f4d','#672742']:
    id===3?['#dbeddb','#a8d6b6','#67b598','#3d957e','#16675c','#154748']:
    ['#e7e2f0','#c6bce2','#ac94cd','#935fb2','#77438d','#4e2c69'];
  const stops=[0];
  for(let i=1;i<colors.length;i++){
    const next=Math.floor(a[Math.floor(i*a.length/colors.length)]||0);
    if(next>stops.at(-1))stops.push(next);
  }
  return {colors,stops,color:x=>colors[stops.findLastIndex(v=>x>=v)]};
}
const ramps={1:ramp(1),3:ramp(3),4:ramp(4)};
const present=new Set(districts.map(d=>d.role));
const lines='<p>实线为行政边界，虚线为开发边界。</p>';
function legend(){
  const ramp=ramps[layer];
  const items=[], note=[];
  if(ramp){
    const label=v=>layer!==1||measure===0?fmt(v):measure===1?pct(v/1000):measure===2?fmt(v/1000,3):fmt(v)+' m';
    ramp.stops.forEach((v,i)=>items.push([ramp.colors[i],'≥ '+label(v)]));
    note.push(layer===1?['每平方千米规划建筑数，按街廓统计。','建筑基底占街廓总面积的比例。','按街廓显示规划开发强度。','街廓内规划建筑的平均高度，含屋顶。'][measure]:
      layer===3?'每平方千米分配人口，按邻里统计。':'每平方千米分配岗位，按邻里统计。');
  }else if(layer===0){
    roles.forEach((t,i)=>{if(present.has(i))items.push([districtsInk[i],t]);});
    note.push('双圈为主中心，实心点为次中心。');
  }else if(layer===2){
    roadNames.forEach((t,i)=>{if(i<10||checked(i===13?32:1<<(i-9)))items.push([roadInk[i],t]);});
    note.push('放大查看集散路、支路和住宅街道。');
  }else if(layer===5){
    spaces.forEach((t,i)=>items.push([parks[i],t]));
  }else{
    rural.forEach((t,i)=>{if(i&&cells.some(c=>c[17]===i))items.push([ruralInk[i],t]);});
    patterns.forEach((t,i)=>{if(i>2||i===2&&!ref.year)items.push([land[i],t]);});
    terrain.forEach((t,i)=>items.push([earth[i],t]));
    note.push('林地按用途着色。悬停可查看渐变的树冠覆盖度。');
  }
  el('legendTitle').textContent=layerNames[layer]+'图例';
  el('legendBody').innerHTML='<div class="keys">'+items.map(([color,t])=>'<div class="key"><i style="background:'+color+'"></i>'+t+'</div>').join('')+
    '</div>'+note.map(t=>'<p>'+t+'</p>').join('')+lines;
}
function checked(bit){
  return el('overlays').querySelector('input[value="'+bit+'"]').checked;
}
function setLayer(i){
  layer=i;
  Array.from(el('layers').children).forEach((b,j)=>b.setAttribute('aria-pressed',j===i));
  el('overlays').hidden=i!==2;
  el('measure').hidden=i!==1;
  legend();
  invalidate();
}
layerNames.forEach((t,i)=>{
  const button=document.createElement('button');
  button.textContent=t;
  button.onclick=()=>setLayer(i);
  el('layers').append(button);
});
el('overlays').onchange=()=>{legend();invalidate();};
el('measure').onchange=e=>{measure=Number(e.target.value);ramps[1]=ramp(1);legend();invalidate();};
if(innerWidth<850||innerHeight<680)el('legend').open=false;
let width,height,pixelRatio,scale,minScale,cx,cy,queued=false;
function bounds(edges,n=4){
  let l=Infinity,r=-Infinity,b=Infinity,t=-Infinity;
  for(const edge of edges)for(let i=0;i<n;i+=2){
    const x=edge[i],y=edge[i+1];
    l=Math.min(l,x);r=Math.max(r,x);b=Math.min(b,y);t=Math.max(t,y);
  }
  return {x:(l+r)/2,y:(b+t)/2,w:Math.max(1,r-l),h:Math.max(1,t-b)};
}
// Offshore samples can extend well beyond the jurisdiction.
const city=bounds(data.jurisdiction),extent=bounds(cells,8);
// Index each segment once. Keep its full bounds so long roads are visible
// even when both endpoints fall outside the requested view.
const streetTiles=new Map();
const tileSize=Math.max(extent.w,extent.h)/32;
for(const road of roads){
  const [x,y]=nodes[road[0]],[u,v]=nodes[road[1]];
  const key=Math.floor(x/tileSize)+','+Math.floor(y/tileSize);
  if(!streetTiles.has(key))streetTiles.set(key,{l:x,r:x,b:y,t:y,roads:[]});
  const tile=streetTiles.get(key);
  tile.l=Math.min(tile.l,x,u);tile.r=Math.max(tile.r,x,u);
  tile.b=Math.min(tile.b,y,v);tile.t=Math.max(tile.t,y,v);
  tile.roads.push(road);
}
const fit=b=>Math.max(.0001,Math.min((width-85)/b.w,(height-113)/b.h)*.93);
const reduced=matchMedia('(prefers-reduced-motion: reduce)');
let motion=null,overview,detail,settle;
function invalidate(){
  overview=detail=null;
  if(motion)motion.target=null;
  request();
}
function interrupt(){
  const target=motion?.target;
  if(target&&coverage(target.mid||target)>1)detail=target;
  motion=null;
}
function manual(){
  interrupt();
  // Coalesce wheel, drag and key repeats. Publish exact detail once at rest.
  clearTimeout(settle);
  settle=setTimeout(()=>{settle=null;request();},100);
  request();
}
function focus(i,instant=false){
  clearTimeout(settle);settle=null;
  selected=i;
  stats();
  const d=districts[i], b=d&&d.edge.length?bounds(d.edge):city;
  const zoom=Math.min(minScale*120,Math.max(minScale,fit(b)));
  const x=b.x,y=b.y+16/zoom;
  // Use the current displayed view, even when interrupting a previous flight.
  // A hyperbolic arc in (position, view radius) pulls back for distant moves.
  interrupt();
  const radius=Math.max(1,Math.min(width,height)/2),a=radius/scale,h=radius/zoom;
  const distance=instant?0:Math.acosh(1+((x-cx)**2+(y-cy)**2+(a-h)**2)/(2*a*h));
  if(reduced.matches||distance<.001){
    cx=x;cy=y;scale=zoom;
  }else{
    motion={cx,cy,scale,x,y,zoom,distance,duration:Math.min(1050,380+115*distance)};
  }
  request();
}
function advance(now){
  const m=motion;
  if(m.zoom>minScale)m.target??=closeup(m.x,m.y,m.zoom);
  m.start??=now;
  const t=(now-m.start)/m.duration;
  if(t>=1||reduced.matches){
    cx=m.x;cy=m.y;scale=m.zoom;detail=m.target;motion=null;
    return;
  }
  const u=t*t*(3-2*t),s=Math.sinh(m.distance);
  const a=m.scale*Math.sinh((1-u)*m.distance)/s,b=m.zoom*Math.sinh(u*m.distance)/s;
  const sum=a+b;
  cx=(m.cx*a+m.x*b)/sum;cy=(m.cy*a+m.y*b)/sum;
  scale=Math.max(minScale,sum);
  request();
}
function resize(){
  width=canvas.clientWidth;height=canvas.clientHeight;
  pixelRatio=Math.min(2,devicePixelRatio||1);
  canvas.width=Math.round(width*pixelRatio);canvas.height=Math.round(height*pixelRatio);
  scale=minScale=fit(city);
  invalidate();
  focus(selected,true);
}
// Bounded batches avoid quadratic tessellation of a city-wide compound
// path on CPU Canvas backends.
function batch(group){
  if(!group.length||group.at(-1).count===96)group.push({path:new Path2D(),count:0});
  const last=group.at(-1);last.count++;
  return last.path;
}
function pathFor(paths,color){
  if(!paths.has(color))paths.set(color,[]);
  return batch(paths.get(color));
}
function fill(ctx,scale,paths){
  ctx.lineWidth=.55/scale;
  for(const [color,group] of paths){
    ctx.fillStyle=ctx.strokeStyle=color;
    for(const {path} of group){ctx.fill(path);ctx.stroke(path);}
  }
}
function polygon(path,a,b,c,d,e,f,g,h){
  path.moveTo(a,b);path.lineTo(c,d);path.lineTo(e,f);path.lineTo(g,h);path.closePath();
}
function baseColor(c){
  const district=districts[c[8]],type=c[10];
  if(layer===6&&c[17])return ruralInk[c[17]];
  if(layer===6&&type>=2)return land[type];
  if(!district||type<3)return type===2&&layer===0?'#d1d7a4':earth[c[9]];
  if(layer===0)return districtsInk[district.role];
  if(layer===3||layer===4)return ramps[layer].color(byCell(c,layer));
  return '#e9e9dc';
}
// A single short segment can fit inside a dash. Trace connected outlines
// before stroking so dash phase survives neighborhood boundaries.
const outlines=new WeakMap();
function stroke(edges,color,size,dash=[]){
  if(!outlines.has(edges)){
    const from=new Map(),path=new Path2D();
    for(const edge of edges){
      const key=edge[0]+','+edge[1];
      if(!from.has(key))from.set(key,[]);
      from.get(key).push(edge);
    }
    for(const queue of from.values()){
      while(queue.length){
        let [x,y,u,v]=queue.pop();
        path.moveTo(x,y);
        path.lineTo(u,v);
        let next=from.get(u+','+v);
        while(next?.length){
          [x,y,u,v]=next.pop();
          path.lineTo(u,v);
          next=from.get(u+','+v);
        }
      }
    }
    outlines.set(edges,path);
  }
  ctx.lineWidth=size/scale;ctx.strokeStyle=color;
  ctx.setLineDash(dash.map(v=>v/scale));
  ctx.stroke(outlines.get(edges));ctx.setLineDash([]);
}
function labels(){
  const used=[],marked=new Set();
  ctx.font='600 12px "Noto Sans CJK SC",sans-serif';
  ctx.textBaseline='middle';
  for(const [x,y,role,d,secondary] of centers){
    const main=role===0, active=d===selected;
    if(!main&&!active&&!secondary&&scale<minScale*3)continue;
    const u=width/2+(x-cx)*scale,v=height/2+(cy-y)*scale;
    if(u<0||u>width||v<0||v>height)continue;
    const ink=active?'#91332c':'#133937';
    ctx.beginPath();ctx.arc(u,v,main?7:secondary||active?4.2:2.6,0,2*Math.PI);
    ctx.fillStyle=ink;ctx.fill();ctx.strokeStyle='white';ctx.lineWidth=1.6;ctx.stroke();
    if(main){ctx.beginPath();ctx.arc(u,v,3,0,2*Math.PI);ctx.fillStyle='white';ctx.fill();}
    if(!active&&!main&&(layer!==0||scale<minScale*2&&marked.has(role)))continue;
    const text=main?'主中心':roles[role],tw=ctx.measureText(text).width+12;
    const left=u+9,top=v-11;
    if(!active&&used.some(([l,t,w])=>Math.abs(top-t)<25&&l<left+tw+4&&left<l+w+4))continue;
    used.push([left,top,tw]);marked.add(role);
    ctx.fillStyle=main||active?ink:'#fffefae8';ctx.fillRect(left,top,tw,22);
    ctx.fillStyle=main||active?'white':ink;ctx.fillText(text,left+6,v);
  }
}
// The land and road layers are immutable until a legend option changes.
// Cache only the overview and the two ends of a flight, never a full city
// at street resolution. Bound each image even on large HiDPI displays.
function snapshot(cx,cy,scale,width,height,resolution=pixelRatio){
  const image=document.createElement('canvas');
  const ratio=Math.min(resolution,3072/width,3072/height);
  image.width=Math.ceil(width*ratio);image.height=Math.ceil(height*ratio);
  const ctx=image.getContext('2d');
  ctx.scale(ratio,ratio);
  const left=cx-width/(2*scale),right=cx+width/(2*scale),bottom=cy-height/(2*scale),top=cy+height/(2*scale);
  const visible=(x,y,u,v)=>Math.min(x,u)<=right&&Math.max(x,u)>=left&&Math.min(y,v)<=top&&Math.max(y,v)>=bottom;
  const onScreen=(a,b,c,d,e,f,g,h)=>Math.min(a,c,e,g)<=right&&Math.max(a,c,e,g)>=left&&
    Math.min(b,d,f,h)<=top&&Math.max(b,d,f,h)>=bottom;
  ctx.translate(width/2,height/2);ctx.scale(scale,-scale);ctx.translate(-cx,-cy);
  ctx.lineJoin='round';ctx.lineCap='round';
  const base=new Map();
  for(const c of cells){
    if(!onScreen(c[0],c[1],c[2],c[3],c[4],c[5],c[6],c[7]))continue;
    polygon(pathFor(base,baseColor(c)),c[0],c[1],c[2],c[3],c[4],c[5],c[6],c[7]);
  }
  fill(ctx,scale,base);
  if(layer===1||layer===5){
    const groups=new Map();
    for(const b of blocks){
      const a=nodes[b[0]],c=nodes[b[1]],e=nodes[b[2]],g=nodes[b[3]];
      if(!onScreen(a[0],a[1],c[0],c[1],e[0],e[1],g[0],g[1]))continue;
      const color=layer===1?ramps[1].color(byBlock(b)):parks[b[7]];
      polygon(pathFor(groups,color),a[0],a[1],c[0],c[1],e[0],e[1],g[0],g[1]);
    }
    fill(ctx,scale,groups);
  }
  const streets=Array.from({length:roadNames.length},()=>[]);
  const overlay=layer===2?[2,4,8].filter(checked):[];
  const tracks=layer===2?checked(32):layer===6&&scale>.03;
  const rank=layer===2?(scale>.05?6:scale>.021?4:3):(scale>.08?6:scale>.025?4:2);
  for(const tile of streetTiles.values()){
    if(!visible(tile.l,tile.b,tile.r,tile.t))continue;
    for(const [a,b,kind,flags] of tile.roads){
      if(kind>rank&&kind!==7&&!flags)continue;
      const [x,y]=nodes[a],[u,v]=nodes[b];
      if(!visible(x,y,u,v))continue;
      const add=i=>{const path=batch(streets[i]);path.moveTo(x,y);path.lineTo(u,v);};
      if(flags&32){if(tracks)add(13);continue;}
      if(kind<=rank||kind===7)add(kind);
      if(flags&1)add(8);
      if(flags&16)add(9);
      for(const bit of overlay)if(flags&bit)add(9+Math.log2(bit));
    }
  }
  for(const i of [13,6,5,4,3,2,7,1,0,9,8,10,11,12]){
    const network=layer===2;
    ctx.strokeStyle=network||i===13?roadInk[i]:i===8?'#305864cf':'#fffefacd';
    ctx.lineWidth=(network?streetWidth[i]:.5*streetWidth[i])/scale;
    if(i>=9&&i!==13)ctx.setLineDash([4/scale,3/scale]);
    for(const {path} of streets[i])ctx.stroke(path);
  }
  return {image,cx,cy,scale,width,height,ratio};
}
function closeup(x,y,zoom){
  // Pad the resting view for short pans and add an intermediate scale
  // for long flights. Dimensions are relative to the viewport, not zoom.
  const view=snapshot(x,y,zoom,width+2*Math.ceil(width/4),height+2*Math.ceil(height/4));
  if(zoom>minScale*12)view.mid=snapshot(x,y,zoom*.28,width*2,height*2,.8);
  return view;
}
function coverage(view){
  // Blend only when the entire viewport fits. A cropped preview would
  // otherwise put an abrupt step in street widths at the cache edge.
  const k=scale/view.scale;
  return Math.min((k*view.width-2*Math.abs(view.cx-cx)*scale)/width,
                  (k*view.height-2*Math.abs(view.cy-cy)*scale)/height);
}
function blit(view,opacity=1){
  const k=view.scale/scale;
  const x=view.width/2+(cx-view.cx)*view.scale-width*k/2;
  const y=view.height/2-(cy-view.cy)*view.scale-height*k/2;
  const r=view.ratio;
  ctx.globalAlpha=opacity;
  ctx.drawImage(view.image,x*r,y*r,width*k*r,height*k*r,0,0,width,height);
  ctx.globalAlpha=1;
}
function draw(now){
  queued=false;
  if(motion)advance(now);
  ctx.setTransform(pixelRatio,0,0,pixelRatio,0,0);
  ctx.clearRect(0,0,width,height);
  if(!motion&&!settle){
    if(scale===minScale)detail=null;
    else if(!detail||detail.scale!==scale||coverage(detail)<1)detail=closeup(cx,cy,scale);
  }
  const target=motion?.target;
  // Start at the most detailed opaque layer, skipping covered rasters.
  const views=[detail?.mid,detail,target?.mid,target];
  const first=views.findLastIndex(v=>v&&coverage(v)>=(motion||settle?1.25:1));
  if(first<0){
    overview??=snapshot(extent.x,extent.y,minScale,extent.w*minScale+8,extent.h*minScale+8,2);
    blit(overview);
  }
  for(let i=Math.max(0,first);i<views.length;i++){
    const view=views[i];
    if(!view)continue;
    const opacity=i===first?1:Math.min(1,(coverage(view)-1)*4);
    if(opacity>0)blit(view,opacity);
  }
  // Outlines, labels, scale and hit tests always use the live projection.
  ctx.save();ctx.translate(width/2,height/2);ctx.scale(scale,-scale);ctx.translate(-cx,-cy);
  ctx.lineJoin='round';ctx.lineCap='round';
  if(layer===0||scale>=minScale*1.8)for(const d of districts)stroke(d.edge,'#344b503d',.9);
  stroke(data.development,'#203e3c',1.25,[4,4]);
  stroke(data.jurisdiction,'#4d7165',1.4);
  if(selected>=0){stroke(districts[selected].edge,'white',4);stroke(districts[selected].edge,'#273e3c',2);}
  ctx.restore();
  labels();
  const max=(width<520?55:100)/scale,baseUnit=10**Math.floor(Math.log10(max));
  const unit=[5,2,1].find(v=>v*baseUnit<=max)*baseUnit;
  el('length').textContent=unit>=1000?fmt(unit/1000)+' km':fmt(unit,unit<1?1:0)+' m';
  el('rule').style.width=unit*scale+'px';
}
function request(){
  el('tip').hidden=true;
  if(!queued){queued=true;requestAnimationFrame(draw);}
}
function zoom(factor,dx=0,dy=0){
  const next=Math.max(minScale,Math.min(minScale*120,scale*factor));
  const diff=1/scale-1/next;
  cx+=dx*diff;cy-=dy*diff;scale=next;
  manual();
}
function hit(x,y,quad){
  for(let i=0;i<8;i+=2){
    const j=(i+2)%8;
    if((quad[j]-quad[i])*(y-quad[i+1])-(quad[j+1]-quad[i+1])*(x-quad[i])<0)return false;
  }
  return true;
}
function pick(e){
  const x=cx+(e.offsetX-width/2)/scale,y=cy-(e.offsetY-height/2)/scale;
  const cell=cells.find(c=>hit(x,y,c));
  if(!cell)return null;
  const id=cell[8], title=id>=0?dName(id):rural[cell[17]]||(cell[10]===2?'农田':terrain[cell[9]]);
  let text=title+' · '+(cell[10]===0?'行政范围外':cell[11]?'开发边界内':'开发边界外');
  if(cell[10]===1)text+='\n'+terrain[cell[9]]+' · 林冠覆盖 '+pct(cell[18]/1000);
  if(id>=0){
    text+='\n邻里人口 '+fmt(cell[15])+'　岗位 '+fmt(cell[16]);
    if(scale>.018){
      for(const b of blocks){
        const a=nodes[b[0]],c=nodes[b[1]],f=nodes[b[2]],g=nodes[b[3]];
        if(x<Math.min(a[0],c[0],f[0],g[0])||x>Math.max(a[0],c[0],f[0],g[0]))continue;
        if(!hit(x,y,[...a,...c,...f,...g]))continue;
        text+='\n'+(b[7]?spaces[b[7]]:uses[b[10]])+' · '+fmt(b[5])+' 栋 · 均高 '+fmt(b[9])+' m';
        text+='\n建筑覆盖 '+pct(b[6]/1000)+'　强度 '+fmt(b[8]/1000,2);
        break;
      }
    }
  }
  return {id,text};
}
let drag;
canvas.onpointerdown=e=>{
  if(e.button!==0)return;
  if(motion)manual();
  canvas.setPointerCapture(e.pointerId);
  drag={id:e.pointerId,x:e.offsetX,y:e.offsetY,cx,cy,moved:false};
  el('tip').hidden=true;
};
canvas.onpointermove=e=>{
  if(drag){
    if(drag.id!==e.pointerId)return;
    const dx=e.offsetX-drag.x,dy=e.offsetY-drag.y;
    if(Math.abs(dx)+Math.abs(dy)>4)drag.moved=true;
    if(drag.moved){cx=drag.cx-dx/scale;cy=drag.cy+dy/scale;manual();}
  }else if(e.pointerType==='mouse'&&!queued){
    const point=pick(e),tip=el('tip');
    tip.hidden=!point;
    if(!point)return;
    tip.textContent=point.text;
    tip.style.left=Math.max(0,Math.min(width-tip.offsetWidth-8,e.offsetX+14))+'px';
    tip.style.top=Math.max(0,Math.min(height-tip.offsetHeight-8,e.offsetY+15))+'px';
  }
};
canvas.onpointerup=e=>{
  if(drag&&drag.id===e.pointerId){
    if(!drag.moved){
      const id=pick(e)?.id??-1;
      if(id>=0)focus(id);
      else{selected=-1;stats();request();}
    }
    drag=null;
  }
};
canvas.onlostpointercapture=canvas.onpointercancel=()=>{drag=null;};
canvas.onpointerleave=()=>el('tip').hidden=true;
canvas.onwheel=e=>{
  e.preventDefault();
  zoom(Math.exp(-Math.sign(e.deltaY)*.24),e.offsetX-width/2,e.offsetY-height/2);
};
canvas.onkeydown=e=>{
  const actions={ArrowUp:()=>cy+=60/scale,ArrowDown:()=>cy-=60/scale,ArrowLeft:()=>cx-=60/scale,
    ArrowRight:()=>cx+=60/scale,Home:()=>focus(-1),'+':()=>zoom(1.5),'=':()=>zoom(1.5),'-':()=>zoom(2/3)};
  if(Object.hasOwn(actions,e.key)){
    e.preventDefault();
    actions[e.key]();
    if(e.key.startsWith('Arrow'))manual();
  }
};
el('plus').onclick=()=>zoom(1.5);
el('minus').onclick=()=>zoom(2/3);
el('home').onclick=()=>focus(-1);
select.onchange=()=>focus(Number(select.value));
window.addEventListener('resize',resize);
setLayer(0);
resize();
</script>
</html>)HTML";
} // namespace omg::city::metro
