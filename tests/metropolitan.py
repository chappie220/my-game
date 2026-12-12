"""Read the public CLI and verify the same plan reaches all offline layers."""
import csv
import json
import math
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

exe = Path(sys.argv[1]).resolve()


def run(*args, valid=True):
    result = subprocess.run([exe, *args], capture_output=True, text=True, timeout=240)
    if valid:
        assert result.returncode == 0, result.stderr
    else:
        assert result.returncode > 0 and result.stderr, args
    return result.stdout


def rows(path):
    with path.open(encoding='utf-8', newline='') as stream:
        table = list(csv.DictReader(stream))
    assert table and all(None not in row and None not in row.values() for row in table)
    return table


def check_motion(folder):
    """Opt in with OMG_METRO_BROWSER=/path/to/chrome. Keep the real offline canvas."""
    browser = os.environ['OMG_METRO_BROWSER']
    # Drive the browser's own event handlers with deterministic animation timestamps.
    page = (folder / 'index.html').read_text(encoding='utf-8')
    setup = """<script>
    window.onerror=message=>document.body.dataset.failure=message;
    const rafQueue=[];
    const preference=Object.assign(new EventTarget(),{matches:false});
    window.matchMedia=()=>preference;
    window.requestAnimationFrame=f=>rafQueue.push(f);
    </script>"""
    checks = """<script>
    (()=>{
      const check=(ok,message)=>{if(!ok)throw Error(message);};
      const step=t=>rafQueue.splice(0).forEach(f=>f(t));
      const choose=i=>{select.value=i;select.dispatchEvent(new Event('change'));};
      const here=()=>[cx,cy,scale].join(',');
      const start=performance.now();
      step(start);
      const initial=here();
      choose(0);
      const prefix=S.study==='global'?'':'./build/release/omg_runtime --settlement metro-'+S.study+' ';
      check(el('command').textContent===prefix+'--district '+districts[0].id,'district ID');
      step(start+16);
      step(start+185);
      const middle=here();
      check(initial!==middle&&rafQueue.length,'no intermediate frame');
      choose(1);
      check(here()===middle&&select.value==='1','retarget jumped');
      check(el('command').textContent===prefix+'--district '+districts[1].id,'stale ID');
      step(start+200);
      canvas.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight'}));
      const manual=here();
      step(start+2500);
      check(manual!==middle&&here()===manual&&!rafQueue.length,'stale motion after pan');
      el('home').click();
      step(start+2600);
      step(start+4800);
      check(here()===initial&&select.value==='-1'&&!el('command').textContent,'home');
      choose(0);
      step(start+4810);
      step(start+4900);
      canvas.dispatchEvent(new WheelEvent('wheel',{deltaY:-1,cancelable:true}));
      const zoomed=here();
      step(start+6500);
      check(zoomed===here()&&!rafQueue.length,'stale motion after wheel');
      preference.matches=true;
      choose(0);
      step(start+7000);
      check(!rafQueue.length&&here()!==initial&&here()!==zoomed,'reduced motion');
      document.body.dataset.motion='passed';
    })();
    </script>"""
    with TemporaryDirectory() as tmp:
        probe = Path(tmp) / 'probe.html'
        probe.write_text(page.replace('<script id="plan"', setup + '<script id="plan"', 1)
                         .replace('</html>', checks + '</html>'), encoding='utf-8')
        result = subprocess.run([browser, '--headless', '--disable-gpu', '--no-first-run',
                                 '--disable-background-networking', '--user-data-dir=' + tmp,
                                 '--dump-dom', probe.as_uri()], capture_output=True, timeout=90)
        # Chrome may quote a single non-UTF-8 byte in a platform diagnostic.
        assert result.returncode == 0, result.stderr.decode('utf-8', errors='backslashreplace')
        dom = result.stdout.decode('utf-8')
        assert '<body data-motion="passed">' in dom, dom.partition('<body')[2][:160]


