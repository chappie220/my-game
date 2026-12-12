"""Build a file:// viewer from the fixed civilization reports and captures."""
import argparse
import csv
import json
import re
import xml.etree.ElementTree as ET
from pathlib import Path

STUDIES = {
    "gx-valley": "广西 · 河谷农业", "gx-mixed": "广西 · 城乡混合", "gx-hills": "广西 · 山地村镇",
    "delta": "珠三角 · 商业住宅", "manufacturing": "广东 · 制造园区", "fringe": "广东 · 城乡过渡",
    "north": "粤北 · 山地生态", "xiangzhou": "香洲 · 沿海城市", "pass": "山区 · 高速隧道",
    "crossing": "河谷 · 区域桥梁", "oasis": "干旱区 · 绿洲", "tropical": "热带 · 农业",
    "polar": "极寒区 · 无人地带", "world": "全球 · 城乡分布",
}
VIEWS = {
    "frame": "运行画面", "land": "土地用途", "profile": "区域画像", "settlements": "聚落分布",
    "roads": "道路等级", "agriculture": "农业", "industry": "工业", "green": "公共绿地", "density": "建筑密度",
}


def records(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream))


def load(folder):
    row, = records(folder / "study.csv")
    key = folder.name
    if row["key"] != key:
        raise ValueError(f"{folder}: wrong study")
    for view in VIEWS:
        if view == "frame":
            with (folder / "frame.png").open("rb") as stream:
                if stream.read(8) != b"\x89PNG\r\n\x1a\n":
                    raise ValueError(f"{key}: expected PNG")
            continue
        path = folder / (view + ".svg")
        root = ET.parse(path).getroot()
        if any(root.get("data-" + attr) != row[col] for attr, col in
               [("study", "key"), ("layout", "layout"), ("plan", "plan")]):
            raise ValueError(f"{path}: mismatched plan or layout")
    log = (folder / "runtime.log").read_text(encoding="utf-8", errors="replace")
    if (not re.search(rf"\bstudy={key} plan={row['plan']} region={row['region']}\b", log)
            or not re.search(rf"\bSettlement {row['layout']} center=", log)):
        raise ValueError(f"{key}: mismatched runtime log")
    for name in ("fields", "buildings", "plants", "zones"):
        entries = records(folder / (name + ".csv"))
        if name != "zones" and len(entries) != int(row[name]):
            raise ValueError(f"{key}: inconsistent {name} count")
        if name == "plants":
            row["online"] = sum(v["operational"] == "1" for v in entries)
    row["title"] = STUDIES[key]
    return row


