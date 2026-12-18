"""Exercise both depth modes on a single offscreen graphics device."""
import csv
from pathlib import Path
import re
import subprocess
import sys
import tempfile

runtime = Path(sys.argv[1]).resolve()
route = ["--route", "unified-handoff"]
base = ["--planet", "--play", "--headless"]
for args, diagnostic in [
    (["--planet", "--headless", *route], "unified-handoff requires"),
    ([*base, *route, "--frames", "2"], "unified-handoff requires"),
    ([*base, "--study", "industrial-city", "--planet-ai", "on"], "fixed survey"),
    ([*base, "--terrain-only"], "conflicting planet play"),
    ([*base, "--settlement", "plain"], "conflicting planet play"),
    ([*base, "--xiangzhou-view", "missing"], "conflicting Xiangzhou"),
    (["--planet", "--home-state", "profile"], "walking options require"),
]:
    result = subprocess.run([runtime, *args], capture_output=True, text=True, timeout=10)
    assert result.returncode and diagnostic in result.stderr, (args, result.stderr)

with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    stats, images = root / "planet.csv", root / "frames"
    result = subprocess.run(
        [runtime, *base, *route, "--frames", "3", "--validation", "--ai-effort", "low",
         "--size", "960x640", "--planet-stats", stats, "--capture-sequence", images],
        capture_output=True, text=True, timeout=300,
    )
    log = result.stdout + result.stderr
    print(log)
    result.check_returncode()
    assert "Planet macro tier=" not in log, "layout effort changed the legacy play world"
    assert not re.search(r"Validation Error|VUID-", log)
    assert sum(log.count(f"[{api}] offscreen 960x640") for api in ("Vulkan", "DX12")) == 1
    assert re.findall(r"\[PlanetUnified\] mode=(\w+)", log) == ["orbit", "district", "orbit"]
    poses = re.findall(r"\[PlanetUnified\] mode=.*? up=(\S+) heading=(\S+)", log)
    assert len(poses) == 2 and poses[0] == poses[1]
    layout = re.search(r"Published region=\d+ place=\d+ layout=(\d+)", log)[1]
    assert f"mode=district frame=1 layout={layout} " in log
    with stats.open() as stream:
        frames = [r for r in csv.DictReader(stream) if r["phase"] == "run"]
    assert [float(r["altitude"]) for r in frames] == [10000000, 1.75, 65]
    assert int(frames[1]["visible"]) > 0
    captures = [p.read_bytes() for p in sorted(images.glob("*.ppm"))]
    assert len(captures) == len(set(captures)) == 3
    assert all(p.startswith(b"P6\n960 640\n255\n") for p in captures)
