"""Verify every exported planning region, place marker, road seam and status."""
import csv
from math import isclose
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from xml.etree import ElementTree

exe = Path(sys.argv[1]).resolve()
layers = 'settlements land urban-rural agriculture roads status'.split()


def read(path):
    with path.open(encoding='utf-8', newline='') as stream:
        rows = list(csv.DictReader(stream))
    assert all(None not in row and None not in row.values() for row in rows)
    return rows


def check(path, population):
    args = [exe, 'atlas', path, '--seed', '74821', '--region-level', '3',
            '--population', str(population)]
    subprocess.run(args, check=True, timeout=90)
    regions = read(path / 'regions.csv')
    places = read(path / 'places.csv')
    ids = {r['region'] for r in regions}
    assert len(regions) == len(ids) == 384
    assert sum(int(p['residents']) for p in places) == population
    assert sum(int(r['population']) for r in regions) == population
    assert len(places) == sum(int(r['places']) for r in regions)
    assert all(p['region'] in ids and float(p['radius_m']) > 0 for p in places)
    assert all(r['classified'] == '1' and r['state'] == 'complete' for r in regions)
    assert all(int(r['samples']) == 25 and r['reason'] for r in regions)
    assert all(int(r['dry_mask']).bit_count() == int(r['dry']) and
               int(r['usable_mask']).bit_count() == int(r['usable']) for r in regions)
    coasts = {r['region'] for r in regions if 0 < int(r['dry']) < int(r['samples'])}
    assert coasts
    assert all(not int(r['population']) for r in regions if r['excluded'])
    assert any(int(r['dry']) and not int(r['population']) for r in regions)
    page = (path / 'index.html').read_text(encoding='utf-8')
    assert all(f'data-src="{name}.svg"' in page for name in layers)
    assert page.count('data-keys=') == len(ids)
    sheets = {name: ElementTree.parse(path / f'{name}.svg') for name in layers}
    assert len({s.getroot().get('data-plan') for s in sheets.values()}) == 1
    for sheet in sheets.values():
        cells = sheet.findall('.//{*}path[@data-region]')
        assert len(cells) == len(ids)
        assert {e.get('data-region') for e in cells} == ids
        assert {e.get('data-water') for e in sheet.findall('.//{*}path[@data-water]')} == coasts
    # No inverted polar cells or wrap-around triangles across the dateline.
    area = 0
    for cell in sheets['status'].findall('.//{*}path[@data-region]'):
        points = [tuple(map(float, xy.split(','))) for xy in cell.get('d')[1:-1].split()]
        assert all(0 <= x <= 1600 and 0 <= y <= 800 for x, y in points)
        cell_area = sum(x * v - u * y for (x, y), (u, v)
                        in zip(points, points[1:] + points[:1])) / 2
        assert cell_area < 0
        area -= cell_area
    assert isclose(area, 1600 * 800)
    links = sheets['roads'].findall('.//{*}path[@data-link]')
    assert bool(links) == bool(population)
    if links:
        assert any(e.get('data-corridor') != '0' for e in links)
    for edge in links:
        xs = [float(xy.split(',')[0]) for xy in edge.get('d')[1:].split()]
        assert max(xs) - min(xs) < 800
    markers = sheets['settlements'].findall('.//{*}circle[@data-place]')
    assert {e.get('data-place') for e in markers} == {p['place'] for p in places}
    assert len(markers) == len(places)
    return args


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    cmd = check(root / 'world', 300000000)
    check(root / 'empty', 0)
    partial = root / 'partial'
    subprocess.run([exe, 'atlas', partial, '--region-level', '3',
                    '--defer-region', '122'], check=True, timeout=90)
    rows = read(partial / 'regions.csv')
    assert sum(row['classified'] == '1' for row in rows) == 383
    assert rows[122]['state'] == rows[122]['reason'] == 'cancelled'
    assert rows[122]['classified'] == rows[122]['samples'] == '0'
    assert rows[122]['population'] == '0'
    assert (partial / 'status.svg').read_bytes() != (root / 'world/status.svg').read_bytes()
    recipe = root / 'invalid.plan'
    assert subprocess.run([exe, '--save', recipe, '--defer-region', '1'],
                          capture_output=True, timeout=90).returncode > 0
    assert not recipe.exists()
    report = root / 'world' / 'regions.csv'
    original = report.read_bytes()
    assert subprocess.run(cmd, capture_output=True, timeout=90).returncode > 0
    assert report.read_bytes() == original