def check(folder):
    stdout = run('guangzhou', folder)
    stats = json.loads((folder / 'summary.json').read_text(encoding='utf-8'))
    assert stats['study'] == 'guangzhou' and stats['schema'] == 1
    for field in ('metro_id', 'revision', 'seed', 'place_id', 'source_plan', 'profile_id'):
        assert isinstance(stats[field], str) and stats[field].isdecimal()
    assert f"metro_id={stats['metro_id']} " in stdout
    assert stats['budget_km2'] == {'built': 1431.83, 'development': 2135, 'jurisdiction': 7434.4}
    fit = stats['floor_fit']
    assert 0 < fit['housing'] <= 4 and 0 < fit['workplace'] <= 3 and 0 <= fit['infill'] <= 1
    assert set(stats['budget_source'].values()) == {'reference'}
    area, counts = stats['area_km2'], stats['counts']
    assert 0 < area['largest_dry'] <= area['main'] <= area['built'] + 1e-6
    assert 1431.8 < area['built'] < area['development'] < area['jurisdiction']
    assert 0 <= stats['core_offset_m'] < 5000
    assert 0 < area['farmland'] <= stats['farmland_budget_km2']
    assert math.isclose(area['farmland'], area['cropland'] + area['garden'])
    ref = stats['rural_reference']
    assert ref['basis'] == 'survey' and ref['year'] == 2025
    for key, expected in [('cropland', 520.196586), ('garden', 1001.625366), ('woodland', 2594.655469)]:
        assert abs(ref[key + '_km2'] - expected) < 1e-6
        assert abs(area[key] - expected) < .14
    assert math.isclose(ref['paddy_preference'] * ref['cropland_km2'], 322.291131)
    assert math.isclose(ref['tea_preference'] * ref['garden_km2'], .54289)
    assert 0 < sum(c['planted_km2'] for c in stats['crops']) < area['farmland']
    assert len({c['crop'] for c in stats['crops']}) == len(stats['crops']) >= 3
    assert all(c['plots'] > 0 and c['irrigation_l_day'] >= 0 for c in stats['crops'])
    assert counts['secondary_centers'] > 1 and counts['bridges'] > 0
    assert sum(stats['street_segments'].values()) == counts['streets']
    assert math.isclose(sum(stats['public_space_km2'].values()), area['public_space'])
    assert stats['continuity']['road_components'] == 1
    assert stats['continuity']['cross_tile_edges'] > 0
    assert stats['continuity']['unreachable_fields'] == 0
    assert 0 < stats['continuity']['farm_track_km'] < stats['continuity']['road_length_km']
    trips = rows(folder / 'farm_routes.csv')
    legs_by_cell = {r['cell_id']: r for r in trips}
    assert len(legs_by_cell) == len(trips)
    assert math.isclose(sum(float(r['field_km2']) for r in trips), area['farmland'])
    lengths = []
    for row in trips:
        if row['market_cell_id'] == '0':
            assert float(row['field_km2']) == 0
            continue
        path, leg = set(), row
        length = 0.
        while True:
            assert leg['cell_id'] not in path
            path.add(leg['cell_id'])
            assert len({leg['street_' + str(k)] for k in range(1, 5)}) == 4
            length += float(leg['meters'])
            if leg['next_cell_id'] == row['market_cell_id']:
                break
            node = leg['to_node']
            leg = legs_by_cell[leg['next_cell_id']]
            assert node == leg['from_node']
        lengths.append(length)
    haul = stats['continuity']['farm_haul_m']
    assert len(lengths) == haul['contacts'] > 0
    assert math.isclose(max(lengths), haul['maximum'])
    assert math.isclose(sorted(lengths)[math.ceil(.95 * len(lengths)) - 1], haul['p95'])
    assert all(math.isfinite(t) and t >= 0 for t in stats['timing_ms'].values())
    districts, centers = rows(folder / 'districts.csv'), rows(folder / 'centers.csv')
    district_ids = {d['district_id'] for d in districts}
    center_ids = {c['center_id'] for c in centers}
    assert len(district_ids) == len(districts) == counts['districts']
    assert len(center_ids) == len(centers) == counts['centers']
    assert sum(int(c['secondary']) for c in centers) == counts['secondary_centers']
    assert all(c['district_id'] in district_ids and -90 <= float(c['latitude_deg']) <= 90
               and -180 <= float(c['longitude_deg']) <= 180 for c in centers)
    assert all(d['center_id'] in center_ids and float(d['area_km2']) > 0 for d in districts)
    continuity = stats['continuity']
    assert continuity['within_density_delta']['contacts'] + continuity['district_density_delta']['contacts'] == continuity['adjacent_density_delta']['contacts']
    for field in ('district_height_delta_m', 'core_height_delta_m', 'within_far_delta', 'district_far_delta'):
        metric = continuity[field]
        assert metric['contacts'] > 0 and 0 < metric['mean'] <= metric['maximum']
        assert 0 < metric['p95'] <= metric['maximum']
    route = stats['external_route']
    legs = rows(folder / 'access.csv')
    assert route['center_id'] in center_ids and route['region'] != stats['region']
    assert len(legs) == route['segments'] and legs[0]['from_node'] == route['start_node']
    assert legs[-1]['to_node'] == route['destination'] and route['seconds'] > 0
    assert all(a['to_node'] == b['from_node'] for a, b in zip(legs, legs[1:]))
    assert math.isclose(sum(float(e['meters']) for e in legs), route['meters'])
    assert any(e['corridor_id'] != '0' for e in legs)
    assert sum(e['transfer'] == '1' for e in legs) == 1
    assert all((float(e['meters']) == 0) == (e['transfer'] == '1') for e in legs)
    lots = rows(folder / 'core_lots.csv')
    assert all(float(e['height_m']) > 0 for e in lots)
    assert len({e['parcel_id'] for e in lots}) == len(lots)
    totals = stats['totals']
    for field in ('residents', 'resident_capacity', 'jobs', 'job_capacity', 'buildings', 'services'):
        assert sum(int(d[field]) for d in districts) == totals[field], field
    for field in ('public_space_m2', 'footprint_m2', 'floor_area_m2'):
        assert math.isclose(sum(float(d[field]) for d in districts), totals[field]), field
    for sector in totals['sectors']:
        assert sum(int(d[sector['sector'] + '_jobs']) for d in districts) == sector['assigned']
        assert sum(int(d[sector['sector'] + '_capacity']) for d in districts) == sector['capacity']
    assert sum(s['assigned'] for s in totals['sectors']) == totals['jobs']
    edges = rows(folder / 'boundaries.csv')
    assert {e['layer'] for e in edges} == {'jurisdiction', 'development', 'district'}
    assert {e['id'] for e in edges if e['layer'] == 'district'} == district_ids
    html = (folder / 'index.html').read_text(encoding='utf-8')
    assert 'https://' not in html and 'http://' not in html
    assert all(label in html for label in ('城区分区', '建筑密度', '道路层级', '人口', '就业', '公共空间', '城乡腹地'))
    data = json.loads(html.split('<script id="plan" type="application/json">', 1)[1].split('</script>', 1)[0])
    assert data['summary'] == stats
    assert {d['id'] for d in data['districts']} == district_ids
    assert sum(len(d['edge']) for d in data['districts']) == sum(e['layer'] == 'district' for e in edges)
    assert len(data['centers']) == counts['centers']
    assert len(data['nodes']) == counts['nodes']
    assert len(data['roads']) == counts['streets']
    assert len(data['blocks']) == counts['blocks']
    assert sum(c[10] >= 3 for c in data['cells']) == counts['built_neighborhoods']
    assert sum(b[5] for b in data['blocks']) == totals['buildings']
    assert sum(c[15] for c in data['cells']) == totals['residents']
    assert sum(c[16] for c in data['cells']) == totals['jobs']
    assert all(0 <= c[18] <= 1000 for c in data['cells'])
    for tag, key in enumerate(('cropland', 'garden', 'woodland'), 1):
        parcels = [c for c in data['cells'] if c[17] == tag]
        assert parcels and all(c[10] == (1 if tag == 3 else 2) for c in parcels)
        assert abs(sum(c[12] for c in parcels) - area[key] * 1e6) <= .5 * len(parcels)
    assert len({c[18] for c in data['cells'] if c[17] == 3}) > 100
    # Each map block was rounded to the nearest square metre for serialization.
    occupied = [b[4] for b in data['blocks'] if b[5] or b[7]]
    assert abs(sum(occupied) - area['built'] * 1e6) <= 0.5 * len(occupied)
    assert all(0 <= j < counts['nodes'] for b in data['blocks'] for j in b[:4])
    assert all(0 <= a < counts['nodes'] and 0 <= b < counts['nodes'] and a != b
               for a, b, kind, flags in data['roads'])
    assert {r[2] for r in data['roads']} == set(range(8))
    assert sum(bool(r[3] & 4) for r in data['roads']) == counts['rail_reservations'] > 0
    assert sum(bool(r[3] & 32) for r in data['roads']) == counts['farm_tracks'] > 0


