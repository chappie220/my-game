"""Read the offscreen Vulkan target across districts, farm approaches and street descent."""
import csv
import json
import math
from pathlib import Path
import re
from statistics import mean, median
import subprocess
import sys
from tempfile import TemporaryDirectory

runtime, exporter, outputs = map(lambda p: Path(p).resolve(), sys.argv[1:])
outputs.mkdir(parents=True, exist_ok=True)


def run(program, *args, valid=True):
    if program == runtime:
        args = ('--headless', '--fps', '30', *args)
    result = subprocess.run([program, *args], capture_output=True, text=True, timeout=180)
    log = result.stdout + result.stderr
    assert 'VUID-' not in log and 'Validation Error' not in log, log
    if valid:
        assert result.returncode == 0, log
        if program == runtime:
            assert any(f"[{api}] offscreen " in log for api in ("Vulkan", "DX12")) and "swapchain" not in log.lower(), log
    else:
        assert result.returncode > 0 and result.stderr, (args, log)
    return log


def attributes(log, line):
    return [dict(re.findall(r'(\w+)=([^ ]+)', row))
            for row in log.splitlines() if row.startswith(line)]


def image(path):
    with path.open('rb') as stream:
        assert stream.readline().strip() == b'P6'
        w, h = map(int, stream.readline().split())
        assert w >= 320 and h >= 180 and stream.readline().strip() == b'255'
        pixels = stream.read()
        assert len(pixels) == w * h * 3
        # Coprime stride samples every channel, without requiring NumPy.
        sample = pixels[::47]
        assert len(set(sample)) > 34, path
        return sample


def capture(name, *scene, sequence=0):
    n = sequence or 6
    path = (tmp / name) if sequence else outputs / (name + '.ppm')
    if not sequence:
        path.unlink(missing_ok=True)
    profile = outputs / (name + '.csv')
    profile.unlink(missing_ok=True)
    log = run(runtime, '--size', '640x360', '--validation',
              '--frames', str(n), '--profile', profile,
              '--capture-sequence' if sequence else '--capture', path, *scene)
    (outputs / (name + '.log')).write_text(log, encoding='utf-8')
    rows = list(csv.DictReader(profile.open(encoding='utf-8')))
    assert len(rows) == n and all(int(row['visible']) > 0 for row in rows)
    assert all(math.isfinite(float(row['frame_ms'])) and int(row['device_local_bytes']) > 0
               for row in rows)
    survey, = attributes(log, 'Metropolitan id=')
    assert int(survey['buildings']) > 0 and float(survey['main_km2']) > 0
    if not sequence:
        image(path)
        return log, survey

    assert len(list(path.glob('*.ppm'))) == n
    deltas, brightness = [], []
    first = prev = None
    for i in range(n):
        current = image(path / f'{i:05d}.ppm')
        brightness.append(sum(current) / len(current))
        if prev is not None:
            assert len(prev) == len(current)
            deltas.append(sum(abs(a-b) for a, b in zip(current, prev)) / len(current))
        else:
            first = current
        prev = current
    assert sum(abs(a-b) for a, b in zip(first, prev)) / len(prev) > 12
    # Check both full-screen flashes and localized jumps compared with the
    # moving camera on either side. An eased endpoint can legitimately stop.
    assert max(abs(a-b) for a, b in zip(brightness, brightness[1:])) < 13
    if 'metro-descent' in scene and n >= 181:
        # This overview has no pages to prewarm. The first GPU submission
        # must be the visible city, with no earlier timing sample.
        startup, = attributes(log, '[INFO] Settlement startup_ms=')
        assert startup['submissions'] == '1', startup
        assert float(rows[0]['previous_gpu_ms']) == -1, rows[0]
        # The initial 4% hold and the first eased step share a lens. A
        # projection switch here shifts roofs even at nearly zero velocity.
        start = int(.04 * (n-1))
        assert max(deltas[:start+1]) < 1.1, (name, deltas[:start+2])
    for i in range(4, n-5):
        baseline = mean(deltas[i-4:i] + deltas[i+1:i+5])
        assert deltas[i] < max(8., 1.85 * baseline), (name, i, deltas[i], baseline)
    print(name, 'frames', n, 'delta median/max', median(deltas), max(deltas))
    return log, survey


def matches(runtime_survey, summary):
    assert runtime_survey['id'] == summary['metro_id']
    assert runtime_survey['revision'] == summary['revision']
    assert runtime_survey['place'] == summary['place_id']
    assert abs(float(runtime_survey['built_km2']) - summary['area_km2']['built']) < .0001
    assert int(runtime_survey['buildings']) == summary['totals']['buildings']


