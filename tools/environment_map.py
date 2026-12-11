#!/usr/bin/env python3
"""Convert one complete OMG environment CSV snapshot to a self-contained map."""
import argparse
import csv
import json
import math
from pathlib import Path
import re

FIELDS = """id tile hour latitude longitude elevation_m ocean air_K surface_K soil_K
pressure_Pa rh specific vapor_Pa wind_east wind_north cloud sun_Wm2 daylight_h
precip_mm evap_mm snow_mm water_mm soil_mm capacity_mm groundwater_mm
infiltration_mm runoff_mm basin receiver catchment_m2 flow_m3s erosion_kgm2
soil zone biome plant suitability cover co2_ppm oxygen indoor_K indoor_rh""".split()


EXTRA = """closed spill_m weathered_kgm2 deposited_kgm2 mean_K rain_mm_day nutrients
permeability stage seed""".split()


def read_snapshot(path):
    with path.open(encoding="utf-8-sig", newline="") as f:
        reader = csv.DictReader(f, strict=True)
        if reader.fieldnames not in (FIELDS, FIELDS + EXTRA):
            raise ValueError("Expected World::report column names and order")
        rows = []
        keys = set()
        level = None
        for row in reader:
            if len(row) != len(reader.fieldnames) or None in row.values():
                raise ValueError(f"Bad column count at line {reader.line_num}")
            for key, value in row.items():
                if key in ("tile", "biome", "plant", "seed"):
                    continue
                if key in FIELDS[-4:] and value == "":
                    row[key] = None
                    continue
                numeric = float(value)
                if not math.isfinite(numeric):
                    raise ValueError(f"Non-finite {key} at line {reader.line_num}")
                row[key] = numeric
            if not re.fullmatch(r"[0-5]-[0-9]{1,2}-[0-9]{1,8}-[0-9]{1,8}", row["tile"]):
                raise ValueError("Invalid Tile::key")
            face, lod, x, y = map(int, row["tile"].split("-"))
            if level is None:
                level = lod
            if lod != level or lod > 24 or max(x, y) >= 2**lod or (face, x, y) in keys:
                raise ValueError("Mixed grid levels, duplicate cell or out-of-range address")
            if not (-90 <= row["latitude"] <= 90 and -180 <= row["longitude"] <= 180):
                raise ValueError("Invalid angles")
            keys.add((face, x, y))
            rows.append(row)
    if not rows or len(rows) != 6 * 4**level:
        raise ValueError("Expected one complete globe")
    rows.sort(key=lambda r: r["id"])
    for i, row in enumerate(rows):
        if row.get("seed") != rows[0].get("seed"):
            raise ValueError("Inconsistent seed")
        dst = row["receiver"]
        if row["id"] != i or row["hour"] != rows[0]["hour"] or not (
                dst.is_integer() and -1 <= dst < len(rows)):
            raise ValueError("Invalid cell id, receiver or inconsistent snapshot time")
    return rows


