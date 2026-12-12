"""Check a complete small atlas through the public command line."""
import csv
from io import StringIO
from pathlib import Path
import subprocess
import sys
from xml.etree import ElementTree

exe = Path(sys.argv[1])


def export(mode):
    return subprocess.check_output(
        [exe, mode, '--seed', '0', '--region-level', '2', '--population', '3000000'],
        text=True, timeout=45)


data = export('regions')
assert export('regions') == data
rows = list(csv.DictReader(StringIO(data)))
assert len(rows) == 96
profiles = {r['id']: r for r in rows}
assert len(profiles) == len(rows)
assert sum(int(r['population']) for r in rows) == 3000000
assert all(None not in r and None not in r.values() for r in rows)
network = list(csv.DictReader(StringIO(export('corridors'))))
assert network
assert all(not profiles[e[endpoint]]['excluded']
           for e in network for endpoint in ('region_a', 'region_b'))
svg = ElementTree.fromstring(export('map'))
assert len(svg.findall(".//{*}path[@class='region']")) == len(rows)
titles = [t.text for t in svg.iter('{http://www.w3.org/2000/svg}title')]
assert {t.split('--center ')[-1] for t in titles if '--center ' in t} == {
    r['center'] for r in rows if r['center']}
for args in (['--region-level', '7'], ['--population', '-1'], ['--seed', '1x']):
    result = subprocess.run([exe, *args], capture_output=True, timeout=10)
    assert result.returncode == 1