def fringe(study):
    name = 'fringe-' + study
    frames = 241
    log, survey = capture(name, '--settlement', 'metro-' + study, '--route',
                          'metro-fringe', sequence=frames)
    trip, = attributes(log, 'Metro fringe')
    assert int(survey['fields']) and int(trip['frames']) == frames
    assert 0 < float(trip['haul_m']) < float(trip['distance_m'])
    assert int(trip['first_street']) and int(trip['streets']) > 4
    first = attributes(log, 'Metro stream')[0]
    assert int(first['plots']) > 0 and 0 < int(first['building']) <= 12
    stops = attributes(log, 'Metro waypoint')
    assert stops[0]['frame'] == '0' and stops[0]['pattern'] == 'Farmland'
    assert stops[0]['cell'] == trip['field'] and stops[-1]['cell'] == trip['urban']
    assert stops[-1]['pattern'] == 'Urban'
    market = next(s for s in stops if s['cell'] == trip['service'])
    assert market['pattern'] in ('Village', 'Farm')
    assert 0 < int(market['frame']) < int(stops[-1]['frame']) < frames
    assert all(35 < float(s['altitude_m']) < 200 for s in (stops[0], market))
    for label, i in (('field', 0), ('market', int(market['frame'])), ('urban', frames - 1)):
        (tmp / name / f'{i:05d}.ppm').replace(outputs / f'{name}-{label}.ppm')
    return survey


def district_camera(atlas, role, label, mode, *scene):
    with (atlas / 'districts.csv').open(encoding='utf-8') as rows:
        district = next(d for d in csv.DictReader(rows) if d['role'] == role)
    log, survey = capture(label, *scene, '--district', district['district_id'])
    matches(survey, json.loads((atlas / 'summary.json').read_text(encoding='utf-8')))
    camera, = attributes(log, 'Metro camera')
    assert camera['camera'] == str(mode) and camera['role'] == role
    assert camera['center'] == district['center_id']
    assert camera['district'] == district['district_id']
    if mode == 3:
        assert int(camera['street']) > 0
        levels = attributes(log, 'Metro stream')[-1]
        assert 0 < int(levels['building']) <= 12 and int(levels['pages']) <= 288
    return camera


