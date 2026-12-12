"""Exercise the live Vulkan path and compare deterministic planet submissions."""
import csv
import json
from pathlib import Path
import subprocess
import sys

binary, folder = Path(sys.argv[1]), Path(sys.argv[2])
folder.mkdir(parents=True, exist_ok=True)


def run(name, *args, frames=4):
    output = folder / (name + ".ppm")
    stats = folder / (name + ".csv")
    log = folder / (name + "-tiles.csv")
    output.unlink(missing_ok=True)
    cmd = [str(binary), "--headless", "--planet", "--validation", "--frames", str(frames),
           "--planet-stats", str(stats), "--capture", str(output), "--tile-log", str(log), *args]
    proc = subprocess.run(cmd, timeout=90, stderr=subprocess.PIPE, text=True)
    print(proc.stderr, file=sys.stderr)
    proc.check_returncode()
    with output.open("rb") as f:
        assert f.readline().strip() == b"P6"
        w, h = map(int, f.readline().split())
        assert f.readline().strip() == b"255"
        image = f.read()
    assert len(image) == w*h*3 and len(set(image)) > 16
    with stats.open() as f:
        rows = list(csv.DictReader(f))
    assert sum(r["phase"] == "run" for r in rows) == frames
    assert max(int(r["uploads"]) for r in rows) <= 16
    assert all(0 < int(r["visible"]) <= int(r["resident"]) <= 450
               for r in rows if r["phase"] == "run")
    with log.open() as f:
        active = [r for r in csv.DictReader(f) if r["epoch"] == rows[-1]["epoch"]]
    assert sum(4.**-int(t["level"]) for t in active) == 6.
    output.with_suffix(".json").write_text(json.dumps({
        "command": cmd, "resolution": [w,h], "device": proc.stderr,
        "shaders": json.loads((binary.parent/"shaders/manifest.json").read_text())}, indent=2))
    return image, rows


def changed(a, b):
    assert len(a) == len(b)
    return sum(abs(x-y) > 5 for x,y in zip(a,b))/len(a)


globe, _ = run("globe")
far, _ = run("far", "--far-origin")
assert changed(globe,far) < .0001
edge, _ = run("edge", "--site", "edge")
grid, _ = run("grid", "--site", "edge", "--tile-debug")
assert changed(edge, grid) > .4
_, steps = run("walk", "--route", "walk", frames=32)
assert float(steps[-1]["walk_m"]) > 5.
_, crossing = run("cross", "--route", "cross", frames=70)
assert {r["face"] for r in crossing} == {"0", "4"}
