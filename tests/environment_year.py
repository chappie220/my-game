"""Long-form release integration, driven by physical fields rather than reference pixels."""
from pathlib import Path
import csv
import re
import subprocess
import sys
import tempfile

binary = Path(sys.argv[1])
with tempfile.TemporaryDirectory() as root:
    out = Path(root)/'year.csv'
    text = subprocess.check_output([binary, '8766', out, '3', '1'], text=True)
    print(text)
    numbers = dict(re.findall(r'(\w+)=(\S+)', text))
    assert abs(float(numbers['residual_kg'])) < float(numbers['ocean_evap_kg'])*1e-10
    with out.open() as f:
        rows = list(csv.DictReader(f))
    assert len(rows) == 384
    assert any(r['co2_ppm'] and float(r['co2_ppm']) > 420 for r in rows)
    for biome in ['rainforest', 'desert', 'temperate', 'alpine', 'ice']:
        matches = [r for r in rows if r['biome'] == biome]
        assert matches, biome
        print(biome, matches[0]['tile'], len(matches))
    assert any(r['biome']=='rainforest' and abs(float(r['latitude']))<10 for r in rows)
    assert any(r['closed']=='1' for r in rows)
    assert any(float(r['snow_mm']) > 100 and r['biome']=='ice' for r in rows)
    assert any(float(r['flow_m3s'])>0 and rows[int(r['receiver'])]['ocean']=='1' for r in rows)
    assert any(float(r['erosion_kgm2']) > 0 for r in rows)