PAGE = """<!doctype html>
<html lang="zh-CN"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>文明样区图集 · Oh My Game</title>
<style>
*{box-sizing:border-box}
body{background:#091924;color:#e1ecf1;font:14px/1.6 system-ui,sans-serif;margin:0 auto;padding:20px 3vw;max-width:1690px}
header,nav,section,footer,main{display:flex;align-items:center;gap:14px;flex-wrap:wrap}
header,section{justify-content:space-between}
header{border-bottom:1px solid #274455;padding-bottom:14px}
small,code{font:13px/1.6 monospace;color:#90e3c8}
h1{font-size:24px;letter-spacing:.07em;margin:0}
h2{font-size:17px;margin:0}
h3{font-size:13px;font-weight:500;letter-spacing:.08em;margin:12px 0;color:#90e3c8}
p,span,dt,footer{color:#abc0ce}
button,select{font:inherit;color:inherit;border:1px solid #35505e;border-radius:5px;background:#122937;padding:6px 13px;cursor:pointer}
a{color:#95dfd0;text-underline-offset:4px}
button:hover,a:hover{color:#fff;border-color:#84dcc5}
button[aria-pressed=true]{background:#90e3c8;color:#08271d;border-color:transparent}
nav{gap:6px;margin:18px 0 12px}
main{align-items:flex-start}
article{flex:1;min-width:0}
aside{width:320px;border-top:2px solid #86dcc3}
section{margin:10px 0}
figure{margin:0;background:#0e2130;overflow:auto;border-radius:6px;height:clamp(450px,69vh,965px)}
img{width:100%;height:100%;object-fit:contain;display:block;cursor:zoom-in}
figure.zoom img{width:160%;height:auto;cursor:zoom-out}
dl{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));margin:0;gap:10px}
dt{font-size:13px}
dd{font-size:19px;font-weight:600;font-variant-numeric:tabular-nums;margin:0}
aside section{padding:8px 0;border-bottom:1px solid #274455;margin:0}
footer{border-top:1px solid #274455;margin-top:12px;padding:10px 0}
@media(max-width:880px){main{display:block}aside{width:100%}figure{height:64vw}dl{grid-template-columns:repeat(auto-fit,minmax(130px,1fr))}}
</style>
<header><div><small>OH MY GAME　 /　PHASE 06</small><h1>文明样区图集</h1></div>
<section><button id="prev" aria-label="上一样区">←</button><select id="site" aria-label="样区"></select><button id="next" aria-label="下一样区">→</button></section>
<section>@links@</section></header>
<nav id="views" aria-label="视图"></nav>
<main>
<article><figure id="panel"><img id="image" alt=""></figure>
<section><span id="scale"></span><button id="zoom">放大</button>
<a id="open" target="_blank" rel="noopener">打开原图 ↗</a></section></article>
<aside><section><h2 id="heading"></h2><code id="region"></code></section>
<p id="notes"></p>
<h3>局部测区</h3><dl id="detail"></dl>
<h3>所属全球规划</h3><dl id="global"></dl>
<section><div><span>规划　</span><code id="plan"></code><br><span>测区　</span><code id="layout"></code></div></section>
<section id="files"></section></aside>
</main>
<footer>固定种子 74821　·　地区名指发展倾向与建筑风格参考。样区采用不同人口预算和规划参数，实际地形由引擎生成。面积单位为公顷。</footer>
<script>
const records = @data@, views = @views@, $ = id => document.getElementById(id);
let current, mode;
const key = () => records[current].key;
records.forEach((r,i)=>$('site').add(new Option(String(i+1).padStart(2,'0')+'  /  '+r.title,i)));
function change(i,m){location.hash=records[i].key+'/'+m}
for (const [name,label] of Object.entries(views)){
 const button=document.createElement('button');
 button.textContent=label;button.dataset.name=name;
 button.onclick=()=>change(current,name);
 $('views').append(button);
}
$('site').onchange=()=>change(Number($('site').value),mode);
$('prev').onclick=()=>change((current+records.length-1)%records.length,mode);
$('next').onclick=()=>change((current+1)%records.length,mode);
function zoom(on){
 $('panel').classList.toggle('zoom',on);
 $('zoom').textContent=on?'适应窗口':'放大';
}
$('zoom').onclick=$('image').onclick=()=>zoom(!$('panel').classList.contains('zoom'));
function stats(id,items){
 $(id).replaceChildren();
 for(const [label,value] of items){
  const pair=document.createElement('div'),term=document.createElement('dt'),v=document.createElement('dd');
  term.textContent=label;v.textContent=value;pair.append(term,v);$(id).append(pair);
 }
}
function render(){
 const [k,m]=location.hash.slice(1).split('/');
 current=Math.max(0,records.findIndex(r=>r.key===k));
 mode=Object.hasOwn(views,m)?m:'frame';
 const r=records[current], world=key()==='world', route=['pass','crossing'].includes(key());
 $('site').value=current;
 for(const b of $('views').children)b.setAttribute('aria-pressed',b.dataset.name===mode);
 const file=key()+'/'+mode+(mode==='frame'?'.png':'.svg');
 $('open').href=$('image').src=file;
 $('image').alt=r.title+' · '+views[mode];
 zoom(false);
 $('scale').textContent=mode==='frame'?'Vulkan 运行画面 · 局部视角':world?'全球规划 · 统计尺度':
  ['settlements','profile'].includes(mode)?'区域规划 · 周边参照':'局部测区 · 2 m 地形采样';
 $('heading').textContent=r.title;
 $('region').textContent='格 '+r.region;
 $('notes').textContent=world?'地图展示全球规划，建筑密度采用住宅户数代理。运行画面与局部统计只取选中的一格。':
 route?'桥隧样段采用游戏级线路模型。请切换至道路等级查看结构。道路段数只计聚落街网。':
 key()==='polar'?'极寒样区保留自然地表。零建筑与零田块用于检查开发限制。':
 '区域画像与聚落分布展示区域尺度。其余六张地图对应同一个局部测区。';
 const n=v=>Number(v).toLocaleString('zh-CN'),ha=v=>(Number(v)/10000).toFixed(2);
 stats('detail',[['建筑总数',n(r.buildings)],['其中 ≥ 12 层',n(r.highrise)],['街网路段',n(r.roads)],['测区估算居民',n(r.local_residents)],
 ['公共绿地 · ha',ha(r.green_m2)],['商业用地 · ha',ha(r.commerce_m2)],['工业用地 · ha',ha(r.industry_m2)],['投运 / 厂房',r.online+' / '+r.plants],
 ['田块总数',n(r.fields)],['在种面积 · ha',ha(r.planted_m2)]]);
 stats('global',[['区域中心',n(r.centers)],['全部聚落',n(r.places)]]);
 for(const field of ['plan','layout'])$(field).textContent=r[field];
 $('files').replaceChildren();
 for(const [filename,name] of Object.entries({'study.csv':'统计','buildings.csv':'建筑','zones.csv':'分区','plants.csv':'工业','fields.csv':'农田','runtime.log':'日志'})){
  const a=document.createElement('a');a.href=key()+"/"+filename;a.textContent=name;$('files').append(a);
 }
}
window.onhashchange=render;render();
</script></html>"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--partial", action="store_true", help="skip absent study folders")
    args = parser.parse_args()
    data = [load(args.root / k) for k in STUDIES
            if not args.partial or (args.root / k).is_dir()]
    if not data:
        parser.error("no studies available")
    links = "".join(f'<a href="{file}">{label}</a>' for file, label in
                    [("inspector.html", "默认世界检查器 ↗"), ("timings.csv", "帧耗时 CSV")]
                    if (args.root / file).is_file())
    page = PAGE.replace("@links@", links).replace("@views@", json.dumps(VIEWS, ensure_ascii=False))
    # Preserve 64-bit IDs as decimal strings, never as JS numbers.
    content = json.dumps(data, ensure_ascii=False).replace("<", "\\u003c")
    (args.root / "index.html").write_text(page.replace("@data@", content), encoding="utf-8")


if __name__ == "__main__":
    main()