def check_census():
    world = ('global', '--region-level', '2', '--population', '750000')
    run(*world, '--target', '20', '--development', '20.00001',
        '--jurisdiction', '60', valid=False)
    run(*world, '--target', '20', '--development', '20.2', '--jurisdiction', '60')
    table = list(csv.DictReader(run(*world, '--census').splitlines()))
    assert len(table) == len({r['place_id'] for r in table}) > 1
    assert len({r['metro_id'] for r in table}) == len(table)
    assert sum(int(r['residents']) for r in table) == 750000
    assert any(r['parent_id'] != '0' for r in table)
    for r in table:
        assert None not in r and None not in r.values() and r['status'] == 'ok'
        assert r['road_components'] == r['main_components'] == '1'
        assert r['assigned_residents'] == r['residents'] and r['assigned_jobs'] == r['jobs']
        assert float(r['core_offset_m']) >= 0 and float(r['planning_ms']) >= 0
    first = table[0]
    summary = run(*world, '--center', first['place_id'])
    for key in ('metro_id', 'revision', 'buildings'):
        assert f'{key}={first[key]}' in summary.split()
    for conflict in (('--census',), ('--center', first['place_id']), ('--extra-centers', '1'),
                     ('--target', '25'), ('--city-edits', 'x'), ('atlas',)):
        run(*world, '--census', *conflict, valid=False)
    run('guangzhou', '--census', valid=False)


