"""Exercise study export through the public CLI, including an unwritable path."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from xml.etree import ElementTree as ET

exe = Path(sys.argv[1]).resolve()
layers = 'land profile settlements roads agriculture industry green density'.split()


def export(key, path):
    subprocess.run([exe, 'study', key, path], check=True, timeout=90,
                   stdout=subprocess.DEVNULL)
    data = {name: (path / f'{name}.svg').read_bytes() for name in layers}
    sheets = {name: ET.fromstring(raw) for name, raw in data.items()}
    identities = set()
    for svg in sheets.values():
        assert svg.tag == '{http://www.w3.org/2000/svg}svg'
        assert svg.get('data-study') == key
        identities.add((int(svg.get('data-plan')), int(svg.get('data-layout'))))
        assert svg.find('.//{*}g/{*}path') is not None
        for line in svg.findall('.//{*}path'):
            path_data = line.get('d').lower()
            assert path_data.startswith('m') and 'nan' not in path_data and 'inf' not in path_data
    assert len(identities) == 1 and all(next(iter(identities)))
    assert len({svg.find('{*}title').text for svg in sheets.values()}) == len(layers)
    return data, sheets


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    first, mixed = export('gx-mixed', root / 'mixed')
    assert first == export('gx-mixed', root / 'second')[0]
    for view in mixed.values():
        assert view.find(".//{*}path[@data-id]") is not None
    assert mixed['density'].findall(".//{*}path/{*}title")
    assert not export('polar', root / 'ice')[1]['density'].findall(".//{*}path[@data-id]")
    for scene, feature in [('pass', '隧道'), ('crossing', '桥梁')]:
        sheet = export(scene, root / scene)[1]['roads']
        assert any(t.text.startswith(feature) for t in sheet.findall('.//{*}path/{*}title'))
    _, atlas = export('world', root / 'atlas')
    cells = atlas['profile'].findall('.//{*}path[@data-id]')
    assert len({cell.get('data-id') for cell in cells}) == len(cells) == 6 * 16 * 16
    assert len(atlas['roads'].findall('.//{*}path[@data-id]')) > len(cells)
    blocked = root / 'blocked'
    blocked.write_text('existing data')
    result = subprocess.run([exe, 'study', 'gx-mixed', blocked],
                            capture_output=True, timeout=90)
    assert result.returncode > 0 and blocked.read_text() == 'existing data'
