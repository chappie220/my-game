r"""Build an offline atlas from OMG's fixed studies and optional Vulkan captures.

    python3 tools/metro_catalog.py --planner build/release/omg_metropolitan \
        --output build/atlas --runtime build/release/omg_runtime --validation
    python3 tools/metro_catalog.py --output build/atlas --reindex

Reindex reads the original exports, optional top/street/skyline PNGs, associated
logs and descent/crossing/fringe MP4s. Only the root index is replaced. Images without
matching capture provenance are explicitly labelled as external previews.
"""
import argparse
from collections import defaultdict
import csv
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import zlib


# Labels and scope notes only. The planner owns the registry and all figures.
LABELS = {
    'guangzhou': ('广东', '广州', '沿江多中心都市', '建成区基准截至 2025 年 10 月 31 日。开发边界取自国土空间总体规划。'),
    'shenzhen': ('广东', '深圳', '滨海都市', '陆地与建成区不含深汕。全市人口仅作独立需求基准。'),
    'zhuhai': ('广东', '珠海', '全市尺度', '全市人口含横琴。土地面积不含海域。全市和三区各自生成，人口不可叠加。'),
    'xiangzhou': ('广东', '香洲', '滨海城区', '按香洲行政区统计，包含本部、横琴、高新区和万山。土地面积取自国土变更调查。'),
    'jinwan': ('广东', '金湾', '滨海城区', '按珠海分区人口与土地面积独立生成。'),
    'doumen': ('广东', '斗门', '河网城区', '按珠海分区人口与土地面积独立生成。'),
    'guilin': ('广西', '桂林', '山水城区', ''),
    'liuzhou': ('广西', '柳州', '沿江工业城市', ''),
    'nanning': ('广西', '南宁', '河谷城市', ''),
    'river': ('地理试验', '沿江多中心', '河流走廊', ''),
    'coast': ('地理试验', '沿海城市', '海岸约束', ''),
    'mountain': ('地理试验', '山地边缘', '坡地约束', ''),
    'satellites': ('地理试验', '卫星城', '外围组团', ''),
    'farms': ('地理试验', '农业腹地', '城乡过渡', ''),
}
CAMERAS = {'top': (0, '--orthographic'), 'street': (3, '--city-view', 'street'),
           'skyline': (1, '--city-view', 'skyline')}
PNG = b'\x89PNG\r\n\x1a\n'
MARKER = '<meta name="generator" content="OMG metro_catalog">'


def run(*cmd):
    result = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
    log = result.stdout + '\n' + result.stderr
    if result.returncode:
        raise ValueError(f'{cmd[0]} exited {result.returncode}\n{log}')
    return log


def check_keys(keys):
    if not keys or len(set(keys)) != len(keys) or not all(
            re.fullmatch('[a-z][a-z0-9_-]*', key) for key in keys):
        raise ValueError(f'expected distinct study keys, got {keys}')
    return keys


def registry(planner):
    match = re.search(r'(?m)^\s*studies: (.+)$', run(planner, '--help'))
    return check_keys(match.group(1).split() if match else [])


def chunk(out, tag, data):
    out.write(struct.pack('>I', len(data)))
    out.write(tag)
    out.write(data)
    out.write(struct.pack('>I', zlib.crc32(data, zlib.crc32(tag))))