check_census()
with TemporaryDirectory() as tmp:
    out = Path(tmp) / 'atlas'
    check(out)
    if os.environ.get('OMG_METRO_BROWSER'):
        check_motion(out)
        custom = Path(tmp) / 'custom'
        run('global', '--region-level', '2', '--population', '750000', '--target', '20', custom)
        check_motion(custom)
    other = Path(tmp) / 'coastal'
    run('xiangzhou', other)
    coast = json.loads((other / 'summary.json').read_text(encoding='utf-8'))
    assert coast['budget_source'] == {'built': 'model', 'development': 'model', 'jurisdiction': 'reference'}
    assert coast['budget_km2']['jurisdiction'] == 539.76
    ref = coast['rural_reference']
    assert ref['basis'] == 'protection_and_orchards' and ref['year'] == 2024
    assert 'woodland_km2' not in ref and coast['area_km2']['woodland'] > 0
    assert math.isclose(ref['cropland_km2'], 59.06 * 5561 / 230644)
    assert math.isclose(ref['garden_km2'], 4098 / 1500)
    assert math.isclose(ref['paddy_preference'], 340 / 5561)
    assert coast['reference_population'] == 1443500 and coast['reference_urban_percent'] == 99.93
    journal = Path(tmp) / 'changes.city'
    lot = rows(other / 'core_lots.csv')[0]['parcel_id']
    verify = ('xiangzhou', '--city-edits', journal)
    write = (*verify, '--parcel', lot)
    for cmd in (verify, write, (*write, '--paint', 'af123z'),
                (*write, '--paint', 'f1'), (*write, '--demolish', '--paint', '000000'),
                (*verify, '--parcel', '0', '--demolish'), (*write, '--demolish', other)):
        run(*cmd, valid=False)
        assert not journal.exists()
    assert 'journal_revision=1' in run(*write, '--paint', 'FFa044')
    changed = journal.read_bytes()
    assert lot.encode() in changed and b'CITY1' in changed
    assert 'edited_parcels=1' in run(*verify)
    run('guilin', '--city-edits', journal, '--parcel', lot, '--demolish', valid=False)
    assert changed == journal.read_bytes()
    assert 'journal_revision=2' in run(*write, '--demolish')
    assert journal.read_bytes().startswith(changed)
    # A change of planning scale keeps the same urban identity, but moves
    # the street grid. A log for the original grid must never be redirected.
    grid = Path(tmp) / 'small'
    archive = Path(tmp) / 'small.city'
    run('global', grid, '--target', '49')
    old = rows(grid / 'core_lots.csv')[0]['parcel_id']
    run('global', '--target', '49', '--city-edits', archive, '--parcel', old, '--demolish')
    recorded = archive.read_bytes()
    run('global', '--target', '50', '--city-edits', archive, valid=False)
    assert recorded == archive.read_bytes()
    assert 'edited_parcels=1' in run('global', '--target', '49', '--city-edits', archive)
    first = (out / 'summary.json').read_bytes()
    run('guangzhou', out, valid=False)
    assert (out / 'summary.json').read_bytes() == first
    for cmd in ((), ('invalid-study',), ('guangzhou', '--seed', '1'), ('global', '--seed'),
                ('global', '--seed', '3', '--seed', '4'), ('global', '--region-level', '7'),
                ('global', '--target', 'nan'), ('global', '--development', '1234x'),
                ('global', '--jurisdiction', '-1'), ('global', '--extra-centers', '3.5'),
                ('global', '--center', '18446744073709551616'),
                ('global', '--population', '0')):
        run(*cmd, valid=False)
