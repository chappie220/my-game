"""Read back the normal settlement path and its diagnostic layers through Vulkan."""
from pathlib import Path
import subprocess
import sys

runtime, folder = map(Path, sys.argv[1:])
folder.mkdir(parents=True, exist_ok=True)


def capture(name, *args, settlement='plain'):
    path = folder / f'{name}.ppm'
    path.unlink(missing_ok=True)
    result = subprocess.run([runtime, '--headless', '--settlement', settlement, '--validation',
                             '--frames', '4', '--capture', path, *args],
                            check=True, stdout=subprocess.PIPE, text=True, timeout=75)
    assert 'buildings=' in result.stdout and 'buildings=0' not in result.stdout
    if settlement == 'global':
        assert 'Global plan=' in result.stdout and 'fields=' in result.stdout
        assert 'fields=0 ' not in result.stdout
    with path.open('rb') as source:
        assert source.readline().strip() == b'P6'
        w, h = map(int, source.readline().split())
        assert source.readline().strip() == b'255'
        pixels = source.read()
    assert len(pixels) == w*h*3 and len(set(pixels)) > 50
    return pixels


base = capture('village')
for view in (capture('layers', '--layers', '249'), capture('loads', '--layers', '2048'),
             capture('facade', '--move-camera')):
    assert sum(abs(x-y) > 15 for x, y in zip(base, view)) > len(base)*.005
paged = capture('town', '--rings', '2')
assert sum(abs(x-y) > 15 for x, y in zip(base, paged)) > len(base)*.05
street = capture('street', '--rings', '2', '--city-view', 'street')
junction = capture('junction', '--rings', '2', '--city-view', 'junction')
assert sum(abs(x-y) > 15 for x, y in zip(street, junction)) > len(street)*.12

capture('farm', '--seed', '0', '--region-level', '3', '--population', '500000',
        '--center', '1352963008711160736', settlement='global')
