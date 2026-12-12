"""Run the real GPU path with a fixed sun, an advancing clock and a recovered event log."""
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

runtime, folder = map(Path, sys.argv[1:])
folder.mkdir(parents=True, exist_ok=True)


def capture(name, hours, *options, frames=4):
    target = folder / (name + '.ppm')
    target.unlink(missing_ok=True)
    args = [str(runtime), '--headless', '--validation', '--environment', str(hours), '--site', 'walk',
            '--capture', str(target), '--frames', str(frames), *options]
    result = subprocess.run(args, capture_output=True, text=True, timeout=120)
    print(result.stderr, file=sys.stderr)
    result.check_returncode()
    with target.open('rb') as f:
        assert f.readline().strip() == b'P6'
        w, h = map(int, f.readline().split())
        assert f.readline().strip() == b'255'
        raw = f.read()
    assert len(raw) == w*h*3
    target.with_suffix('.json').write_text(json.dumps(dict(command=args, resolution=[w, h],
        diagnostics=result.stderr, shaders=json.loads((runtime.parent/'shaders/manifest.json').read_text()))))
    return raw, float(re.search(r'Environment\] hour=(\S+)', result.stderr)[1])


with tempfile.TemporaryDirectory() as temp:
    log = Path(temp)/'state'
    frozen = ['--paused', '--environment-log', str(log)]
    day, t = capture('day', 30, *frozen)
    assert t == 30
    again, t = capture('resumed', 42, *frozen)
    assert t == 30 and day == again
    night, t = capture('night', 42, '--paused')
    assert t == 42 and sum(day) > 2*sum(night)
    later, t = capture('growth', 102, '--paused')
    assert t == 102 and sum(abs(a-b)>10 for a, b in zip(day, later)) > len(day)*.003
    _, t = capture('advancing', 30, '--weather-speed', '24', '--fps', '30', frames=12)
    assert t > 31
    before = log.read_bytes()
    failed = subprocess.run([runtime, '--headless', '--environment-log', log, '--planet-stats', log,
                             '--frames', '1'], capture_output=True, timeout=30)
    assert failed.returncode and before == log.read_bytes()