with TemporaryDirectory(dir=outputs) as staging:
    tmp = Path(staging)
    for args in (('--target', 'nan'), ('--jurisdiction', '0'), ('--extra-centers', '33'),
                 ('--target', '4', '--target', '5'), ('--route', 'metro-nonexistent')):
        run(runtime, '--frames', '4', '--settlement', 'metro', *args, valid=False)
    run(runtime, '--frames', '4', '--settlement', 'metro-xiangzhou',
        '--target', '150', valid=False)
    run(runtime, '--frames', '4', '--settlement', 'metro-guangzhou',
        '--route', 'metro', '--orthographic', valid=False)
    for conflict in (('--frames', '1'), ('--frames', '3', '--orthographic'),
                     ('--frames', '3', '--city-view', 'street'),
                     ('--frames', '3', '--move-camera'),
                     ('--frames', '3', '--route', 'fixed')):
        log = run(runtime, '--settlement', 'metro-xiangzhou', '--route', 'metro-fringe',
                  *conflict, valid=False)
        assert 'metro route' in log or 'duplicate metropolitan' in log
    log = run(runtime, '--settlement', 'global', '--route', 'metro-fringe',
              '--frames', '3', valid=False)
    assert 'metropolitan camera requires' in log
    sequence = tmp / 'unused'
    for arg in ('--graph', '--profile', '--city-edits'):
        log = run(runtime, '--settlement', 'metro', '--frames', '2',
                  '--capture-sequence', sequence, arg,
                  sequence / 'unused' / '..' / '00000.ppm', valid=False)
        assert 'conflicting capture sequence path' in log and not sequence.exists()
    alias = tmp / 'link'
    alias.symlink_to(sequence.name, target_is_directory=True)
    log = run(runtime, '--settlement', 'metro', '--frames', '2',
              '--capture-sequence', sequence, '--graph', alias / '00000.ppm', valid=False)
    assert 'dangling output directory symlink' in log and not sequence.exists()
    for arg in ('--tile-log', '--world-state'):
        log = run(runtime, '--planet', '--frames', '2', '--capture-sequence', sequence,
                  arg, sequence / 'output', valid=False)
        assert 'conflicting capture sequence path' in log and not sequence.exists()
    for invalid in ('-1', '0', '4.5', '123x', '18446744073709551616'):
        log = run(runtime, '--settlement', 'metro', '--district', invalid, valid=False)
        assert '--district requires' in log
    for conflict in (('--settlement', 'global'), ('--settlement', 'metro', '--district', '2'),
                     ('--settlement', 'metro', '--city-view', 'bridge'),
                     ('--settlement', 'metro', '--route', 'metro-fringe'),
                     ('--settlement', 'metro', '--route', 'metro-descent'),
                     ('--settlement', 'metro', '--move-camera')):
        log = run(runtime, '--district', '1', '--frames', '3', *conflict, valid=False)
        assert '--district' in log
    town = ('--population', '750000', '--region-level', '2', '--target', '14',
            '--development', '20')
    log = run(runtime, '--frames', '3', '--validation', '--settlement', 'metro',
              '--route', 'metro-fringe', *town, '--jurisdiction', '20', valid=False)
    assert 'metro-fringe requires a working field' in log
    custom = (*town, '--jurisdiction', '60', '--extra-centers', '3')
    run(exporter, 'global', *custom, tmp / 'custom')
    _, survey = capture('custom', '--settlement', 'metro', *custom, '--orthographic')
    custom_summary = json.loads((tmp / 'custom/summary.json').read_text(encoding='utf-8'))
    matches(survey, custom_summary)
    district_camera(tmp / 'custom', 'Core', 'custom-district', 0,
                    '--settlement', 'metro', '--center', custom_summary['place_id'],
                    *custom, '--orthographic')

    run(exporter, 'xiangzhou', tmp / 'coast')
    coast = json.loads((tmp / 'coast/summary.json').read_text(encoding='utf-8'))
    with (tmp / 'coast/core_lots.csv').open(encoding='utf-8') as lots:
        parcel = next(csv.DictReader(lots))['parcel_id']
    edits = tmp / 'city-edits'
    run(exporter, 'xiangzhou', '--city-edits', edits, '--parcel', parcel, '--paint', 'FE12BB')
    saved = edits.read_bytes()
    log, survey = capture('coast', '--settlement', 'metro-xiangzhou', '--city-view', 'street',
                          '--city-edits', edits)
    matches(survey, coast)
    assert survey['edited'] == '1' and saved == edits.read_bytes()
    street = attributes(log, 'Metro stream')[-1]
    assert 0 < int(street['building']) <= 12 and int(street['pages']) <= 288
    assert 0 < int(street['facades']) < int(survey['buildings'])
    assert int(street['proxies']) > 0

    run(exporter, 'guangzhou', tmp / 'guangzhou')
    city = ('--settlement', 'metro-guangzhou')
    core = district_camera(tmp / 'guangzhou', 'Core', 'core-street', 3,
                           *city, '--city-view', 'street')
    industry = district_camera(tmp / 'guangzhou', 'Industry', 'industry-street', 3,
                               *city, '--city-view', 'street')
    assert core['street'] != industry['street']
    district_camera(tmp / 'guangzhou', 'Agriculture', 'farm-overview', 0, *city)
    district_camera(tmp / 'coast', 'Village', 'village-skyline', 1,
                    '--settlement', 'metro-xiangzhou', '--city-view', 'skyline')
    mismatch = run(runtime, '--frames', '1', '--validation',
                   '--settlement', 'metro-xiangzhou', '--district', core['district'], valid=False)
    assert 'unknown district ' + core['district'] in mismatch

    log, survey = capture('crossing', '--settlement', 'metro-guangzhou', '--route', 'metro',
                          sequence=121)
    start, = attributes(log, 'Metro traverse')
    assert start['from'] != start['to'] and float(start['distance_m']) > 500
    crossings = attributes(log, 'Metro crossing')
    before = next(int(c['frame']) for c in crossings if c['district'] == start['from'])
    after = next(int(c['frame']) for c in crossings if c['district'] == start['to'])
    assert 0 <= before < after < 120
    assert 1431.83 <= float(survey['built_km2']) < 1432.2
    _, bridge = capture('bridge', '--settlement', 'metro-guangzhou', '--city-view', 'bridge')
    assert bridge['revision'] == survey['revision']
    log, landing = capture('landing', '--settlement', 'metro-xiangzhou',
                           '--route', 'metro-descent', sequence=181)
    matches(landing, coast)
    assert [v['camera'] for v in attributes(log, 'Metro camera')] == ['0', '3']
    levels = attributes(log, 'Metro stream')
    assert levels[0]['pages'] == '0' and int(levels[-1]['facades']) > 0
    assert not attributes(log, 'Metro endpoint')
    # Two samples leave no time for a fade. Both ends must still be complete.
    short = tmp / 'endpoints'
    log = run(runtime, '--validation', '--size', '640x360', '--frames', '2',
              '--capture-sequence', short, '--settlement', 'metro-xiangzhou',
              '--route', 'metro-descent')
    assert len(list(short.glob('*.ppm'))) == 2
    assert image(short / '00000.ppm') != image(short / '00001.ppm')
    assert int(attributes(log, 'Metro endpoint')[0]['extra_steps']) > 0
    assert attributes(log, 'Metro stream')[-1]['facades'] == levels[-1]['facades']
    matches(fringe('xiangzhou'), coast)
    inland = fringe('guangzhou')
    assert inland['revision'] == survey['revision']
    fringe('nanning')

    # A center on the actual planet must identify the same city as a direct
    # demand-driven plan. No budget or named-study overrides on this path.
    center = '14891676709917541022'
    reference = run(exporter, 'global', '--center', center)
    log, actual = capture('planet', '--planet', '--center', center)
    assert f"metro_id={actual['id']} revision={actual['revision']}" in reference
    assert actual['place'] == center and f"layout={actual['revision']}" in log
    assert int(attributes(log, 'Metro stream')[-1]['proxies']) > 0