def convert(ppm, png):
    """Stream the engine's P6 RGB8 rows losslessly, including high-DPI captures."""
    with ppm.open('rb') as src, png.open('xb') as out:
        if src.readline(4) != b'P6\n':
            raise ValueError(f'{ppm}: expected RGB PPM')
        w, h = map(int, src.readline(32).split())
        if (src.readline(5) != b'255\n' or min(w, h) <= 0
                or ppm.stat().st_size - src.tell() != w * h * 3):
            raise ValueError(f'{ppm}: invalid RGB8 payload')
        out.write(PNG)
        chunk(out, b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
        compressor = zlib.compressobj()
        for _ in range(h):
            packed = compressor.compress(b'\0' + src.read(w * 3))
            if packed:
                chunk(out, b'IDAT', packed)
        chunk(out, b'IDAT', compressor.flush())
        chunk(out, b'IEND', b'')


def digest(path):
    with path.open('rb') as stream:
        result = hashlib.sha256()
        for block in iter(lambda: stream.read(131072), b''):
            result.update(block)
        return result.hexdigest()


def verify(log, view, plan):
    lines = re.findall(r'^Metropolitan (.+)$', log, re.M)
    fields = dict(re.findall(r'(\w+)=(\S+)', lines[0])) if len(lines) == 1 else {}
    expected = {'id': plan['metro_id'], 'revision': plan['revision'], 'place': plan['place_id'],
                'buildings': str(plan['totals']['buildings']), 'edited': '0'}
    if (any(fields.get(k) != v for k, v in expected.items())
            or re.findall(r'^Metro camera=(\d+)\b', log, re.M) != [str(CAMERAS[view][0])]
            or not re.search(r'\b(?:Presented|Rendered)=8\b', log)
            or 'VUID-' in log or 'Validation Error' in log):
        raise ValueError(f"{plan['study']} {view}: failed to reproduce {expected}\n{log}")


def capture(args, folder, view, plan):
    ppm, png = folder / (view + '.ppm'), folder / (view + '.png')
    cmd = [args.runtime, '--headless', '--fps', '30', '--settlement', 'metro-' + folder.name,
           '--frames', '8', '--size', args.size, '--capture', ppm, *CAMERAS[view][1:]]
    if args.validation:
        cmd.append('--validation')
    log = run(*cmd)
    if '[Vulkan] offscreen ' not in log or '[Vulkan] swapchain' in log:
        raise ValueError(f'{view}: expected offscreen Vulkan output')
    verify(log, view, plan)
    if args.validation and 'synchronization validation requested' not in log:
        raise ValueError(f'{view}: Vulkan validation unavailable\n{log}')
    convert(ppm, png)
    ppm.unlink()
    (folder / (view + '.log')).write_text(log + '\npng_sha256=' + digest(png) + '\n', encoding='utf-8')


def preview(folder, view, plan):
    png = folder / (view + '.png')
    with png.open('rb') as stream:
        if stream.read(16) != PNG + b'\0\0\0\rIHDR':
            raise ValueError(f'{png}: expected PNG')
        w, h = struct.unpack('>II', stream.read(8))
        stream.seek(-12, 2)
        if not w or not h or stream.read() != b'\0\0\0\0IEND\xaeB\x60\x82':
            raise ValueError(f'{png}: incomplete PNG')
    log = folder / (view + '.log')
    verified = False
    if log.is_file():
        content = log.read_text(encoding='utf-8')
        verify(content, view, plan)
        verified = re.findall(r'^png_sha256=(.+)$', content, re.M) == [digest(png)]
    return {'width': w, 'height': h, 'verified': verified}


def rows(path):
    with path.open(encoding='utf-8', newline='') as stream:
        yield from csv.DictReader(stream, strict=True)


def rings(edges):
    # Walk actual shared endpoints before rounding. One layer can contain holes
    # and disconnected components. SVG's even-odd fill handles nested contours.
    paths = []
    while edges:
        start = current = next(iter(edges))
        paths.append(f'M{round(start[0])},{round(start[1])}')
        while True:
            if current not in edges:
                raise ValueError('open boundary in boundaries.csv')
            point = edges[current].pop()
            if not edges[current]:
                del edges[current]
            if point == start:
                break
            paths.append(f' {round(point[0])},{round(point[1])}')
            current = point
        paths.append('Z')
    return ''.join(paths)


def outline(folder, plan):
    """Compact local-metre overview, with no dependence on screen area or HTTP."""
    districts = {}
    totals = defaultdict(int)
    for row in rows(folder / 'districts.csv'):
        for key in ('residents', 'resident_capacity', 'jobs', 'job_capacity', 'buildings'):
            totals[key] += int(row[key])
        density = float(row['density'])
        if row['district_id'] in districts or not 0 <= density <= 1:
            raise ValueError(f'{folder}: invalid or duplicate district')
        districts[row['district_id']] = density
    if (not districts or len(districts) != plan['counts']['districts']
            or any(value != plan['totals'][key] for key, value in totals.items())):
        raise ValueError(f'{folder}: district totals disagree with summary.json')

    centers = []
    for row in rows(folder / 'centers.csv'):
        if row['district_id'] not in districts:
            raise ValueError(f'{folder}: unknown center district')
        if row['role'] == 'Core' or row['secondary'] == '1':
            centers.append((round(float(row['east_m'])), -round(float(row['north_m'])),
                            row['role'] == 'Core'))
    if (len(centers) != 1 + plan['counts']['secondary_centers']
            or sum(core for x, y, core in centers) != 1):
        raise ValueError(f'{folder}: wrong number of centers')

    layers = {'jurisdiction': defaultdict(list), 'development': defaultdict(list)}
    layers.update((key, defaultdict(list)) for key in districts)
    for row in rows(folder / 'boundaries.csv'):
        key = row['id'] if row['layer'] == 'district' else row['layer']
        if row['layer'] != 'district' and row['id'] != plan['metro_id']:
            raise ValueError(f'{folder}: unexpected boundary owner')
        a, b, c, d = (float(row[k]) for k in ('start_east_m', 'start_north_m',
                                              'end_east_m', 'end_north_m'))
        layers[key][a, -b].append((c, -d))
    if not all(layers.values()):
        raise ValueError(f'{folder}: missing boundary')
    x, y = zip(*layers['jurisdiction'])
    return {'bounds': (min(x), min(y), max(x) - min(x), max(y) - min(y)),
            'scope': rings(layers['jurisdiction']), 'extent': rings(layers['development']),
            'districts': [(value, rings(layers[key])) for key, value in districts.items()],
            'centers': centers}


def read_plan(folder):
    plan = json.loads((folder / 'summary.json').read_text(encoding='utf-8'))
    if (plan['schema'] != 1 or plan['study'] != folder.name
            or not all(re.fullmatch('[0-9]+', plan[field])
                       for field in ('seed', 'metro_id', 'revision', 'place_id'))):
        raise ValueError(f'{folder}: invalid study or identity')

    def numbers(record, fields):
        for field in fields.split():
            value = record[field]
            if type(value) not in (int, float) or not math.isfinite(value) or value < 0:
                raise ValueError(f'{folder}: invalid {field}')

    numbers(plan, 'generator place_residents place_jobs')
    numbers(plan['counts'], 'districts secondary_centers')
    numbers(plan['totals'], 'residents resident_capacity jobs job_capacity buildings')
    numbers(plan['budget_km2'], 'built development jurisdiction')
    area = plan['area_km2']
    numbers(area, 'built development jurisdiction main largest_dry farmland public_space '
            'cropland garden woodland')
    rural = plan['rural_reference']
    if rural['basis'] not in ('survey', 'protection_and_orchards', 'model'):
        raise ValueError(f'{folder}: unknown rural reference')
    if rural['basis'] != 'model':
        numbers(rural, 'year cropland_km2 garden_km2 paddy_preference tea_preference')
        if not math.isclose(area['farmland'], area['cropland'] + area['garden'], abs_tol=1e-6):
            raise ValueError(f'{folder}: inconsistent rural areas')
    if 'woodland_km2' in rural:
        numbers(rural, 'woodland_km2')
    if not 0 < area['built'] <= area['development'] <= area['jurisdiction']:
        raise ValueError(f'{folder}: invalid built, development or scope area')
    if any(plan['budget_source'][k] not in ('model', 'reference', 'user')
           for k in ('built', 'development', 'jurisdiction')):
        raise ValueError(f'{folder}: unknown area source')
    continuity = plan['continuity']
    numbers(continuity, 'dry_components main_components road_components unreachable_centers '
            'disconnected_blocks cross_tile_edges road_length_km core_density fringe_density '
            'farm_track_km unreachable_fields')
    numbers(continuity['farm_haul_m'], 'contacts p95 maximum')
    for prefix in ('within_', 'district_'):
        for metric in ('density_delta', 'height_delta_m', 'far_delta'):
            numbers(continuity[prefix + metric], 'contacts p95')
    for field in ('reference_population', 'reference_urban_percent'):
        if field in plan:
            numbers(plan, field)

    # Inspect only the summary prefix, never decode a city's entire geometry.
    with (folder / 'index.html').open('rb') as page:
        prefix = page.read(256 * 1024).decode('utf-8', errors='ignore')
        marker = '<script id="plan" type="application/json">{"summary":'
        inline, _ = json.JSONDecoder().raw_decode(prefix.partition(marker)[2])
        page.seek(-32, 2)
        if inline != plan or b'</html>' not in page.read():
            raise ValueError(f'{folder}: wrong or incomplete planning map')
    # Keep the catalog identical across repeat runs, regardless of CPU timings.
    return {key: plan[key] for key in (
        'study', 'seed', 'generator', 'metro_id', 'revision', 'place_id', 'totals', 'counts',
        'continuity', 'area_km2', 'budget_km2', 'budget_source', 'place_residents', 'place_jobs',
        'rural_reference'
    )} | {key: plan.get(key) for key in ('reference_population', 'reference_urban_percent')}


def entry(args, folder):
    key = folder.name
    if not args.reindex:
        run(args.planner, key, folder)
    plan = read_plan(folder)
    print(key, 'metro_id=' + plan['metro_id'], 'revision=' + plan['revision'], flush=True)
    data = outline(folder, plan)
    if args.runtime:
        for view in CAMERAS:
            capture(args, folder, view, plan)
    images = {view: preview(folder, view, plan) for view in CAMERAS
              if (folder / (view + '.png')).is_file()}
    videos = [name for name in ('descent.mp4', 'crossing.mp4', 'fringe.mp4', 'districts.mp4')
              if (folder / name).is_file() and (folder / name).stat().st_size]
    return dict(plan, labels=LABELS.get(key, ('其他', key, '', '')), outline=data,
                images=images, videos=videos)


def build(args):
    output = args.output.absolute()
    if output.is_symlink():
        raise ValueError(f'{output}: expected a directory, not a symbolic link')
    if args.reindex:
        index = output / 'index.html'
        if index.exists():
            with index.open('rb') as existing:
                if MARKER.encode() not in existing.read(1024):
                    raise ValueError(f'refusing to replace unrelated {index}')
        keys = check_keys([d.name for d in output.iterdir() if (d / 'summary.json').is_file()
                           or (d / 'districts.csv').is_file()])
    else:
        if output.exists() and (not output.is_dir() or any(output.iterdir())):
            raise ValueError(f'{output}: expected a new or empty directory')
        available = registry(args.planner)
        keys = check_keys(args.studies or available)
        if not set(keys) <= set(available):
            raise ValueError('available studies: ' + ' '.join(available))
        output.parent.mkdir(parents=True, exist_ok=True)

    # Stage the whole new bundle or just the replacement index on its own volume.
    with TemporaryDirectory(dir=output if args.reindex else output.parent) as tmp:
        stage = Path(tmp)
        root = output if args.reindex else stage
        rank = {key: i for i, key in enumerate(LABELS)}
        keys.sort(key=lambda k: (rank.get(k, len(rank)), k))
        records = []
        for key in keys:
            try:
                records.append(entry(args, root / key))
            except (csv.Error, ValueError, TypeError, KeyError, OverflowError, struct.error) as exc:
                raise ValueError(f'{key}: {exc}') from exc
        data = json.dumps(records, ensure_ascii=False, allow_nan=False, separators=(',', ':'))
        page = PAGE.replace('@marker@', MARKER).replace('@data@', data.replace('<', r'\u003c'))
        (stage / 'index.html').write_text(page, encoding='utf-8')
        if args.reindex:
            (stage / 'index.html').replace(index)
        else:
            stage.rename(output)
    print(output / 'index.html')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, required=True)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--planner', type=Path, help='omg_metropolitan executable')
    mode.add_argument('--reindex', action='store_true', help='only rebuild the root HTML from existing studies')
    parser.add_argument('--studies', nargs='+', help='default: all keys from planner --help')
    parser.add_argument('--runtime', type=Path, help='omg_runtime executable for all three views')
    parser.add_argument('--size', help='Offscreen target size in WIDTHxHEIGHT, default 1280x720')
    parser.add_argument('--validation', action='store_true', help='enable Vulkan validation for each capture')
    args = parser.parse_args()
    if args.reindex and (args.runtime or args.studies):
        parser.error('--reindex uses the available folders and does not run the engine')
    if not args.runtime and (args.size or args.validation):
        parser.error('--size and --validation require --runtime')
    if args.size is not None and not re.fullmatch('[1-9][0-9]*x[1-9][0-9]*', args.size):
        parser.error('expected WIDTHxHEIGHT')
    args.size = args.size or '1280x720'
    try:
        build(args)
    except (OSError, subprocess.SubprocessError, ValueError) as exc:
        sys.exit(f'metro_catalog: {exc}')


