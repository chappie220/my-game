"""Verify the real global entry, six diagnostic layers and multi-region travel."""
from pathlib import Path
import re
import subprocess
import sys

runtime, folder = map(Path, sys.argv[1:])
folder.mkdir(parents=True, exist_ok=True)


def capture(name, *args, frames=3):
    path = folder / (name + '.ppm')
    path.unlink(missing_ok=True)
    proc = subprocess.run([runtime, '--headless', *args, '--frames', str(frames), '--validation',
                           '--capture', path], text=True, capture_output=True,
                          timeout=150)
    (folder / (name + '.log')).write_text(proc.stdout + proc.stderr)
    proc.check_returncode()
    assert f'Rendered={frames} ' in proc.stderr and any(f"[{api}] offscreen " in proc.stderr for api in ("Vulkan", "DX12"))
    header, size, maximum, pixels = path.read_bytes().split(b'\n', 3)
    assert header == b'P6' and maximum == b'255'
    w, h = map(int, size.split())
    assert len(pixels) == 3*w*h
    return proc.stdout, pixels


log, globe = capture('world', '--settlement', 'global')
assert 'Published region=' not in log
assert int(re.search(r'centers=(\d+)', log)[1]) > 100
plain = capture('bare', '--planet', '--terrain-only')[1]
assert sum(abs(a-b) > 15 for a, b in zip(globe, plain)) > 500
layers = {capture(f'layer-{i}', '--planet', '--world-layer', str(i))[1]
          for i in range(7)}
assert len(layers) == 7 and globe in layers
text, local = capture('journey', '--planet', '--route', 'settlements', frames=74)
stops = re.findall(r'Published region=(\d+) place=(\d+) layout=(\d+) roads=(\d+) '
                   r'buildings=(\d+) fields=(\d+) regional_pages=(\d+)', text)
assert len(stops) == 7 and stops[0] == stops[-1]
assert len({row[0] for row in stops}) == 6
assert len(set(re.findall(r'landmass=(\d+)', text))) >= 2
assert all(row[6] == '5' for row in stops)
assert all(int(row[3]) and int(row[4]) for row in stops if row[1] != '0')
assert any(int(row[5]) and row[4] == '0' for row in stops)
text, distant = capture('peer', '--planet', '--center', stops[1][1])
assert f'layout={stops[1][2]} ' in text and distant != local
# A shorter tour must capture its actual final destination, not the same
# initial local page published on the first frame of both runs.
text, fields = capture('fields', '--planet', '--route', 'settlements', frames=64)
assert re.findall(r'Published region=(\d+) place=(\d+)', text)[-1] == stops[-2][:2]
assert fields != local and fields != distant