HTML = r"""<!doctype html>
<html lang="zh-CN"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'">
<title>OMG · 行星环境图</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#0c1820;color:#e1edf1;font:15px/1.5 system-ui,sans-serif}
main{margin:auto;max-width:1580px;padding:2.5vw}header,nav,footer,#key{display:flex;align-items:center;gap:14px;flex-wrap:wrap}
header,footer{justify-content:space-between}header{margin-bottom:20px}h1{font-size:24px;margin:0}h2{font-size:16px;color:#79ddc3;margin:12px 0 5px}
section{display:grid;grid-template-columns:minmax(0,1fr) 318px;gap:22px}aside{background:#11232e;padding:18px;border-radius:8px;max-height:84vh;overflow:auto}
nav{margin-bottom:12px}select,button,input{font:inherit;background:#19303b;border:1px solid #44616e;border-radius:5px;padding:5px;color:inherit;accent-color:#79ddc3}button{cursor:pointer}input[type=number]{width:95px}
figure{margin:0;position:relative}canvas{width:100%;display:block;cursor:crosshair;outline:1px solid #496174}
#marker{position:absolute;width:12px;height:12px;border:2px solid white;box-shadow:0 0 0 2px #101920;border-radius:50%;transform:translate(-50%,-50%);pointer-events:none}
p,footer,header span{color:#aac1cb}p{font-size:14px}#key{margin:16px 0;gap:10px}#key i{height:12px;width:16px;border-radius:2px}
dl{display:grid;grid-template-columns:auto 1fr;gap:2px 8px;margin:0;font-size:14px}dt{color:#acc8cc}dd{margin:0;text-align:right;font-variant-numeric:tabular-nums;overflow-wrap:anywhere}
@media(max-width:900px){section{display:block}aside{max-height:none;margin-top:16px}}
</style>
<main>
<header><h1>OMG　行星环境图</h1><span id="meta"></span></header>
<section><article>
<nav><select id="layer" aria-label="环境字段"></select>
<label><input type="checkbox" id="wind"> 风向</label>
<label><input type="checkbox" id="river"> 径流路径</label>
<label>最小流量 <input type="number" id="minimum" step="any" min="0" value="0"> m³/s</label>
<button id="building">定位室内</button></nav>
<figure><canvas width="1200" height="600" id="atlas"></canvas><div id="marker"></div></figure>
<footer><span>180° W</span><span>赤道位于图中央 · 上北下南</span><span>180° E</span></footer>
<div id="key"></div>
<p>移动指针查看采样值，点击锁定或解除。风箭头指向空气运动方向。青线沿接收格连接，粗细随流量变化。浅色圆点代表非海洋汇点。格点间连线仅显示拓扑。</p>
</article><aside>
<nav><label>格号 <input type="number" min="0" step="1" id="query"></label><button id="lock">锁定</button></nav>
<div id="detail"></div></aside></section></main>
<script>
"use strict";
const rows=__ROWS__, $=id=>document.getElementById(id);
const atlas=$('atlas'),ctx=atlas.getContext('2d'), W=atlas.width,H=atlas.height;
const fields={
  air_K:'气温 K',surface_K:'地温 K',soil_K:'土温 K',rh:'相对湿度',specific:'比湿 kg/kg',
  vapor_Pa:'水汽压 Pa',pressure_Pa:'气压 Pa',speed:'风速 m/s',wind_east:'东向 m/s',wind_north:'北向 m/s',
  sun_Wm2:'辐照 W/m²',daylight_h:'昼长 h',cloud:'云量',precip_mm:'降水 mm',evap_mm:'蒸发 mm',
  snow_mm:'积雪水当量 mm',water_mm:'地表水 mm',soil_mm:'土壤水 mm',capacity_mm:'土壤容量 mm',
  groundwater_mm:'地下水 mm',infiltration_mm:'下渗 mm',runoff_mm:'径流 mm',flow_m3s:'流量 m³/s',
  catchment_m2:'汇水面积 m²',erosion_kgm2:'侵蚀 kg/m²',elevation_m:'高程 m',ocean:'海洋',
  soil:'土壤',zone:'气候带',biome:'生物群系',plant:'植物',suitability:'适宜度',cover:'覆盖度',
  basin:'流域编号',receiver:'接收格',co2_ppm:'室内 CO₂ ppm',oxygen:'室内 O₂ 摩尔分数',indoor_K:'室温 K',indoor_rh:'室内相对湿度'
};
if('seed' in rows[0]) Object.assign(fields,{
  closed:'封闭汇点',spill_m:'溢流高程 m',weathered_kgm2:'风化 kg/m²',deposited_kgm2:'沉积 kg/m²',
  mean_K:'平均气温 K',rain_mm_day:'平均降水 mm/d',nutrients:'养分',permeability:'渗透率',stage:'生长阶段'
});
const categories={closed:['否','是'],stage:['幼苗','旺盛','成熟','枯萎','休眠','秋色','死亡'],soil:['沙土','黏土','壤土','石质','冻土','有机质'],zone:['极地','寒带','温带','热带'],ocean:['陆地','海洋'],biome:[],plant:[]};
for(const [k,name] of Object.entries(fields)) $('layer').add(new Option(name,k));
const n=Math.sqrt(rows.length/6), grid=new Uint32Array(rows.length), pixels=new Uint32Array(W*H);
const homes=[];
for(const r of rows){
  const [face,level,x,y]=r.tile.split('-').map(Number);
  grid[(face*n+y)*n+x]=r.id;
  r.speed=Math.hypot(r.wind_east,r.wind_north);
  r.x=(180+r.longitude)*W/360; r.y=(90-r.latitude)*H/180;
  if(r.indoor_K!==null) homes.push(r.id);
}
$('building').disabled=!homes.length;
$('meta').textContent=(rows[0].seed?'种子 '+rows[0].seed+'　·　':'')+'模拟小时 '+rows[0].hour+'　·　'+rows.length+' 格　·　'+homes.length+' 个室内采样格';
$('query').max=rows.length-1;
// Invert the equiangular cube map using the same major-axis tie break as planet::locate.
function cell(x,y,z){
  const a=Math.abs(x), b=Math.abs(y), c=Math.abs(z), m=Math.max(a,b,c);
  let face,u,v;
  if(m===a){face=x<0?1:0;u=x<0?z:-z;v=y}
  else if(m===b){face=y<0?3:2;u=x;v=y<0?z:-z}
  else{face=z<0?5:4;u=z<0?-x:x;v=y}
  const axis=t=>Math.min(n-1,Math.floor(n*(.5+2*Math.atan(t/m)/Math.PI)));
  return grid[(face*n+axis(v))*n+axis(u)];
}
for(let i=0;i<H;i++){
  const lat=Math.PI*(.5-(i+.5)/H),c=Math.cos(lat),y=Math.sin(lat);
  for(let j=0;j<W;j++){
    const lon=Math.PI*2*((j+.5)/W-.5);
    pixels[i*W+j]=cell(c*Math.cos(lon),y,-c*Math.sin(lon));
  }
}
function append(parent,tag,value){
  const element=document.createElement(tag);
  element.textContent=value; parent.append(element);
  return element;
}
function fmt(v){return typeof v==='number'?Number(v.toPrecision(5)).toString():String(v)}
function label(k,v){return typeof v==='string'?v:categories[k]?.[v]??fmt(v)}
function line(x,y,X,Y,color,width){
  ctx.lineWidth=width;ctx.strokeStyle=color;ctx.beginPath();ctx.moveTo(x,y);ctx.lineTo(X,Y);ctx.stroke();
}
function draw(){
  const k=$('layer').value,key=$('key'),values=rows.map(r=>r[k]).filter(v=>v!==null);
  key.replaceChildren();
  const legend=(rgb,text)=>{append(key,'i','').style.background='rgb('+rgb+')';append(key,'span',text)};
  let rgb;
  if(categories[k]){
    const palette=['#53b5a4','#ecb550','#c98189','#95cf66','#c9b8ee','#e99058','#57a8df','#edce90','#58836e','#d0edf9','#967353','#425694','#999991','#355471'];
    const colors=new Map();
    const biomes=new Map(Object.entries({ocean:'#23577d',alpine:'#b99c8e',tundra:'#8ba8a0',ice:'#d9eff6',
        desert:'#edc080',grassland:'#9aca70',savanna:'#cece6e',temperate:'#35885c',boreal:'#2a6455',
        wetland:'#48b8b0',mediterranean:'#b0a580',rainforest:'#095635',pending:'#68737b'}));
    for(const v of [...new Set(values)].sort()){
      const hex=(k==='biome'&&biomes.get(v))||palette[colors.size%palette.length];
      const color=[1,3,5].map(i=>parseInt(hex.slice(i,i+2),16));
      colors.set(v,color);legend(color,label(k,v));
    }
    rgb=v=>colors.get(v);
  }else if(values.length){
    let lo=Infinity,hi=-Infinity;
    for(const v of values){lo=Math.min(lo,v);hi=Math.max(hi,v)}
    const nonlinear=['flow_m3s','catchment_m2','precip_mm','runoff_mm','water_mm'].includes(k)&&lo>=0;
    const norm=v=>nonlinear?Math.log1p(v):v;
    const ramp=[[34,39,89],[49,102,159],[50,174,170],[235,217,125],[232,100,70]];
    rgb=v=>{
      const t=lo===hi?2:4*(norm(v)-norm(lo))/(norm(hi)-norm(lo)),i=Math.min(3,Math.floor(t));
      return ramp[i].map((x,j)=>Math.round(x+(t-i)*(ramp[i+1][j]-x)));
    };
    for(let i=0;i<=(lo===hi?0:4);i++){
      const q=norm(lo)+(norm(hi)-norm(lo))*i/4,v=i===4?hi:i===0?lo:nonlinear?Math.expm1(q):q;
      legend(rgb(v),fmt(v));
    }
    if(nonlinear)append(key,'span','对数刻度 log(1+x)');
  }else append(key,'span','此字段没有采样');
  const colors=rows.map(r=>r[k]===null?[19,36,44,255]:[...rgb(r[k]),255]);
  const pic=ctx.createImageData(W,H);
  for(let i=0;i<pixels.length;i++)pic.data.set(colors[pixels[i]],i*4);
  ctx.putImageData(pic,0,0);
  if($('river').checked||k==='flow_m3s'){
    const threshold=Math.max(0,Number($('minimum').value));
    for(const r of rows){
      if(r.ocean)continue;
      if(r.receiver<0){
        ctx.fillStyle='#ffffc6';ctx.beginPath();ctx.arc(r.x,r.y,2.6,0,7);ctx.fill();continue;
      }
      if(r.flow_m3s<=0||r.flow_m3s<threshold)continue;
      const b=rows[r.receiver],dx=(b.x-r.x+W*1.5)%W-W*.5;
      const width=Math.min(6,.65+Math.log1p(r.flow_m3s)*.31);
      for(const x of [r.x,r.x+W,r.x-W])line(x,r.y,x+dx,b.y,'#56f5ff',width);
    }
  }
  if($('wind').checked||k==='speed'){
    const stride=Math.max(1,Math.ceil(n/11));
    for(const r of rows){
      if(r.speed<.01||r.id%stride!==0||Math.floor(r.id/n)%stride!==0)continue;
      ctx.save();ctx.translate(r.x,r.y);
      ctx.rotate(Math.atan2(-r.wind_north,r.wind_east/Math.max(.01,Math.cos(r.latitude*Math.PI/180))));
      const l=Math.min(17,5+r.speed*.65);
      for(const [color,size] of [['#14212c',3],['#fff',1.4]]){
        line(-3,0,l,0,color,size);line(l-4,-3,l,0,color,size);line(l-4,3,l,0,color,size);
      }ctx.restore();
    }
  }
}
let pinned=false,active=-1,home=0;
function show(id,pin){
  const r=rows[id];if(!r)return;
  pinned=pin;active=id;
  $('marker').style.left=r.x/W*100+'%';$('marker').style.top=r.y/H*100+'%';
  $('lock').textContent=pin?'解锁':'锁定';
  $('query').value=id;
  const d=$('detail');d.replaceChildren();
  append(d,'strong',r.tile+'　'+fmt(r.latitude)+'° / '+fmt(r.longitude)+'°');
  const groups={air_K:'热量与水汽',wind_east:'风与日照',precip_mm:'水循环',flow_m3s:'地貌和排水',soil:'生态',basin:'连通关系',closed:'地质与历史',co2_ppm:'室内'};
  let table;
  for(const [k,name] of Object.entries(fields)){
    if(groups[k]){append(d,'h2',groups[k]);table=append(d,'dl','')}
    append(table,'dt',name);append(table,'dd',r[k]===null?'—':label(k,r[k]));
  }
}
function hit(e){
  const box=atlas.getBoundingClientRect();
  return pixels[Math.min(H-1,Math.floor((e.clientY-box.top)/box.height*H))*W+
    Math.min(W-1,Math.floor((e.clientX-box.left)/box.width*W))];
}
atlas.onpointermove=e=>{if(!pinned&&hit(e)!==active)show(hit(e),false)};
atlas.onclick=e=>show(hit(e),!pinned||active!==hit(e));
$('lock').onclick=()=>show(Number($('query').value),!pinned||Number($('query').value)!==active);
$('building').onclick=()=>{show(homes[home++%homes.length],true);$('detail').querySelectorAll('h2')[6].scrollIntoView({block:'center'})};
for(const key of ['layer','wind','river','minimum'])$(key).onchange=draw;
draw();show(pixels[H/2*W+W/2],false);
</script></html>
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", type=Path)
    parser.add_argument("html", type=Path)
    args = parser.parse_args()
    if args.csv.resolve() == args.html.resolve():
        parser.error("Choose an output different from the snapshot")
    try:
        rows = read_snapshot(args.csv)
        # Never allow input data to terminate the inline script.
        payload = json.dumps(rows, allow_nan=False, separators=(",", ":")).replace("<", r"\u003c")
        args.html.write_text(HTML.replace("__ROWS__", payload), encoding="utf-8")
    except (OSError, ValueError, csv.Error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