PAGE = r'''<!doctype html>
<html lang="zh-CN">
<meta charset="utf-8">
@marker@
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>都市图集 · Oh My Game</title>
<style>
*{box-sizing:border-box}
:root{--ink:#143e39;--dark:#103b37;--paper:#fffefa;--muted:#506f69;--line:#d5dfd8;--mint:#c1e6d7;--accent:#f3a35d}
body{margin:0;background:var(--paper);color:var(--ink);font:14px/1.55 "Noto Sans CJK SC","Microsoft YaHei",sans-serif;
font-variant-numeric:tabular-nums}
a{color:inherit;text-underline-offset:4px}
a:hover{color:#a94918}
button,select{font:inherit;cursor:pointer;color:inherit}
button{background:none;border:0}
:focus-visible{outline:3px solid #f8a562;outline-offset:2px}
h1,h2,h3,p,figure,dl,dd{margin:0}
[hidden]{display:none!important}
header{background:var(--dark);color:white;position:sticky;top:0;z-index:2}
.bar,.workspace{max-width:1640px;margin:auto}
.bar,.brand,.modes,.heading,.caption,.quick,.legend,.row,.files,.groups{display:flex;align-items:center}
.bar{min-height:68px;gap:24px;padding:0 clamp(20px,2.5vw,42px)}
.brand{gap:12px;white-space:nowrap;margin-right:auto}
.brand b{font:750 21px/1 Arial,sans-serif;letter-spacing:.055em}
h1{font-size:18px;letter-spacing:.08em;font-weight:600;padding-left:14px;border-left:1px solid #ffffff52}
.brand small{color:var(--mint);font:11px monospace;letter-spacing:.14em;margin-left:6px}
.modes{gap:3px;flex-wrap:wrap}
.bar button{font-size:14px;font-weight:550;border-radius:5px;min-height:38px;padding:6px 17px}
.bar button:hover{background:#ffffff1f}
.bar button[aria-pressed=true]{color:var(--dark);background:#ebf4eb}
#compare{display:flex;align-items:center;gap:8px;border:1px solid #ffffff70}
.workspace{display:grid;grid-template-columns:218px minmax(0,1fr)}
aside{border-right:1px solid var(--line);padding:25px 15px 28px;align-self:start;position:sticky;
top:68px;max-height:calc(100dvh - 68px);overflow-y:auto;background:#f3f5ef;min-height:calc(100dvh - 68px)}
.groups{justify-content:space-between;padding:0 9px;color:var(--muted);font-size:12px}
.groups b{color:var(--ink);font-size:14px}
#sites h3{font-size:12px;letter-spacing:.09em;color:var(--muted);margin:17px 9px 6px;display:flex;gap:10px;align-items:center}
#sites h3:after{content:"";height:1px;background:var(--line);flex:1}
#sites a{display:flex;align-items:center;justify-content:space-between;padding:8px 10px;
text-decoration:none;border-radius:4px;gap:6px;border-left:3px solid transparent}
#sites span{font-weight:550}
#sites small{color:var(--muted);font:13px/1.5 Arial,sans-serif}
#sites a:hover,#sites .partner{background:#dcecdf}
#sites [aria-current=true]{color:white;background:#176159;border-left-color:var(--accent)}
#sites [aria-current=true] small{color:#fff}
main{padding:0 clamp(20px,2.5vw,42px) 30px;min-width:0}
#deck{display:grid;gap:28px;grid-template-columns:minmax(0,1fr)}
#deck.pair{grid-template-columns:repeat(2,minmax(0,1fr));row-gap:0}
@media(min-width:761px){
 @supports(grid-template-rows:subgrid){
  .pair article{display:grid;grid-template-rows:subgrid;grid-row:span 8;container-type:normal}
  .pair :is(.heading,figure,.quick,section,.files){container-type:inline-size}
  .pair .quick{display:grid;grid-template-columns:1fr 1fr}
  .pair figure .plan{aspect-ratio:16/9}
  .pair .details{display:contents}
 }
}
article{min-width:0;container-type:inline-size}
.heading{min-height:92px;gap:13px;flex-wrap:wrap;padding:16px 0}
h2,.choose{font-size:clamp(24px,3vw,33px);line-height:1.35;font-weight:720;letter-spacing:.025em}
.choose{border:none;background:var(--paper);max-width:55%;padding:2px 0}
.primary .choose{display:none}
.heading p{color:var(--muted);font-size:14px}
.heading small{font:11px monospace;display:block;letter-spacing:.1em;margin-bottom:3px}
.open{margin-left:auto;padding:9px 15px;border:1px solid #286d60;border-radius:5px;text-decoration:none;
font-size:14px;font-weight:650;color:#185e52;white-space:nowrap}
.open:hover{color:white;background:var(--dark)}
.scene{width:100%;aspect-ratio:16/9;position:relative;display:block;border-radius:6px;overflow:hidden;background:#172e2a}
.scene img{display:block;object-fit:contain;width:100%;height:100%;cursor:zoom-in}
/* Keep labels and navigation sharp while the two viewports change independently. */
:root{view-transition-name:none}
.primary .scene{view-transition-name:primary-scene}
.secondary .scene{view-transition-name:secondary-scene}
::view-transition-group(*){animation-duration:320ms;animation-timing-function:ease-in-out}
.plan{background-color:#edf1e9;background-image:radial-gradient(#c0cec6 .7px,transparent .85px);background-size:15px 15px}
.plan svg{width:100%;height:100%;display:block;position:absolute;inset:0}
.plan path{vector-effect:non-scaling-stroke;stroke-width:1;fill-rule:evenodd}
.plan .extent{stroke:#396055;stroke-width:1.2;stroke-dasharray:4 3;fill:none}
.plan .north,.plan .key{position:absolute;z-index:1;pointer-events:none}
.north{right:20px;top:14px;font:700 13px Arial;text-align:center}
.north i{display:block;background:linear-gradient(90deg,#113d38 50%,#75a399 50%);width:22px;height:25px;
clip-path:polygon(50% 0,100% 100%,50% 75%,0 100%);margin-top:4px}
.key{left:18px;bottom:18px;background:#fffefae8;padding:11px 14px;border-radius:4px;font-size:12px;line-height:1.8}
.legend{gap:5px;margin:3px 0}
.legend i{width:13px;height:10px}
.caption{flex-wrap:wrap;gap:6px 18px;font-size:13px;min-height:44px;padding:9px 0}
.caption span{margin-right:auto;color:var(--muted)}
.caption a,.files a{text-decoration:none;font-weight:550}
.caption a:hover,.files a:hover{text-decoration:underline}
.quick{align-items:start;justify-content:space-between;flex-wrap:wrap;border-block:1px solid var(--line);padding:18px 0;gap:18px}
dt,.notes,.files,footer{font-size:13px;color:var(--muted)}
dd{font:600 clamp(21px,3.1cqw,32px)/1.22 Arial,sans-serif;letter-spacing:-.03em;margin-top:5px}
dd small{font:13px sans-serif;letter-spacing:0;margin-left:5px}
.details{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));column-gap:42px}
section{padding:22px 0;border-bottom:1px solid var(--line)}
h3{font-size:17px;margin:0 0 12px}
table{border-collapse:collapse;text-align:right;line-height:2;width:100%;white-space:nowrap}
th,td{padding:3px 0 3px 6px}
th{font-size:12px;color:var(--muted);font-weight:500}
th:first-child,td:first-child{text-align:left;padding-left:0}
td:last-child{font-weight:650}
.row,.files{justify-content:space-between;gap:9px}
.row{padding:5px 0}
.row b{font-weight:560}
.notes{line-height:1.85;margin-top:10px}
.files{flex-wrap:wrap;gap:7px 16px;padding:14px 0}
.files code{font:11px/1.7 monospace;margin-right:auto;overflow-wrap:anywhere}
footer{border-top:1px solid var(--line);padding:18px 0;line-height:1.85}
@media(max-height:800px) and (min-width:931px){
 aside{padding-top:16px}#sites h3{margin-top:11px}#sites a{padding-block:6px}.heading{min-height:80px}
}
@media(max-width:1120px){.brand small{display:none}.workspace{grid-template-columns:192px minmax(0,1fr)}aside{padding-inline:10px}}
@media(max-width:930px){
 aside,.primary h2{display:none}.primary .choose{display:block}.workspace{display:block}
 .bar{gap:10px}.bar button{padding-inline:12px}.brand{gap:9px}
}
@media(max-width:760px){
 .bar{flex-wrap:wrap;padding:10px 14px;gap:9px}
 h1{font-size:16px}.brand b{font-size:18px}.brand svg{width:28px}
 .modes{order:1;width:100%;justify-content:space-between}
 .modes button{flex:1}.bar button{font-size:13px;padding-inline:8px;min-height:34px}
 main{padding-inline:14px}.heading{min-height:78px}
 #deck.pair{grid-template-columns:minmax(0,1fr);container-type:inline-size}
 .pair article{display:contents;container-type:normal}
 .pair .primary .heading{order:-4}.pair .primary figure{order:-3}
 .pair .secondary .heading{order:-2}.pair .secondary figure{order:-1}
 .pair .quick::before{content:attr(data-site);grid-column:1/-1;font-size:19px;font-weight:700}
}
@container(max-width:720px){
 .details{display:block}.quick{display:grid;grid-template-columns:1fr 1fr}
 .heading{gap:9px}.open{padding:8px 10px;font-size:13px}.heading p{font-size:13px}
 .caption{gap:6px 12px;font-size:12px}.key{font-size:11px;padding:7px 9px;bottom:10px;left:10px}
}
@container(max-width:520px){
 .heading p,.key{display:none}h2,.choose{font-size:23px}.plan{aspect-ratio:4/3}
 .north{right:10px;top:10px;font-size:11px}.north i{width:17px;height:19px}
 .files code{width:100%}td{font-size:13px}
}
</style>
<header><div class="bar">
  <div class="brand">
    <svg width="34" height="34" viewBox="0 0 32 32" aria-hidden="true">
      <path d="M2 23L11 7L22 11L30 3M3 11L17 18L29 14M11 30L18 17L24 28" stroke="#eff7ec" stroke-width="2.2" fill="none"/>
      <circle cx="17" cy="18" r="4.7" fill="#ffb273" stroke="#103b37" stroke-width="1.8"/>
    </svg>
    <b>OMG</b><h1>都市图集</h1><small>METROPOLITAN ATLAS</small>
  </div>
  <nav class="modes" id="modes" aria-label="预览视角"></nav>
  <button id="compare" aria-pressed="false">
    <svg width="17" height="17" viewBox="0 0 18 18" fill="none" stroke="currentColor" stroke-width="1.5" aria-hidden="true">
      <rect x="1" y="2" width="16" height="14" rx="1"/><path d="M9 2V16"/>
    </svg>并排对比
  </button>
</div></header>
<div class="workspace">
  <aside>
    <div class="groups"><b id="count"></b><span>建成区 km²</span></div>
    <nav id="sites" aria-label="样区目录"></nav>
  </aside>
  <main>
    <div id="deck" aria-live="polite"></div>
    <footer>地名用于说明规划参考范围。地形、道路与建筑由 OMG 在自研行星上生成。各图按自身范围缩放，面积由引擎按球面计算。
    各样区独立运行，规划人口与岗位按容量分配，尚未模拟个人活动。打开七图层地图可查看城区分区、建筑密度、道路层级、人口、就业、公共空间和城乡腹地。</footer>
    <noscript>请启用 JavaScript 查看图集。各样区目录内也提供独立地图、JSON 和 CSV。</noscript>
  </main>
</div>
<script id="catalog" type="application/json">@data@</script>
<script>
'use strict';
const el=id=>document.getElementById(id);
const studies=JSON.parse(el('catalog').textContent);
el('catalog').remove();
const find=key=>studies.find(s=>s.study===key);
const format=(value,n=0)=>value.toLocaleString('zh-CN',{minimumFractionDigits:n,maximumFractionDigits:n});
const km2=x=>format(x,2)+' km²';
const pct=x=>format(100*x,1)+'%';
const row=(label,value)=>`<div class="row"><span>${label}</span><b>${value}</b></div>`;
const views={top:'俯视',street:'街景',skyline:'天际线',map:'规划图'};
const colors=['#add9bf','#74b7a3','#349083','#16645d','#0d413e'];
const modes=Object.keys(views).filter(k=>k==='map'||studies.some(s=>s.images[k]));
const link=(path,label)=>`<a href="${path}" target="_blank" rel="noopener">${label} ↗</a>`;
const film={'descent.mp4':'▶ 俯冲至街道','crossing.mp4':'▶ 穿越城区','fringe.mp4':'▶ 田间到城里','districts.mp4':'▶ 城区切换'};
let primary, partner, view;

function map(s){
  const {bounds:[x,y,w,h],scope,extent,districts,centers}=s.outline;
  const unit=Math.max(w,h)/600;
  return `<a class="scene plan" aria-label="${s.labels[1]}城区规划强度，打开七图层地图"
       href="${s.study}/index.html" target="_blank" rel="noopener">
    <svg aria-hidden="true" viewBox="${x-unit*34} ${y-unit*34} ${w+unit*68} ${h+unit*68}">
      <path fill="#dfdfc9" stroke="#85988a" d="${scope}"/>
      ${districts.map(([value,path])=>`<path fill="${colors[Math.min(4,Math.floor(value*5))]}"
             stroke="#faf9ec" d="${path}"><title>城区规划强度 ${format(value,3)}</title></path>`).join('')}
      <path class="extent" d="${extent}"/>
      ${centers.map(([cx,cy,core])=>`<circle cx="${cx}" cy="${cy}" r="${unit*(core?10:5.5)}"
        fill="${core?'#ffad6b':'#143e39'}" stroke="white" stroke-width="${2*unit}"/>`).join('')}
    </svg>
    <span class="north">N<i></i></span>
    <div class="key"><b>城区规划强度</b>
      <div class="legend">低 ${colors.map(c=>`<i style="background:${c}"></i>`).join('')} 高</div>
      <span style="color:#c15b14">●</span> 主中心　● 次中心<br>┄ 开发边界
    </div>
  </a>`;
}

function gallery(s){
  const image=s.images[view],base=s.study+'/';
  const body=image?`<a class="scene" href="${base+view}.png" target="_blank" rel="noopener">
    <img src="${base+view}.png" alt="${s.labels[1]} · ${views[view]}"></a>`:map(s);
  const [,,w,h]=s.outline.bounds;
  const caption=image?`${image.verified?'OMG 实机回读':'外部配图 · 来源未核验'}　${image.width} × ${image.height}`:
    (view==='map'?'':'缺少该视角，显示')+`规划图 · 城区强度　局部跨度 ${format(w/1000,1)} × ${format(h/1000,1)} km`;
  return `<figure>${body}<figcaption class="caption"><span>${caption}</span>
    ${s.videos.map(name=>link(base+name,film[name])).join('')}
    ${image?.verified?link(base+view+'.log','运行日志'):''}
    ${image?link(base+view+'.png','查看原图'):link(base+'boundaries.csv','边界 CSV')}
  </figcaption></figure>`;
}

function summary(s){
  const a=s.area_km2,n=s.counts,c=s.continuity,t=s.totals;
  const source={reference:'官方参考',model:'模型推算',user:'指定目标'};
  const stats=[['建成区实算',format(a.built,2),'km²'],['桥接主城占比',pct(a.main/a.built),''],
               ['城区 / 次中心',format(n.districts)+' / '+format(n.secondary_centers),''],
               ['规划建筑',format(t.buildings),'栋']];
  const areaRows=[['built','建成区'],['development','开发边界内'],['jurisdiction','样区范围']];
  const gradients=[['density_delta','规划强度',3],['height_delta_m','平均楼高（米）',1],['far_delta','容积率',3]];
  function p95(metric,digits){return metric.contacts?format(metric.p95,digits):'—'}
  let note='按世界需求与可建设条件规划，地理试验不对应特定现实城市。';
  if(s.reference_population){
    const count=format(s.reference_population/10000,2)+' 万人';
    note=s.reference_urban_percent==null?
      `《广西统计年鉴》2024 年市区城建统计人口 ${count}，不含辖县和县级市。`:
      `2025 年末常住人口 ${count}，城镇化率 ${format(s.reference_urban_percent,2)}%。${s.labels[3]}`;
  }
  return `<dl class="quick" data-site="${s.labels[1]}">${stats.map(([k,v,u])=>`<div><dt>${k}</dt><dd>${v}<small>${u}</small></dd></div>`).join('')}</dl>
    <div class="details">
      <section><h3>规划面积</h3>
        <table><thead><tr><th>口径 · km²</th><th>目标来源</th><th>目标</th><th>球面实算</th></tr></thead>
        <tbody>${areaRows.map(([k,title])=>`<tr><td>${title}</td><td>${source[s.budget_source[k]]}</td>
          <td>${format(s.budget_km2[k],2)}</td><td>${format(a[k],2)}</td></tr>`).join('')}</tbody></table>
        <p class="notes">${note}</p>
      </section>
      <section><h3>主城连续性</h3>
        ${row('最大陆地连片',km2(a.largest_dry))}
        ${row('桥接后连续主城',km2(a.main))}
        ${row('连片数 · 陆地 → 桥接',format(c.dry_components)+' → '+format(c.main_components))}
        ${row('道路连通分量',format(c.road_components))}
        ${row('不可达中心 / 街廓',format(c.unreachable_centers)+' / '+format(c.disconnected_blocks))}
        ${row('跨行星分块路段',format(c.cross_tile_edges))}
      </section>
      <section><h3>人口与岗位</h3>
        <table><thead><tr><th>类别</th><th>需求</th><th>已分配</th><th>容量</th></tr></thead>
        <tbody><tr><td>人口</td><td>${format(s.place_residents)}</td><td>${format(t.residents)}</td><td>${format(t.resident_capacity)}</td></tr>
        <tr><td>岗位</td><td>${format(s.place_jobs)}</td><td>${format(t.jobs)}</td><td>${format(t.job_capacity)}</td></tr></tbody></table>
        ${row('公共空间',km2(a.public_space))}${row('农业用地',km2(a.farmland))}
        ${s.rural_reference.year?row('其中耕地 / 园地',format(a.cropland,2)+' / '+format(a.garden,2)+' km²'):''}
        ${row('林地',km2(a.woodland))}
        <p class="notes">${s.rural_reference.basis==='survey'?s.rural_reference.year+' 年国土调查提供农林用地基准。':
          s.rural_reference.year?'耕地按全市保有量与 2024 年播种面积推算，园地仅计果园和茶园。林地按生境推算。':
          '农业用地与林地按本地生境和农业需求推算。'}</p>
        ${row('路网总长',format(c.road_length_km,1)+' km')}
        ${row('其中机耕道',format(c.farm_track_km,1)+' km')}
        ${row('到市场的路程 · P95',c.farm_haul_m.contacts ? format(c.farm_haul_m.p95/1000,2)+' km' : '—')}
        ${row('未接入市场的耕作单元',format(c.unreachable_fields))}
      </section>
      <section><h3>城区过渡</h3>
        ${row('规划强度 · 核心 → 外围',format(c.core_density,3)+' → '+format(c.fringe_density,3))}
        <table><thead><tr><th>相邻绝对差 · P95</th><th>同城区</th><th>跨城区</th></tr></thead>
        <tbody>${gradients.map(([key,title,n])=>`<tr><td>${title}</td><td>${p95(c['within_'+key],n)}</td>
          <td>${p95(c['district_'+key],n)}</td></tr>`).join('')}</tbody></table>
        <p class="notes">比较共享街边的相邻街坊。跨区样本 ${format(c.district_density_delta.contacts)} 对。
          表中取绝对差的第 95 百分位，楼高和容积率只统计两侧都有建筑的街坊。</p>
      </section>
    </div>
    <div class="files"><code>种子 ${s.seed} · 都市 ID ${s.metro_id}<br>生成器 v${format(s.generator)} · 修订 ${s.revision}</code>
      <a href="${s.study}/summary.json" download>总表 JSON ↓</a>
      <a href="${s.study}/districts.csv" download>城区 CSV ↓</a>
      <a href="${s.study}/centers.csv" download>中心 CSV ↓</a>
    </div>`;
}

function article(s,second){
  const [,name,tag]=s.labels;
  const list=studies.filter(r=>r!==(second?primary:partner));
  return `<article class="${second?'secondary':'primary'}">
    <div class="heading">
      ${second?'':`<h2>${name}</h2>`}
      <select class="choose" aria-label="${second?'对照样区':'当前样区'}">
        ${list.map(r=>`<option value="${r.study}" ${r===s?'selected':''}>${r.labels[1]}</option>`).join('')}
      </select>
      <p><small>${s.study.toUpperCase()}</small>${tag}</p>
      <a class="open" href="${s.study}/index.html" target="_blank" rel="noopener">七图层地图 ↗</a>
    </div>
    ${gallery(s)}${summary(s)}
  </article>`;
}

const route=(s,m,b)=>'#'+s.study+'/'+m+(b?'/'+b.study:'');
function render(){
  const [a,m,b]=location.hash.slice(1).split('/');
  primary=find(a)||studies[0];
  partner=b!==primary.study?find(b):null;
  view=modes.includes(m)?m:Object.keys(primary.images)[0]||'map';
  el('compare').setAttribute('aria-pressed',Boolean(partner));
  el('deck').classList.toggle('pair',Boolean(partner));
  el('deck').innerHTML=article(primary,false)+(partner?article(partner,true):'');
  document.querySelector('.primary .choose').onchange=e=>location.hash=route(find(e.target.value),view,partner);
  if(partner)document.querySelector('.secondary .choose').onchange=e=>location.hash=route(primary,view,find(e.target.value));
  for(const btn of el('modes').children)btn.setAttribute('aria-pressed',btn.value===view);
  for(const item of el('sites').querySelectorAll('a')){
    const s=find(item.dataset.study);
    item.setAttribute('aria-current',s===primary);
    item.classList.toggle('partner',s===partner);
    item.href=route(s,view,s===partner?primary:partner);
  }
  document.title=primary.labels[1]+(partner?' × '+partner.labels[1]:'')+' · OMG 都市图集';
}
el('compare').hidden=studies.length<2;
el('compare').onclick=()=>{
  const next=studies.find(s=>s!==primary&&s.study==='xiangzhou')||studies.find(s=>s!==primary);
  location.hash=route(primary,view,partner?null:next);
};
el('count').textContent=studies.length+' 个样区';
for(const group of new Set(studies.map(s=>s.labels[0]))){
  const items=studies.filter(s=>s.labels[0]===group);
  el('sites').insertAdjacentHTML('beforeend',`<h3>${group}</h3>`+items.map(s=>`<a data-study="${s.study}">
    <span>${s.labels[1]}</span><small>${format(s.area_km2.built,2)}</small></a>`).join(''));
}
for(const name of modes){
  const btn=document.createElement('button');
  btn.value=name;btn.textContent=views[name];
  btn.onclick=()=>location.hash=route(primary,name,partner);
  el('modes').append(btn);
}
const reduced=matchMedia('(prefers-reduced-motion: reduce)');
let transition;
function changeView(){
  transition?.skipTransition();
  const picker=document.activeElement?.closest('article')?.classList.contains('secondary')
    ?'.secondary .choose':document.activeElement?.matches('.choose')?'.primary .choose':null;
  const update=()=>{
    render();
    if(picker)document.querySelector(picker)?.focus({preventScroll:true});
    if(picker!=='.secondary .choose')scrollTo(0,0);
  };
  if(!document.startViewTransition||reduced.matches){update();return}
  transition=document.startViewTransition(async()=>{
    update();
    // Wait for both local images. A missing file must not trap navigation.
    await Promise.allSettled(Array.from(el('deck').querySelectorAll('img'),im=>im.decode()));
  });
}
window.addEventListener('hashchange',changeView);
render();
</script>
</html>'''

if __name__ == '__main__':
    main()
