"""Check surveyed handoff and restart the public runtime on the same slot."""
import math
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

runtime = Path(sys.argv[1]).resolve()
captures = Path(sys.argv[2]).resolve()
captures.mkdir(parents=True, exist_ok=True)
base = [runtime, "--planet", "--play", "--headless", "--validation", "--size", "960x640",
        "--ai-effort", "low"]
for legacy in ("--world-state", "--home-state", "--environment-log"):
    result = subprocess.run([*base, "--frames", "1", "--world-save", "slot", legacy, "other"],
                            capture_output=True, text=True, timeout=10)
    assert result.returncode and "--world-save requires" in result.stderr, result.stderr


def render(slot, *args, frames=1):
    result = subprocess.run([*base, "--frames", str(frames), "--world-save", slot, *args],
                            capture_output=True, text=True, timeout=300)
    log = result.stdout + result.stderr
    print(log, flush=True)
    result.check_returncode()
    assert not re.search(r"Validation Error|VUID-", log)
    assert any(f"[{api}] offscreen" in log for api in ("Vulkan", "DX12")) and f"Rendered={frames} " in log
    layout, roads, total = map(int, re.search(
        r"Published region=\d+ place=\d+ layout=(\d+) roads=(\d+) buildings=(\d+)", log).groups())
    published, kept, replaced, edges = map(int, re.search(
        r"\[SurveyCity\] layout=(\d+) buildings=(\d+) replaced=(\d+) roads=(\d+)", log).groups())
    assert layout == published and roads == edges and kept > 0 and kept + replaced == total
    return log


def restart(slot, grounded, indoor=False):
    first = slot.read_bytes()
    lines = first.decode().splitlines()
    assert lines[0].startswith("OMG-WORLD-3 ")
    pose = lines[1].split()
    assert pose[0] == "1" and int(pose[8]) == grounded
    assert len(lines[2].split()) == 28  # appearance, active quest and three counters
    log = render(slot, "--no-hud")
    assert f"[WorldSave] restored revision=1 grounded={str(grounded).lower()} hour={pose[6]} " in log
    assert ("mode=district" in log) == grounded
    if indoor:
        assert re.search(r"\[PlanetIndoor\].*hud=false", log)
    assert Path(str(slot) + ".prev").read_bytes() == first
    second = slot.read_text().splitlines()
    assert second[0] == lines[0] and second[1].split()[0] == "2"
    assert second[2] == lines[2]
    # Only frame transforms (trig / double-precision coordinate transforms)
    # can introduce roundoff. Compare identity, visits, cars, air and doors exactly.
    district = 5 + int(lines[3])
    assert second[3:district+1] == lines[3:district+1]
    assert second[district+2:-1] == lines[district+2:-1]
    assert second[1].split()[5:] == pose[5:]
    for a, b in [(pose[1:5], second[1].split()[1:5]),
                 (lines[district+1].split(), second[district+1].split())]:
        assert len(a) == len(b) and all(math.isclose(float(x), float(y), abs_tol=1e-10, rel_tol=0)
                                         for x, y in zip(a, b)), (a, b)


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    sequence = root / "sequence"
    flight = root / "flight"
    log = render(flight, "--route", "unified-handoff", "--capture-sequence", sequence, frames=3)
    poses = re.findall(r"\[PlanetUnified\] mode=.*? up=(\S+) heading=(\S+)", log)
    assert len(poses) == 2 and poses[0] == poses[1] and "altitude=65 " in log
    assert re.findall(r"\[SurveyDraw\] lens=(\w+) layout=(\d+)", log)[0][0] == "street"
    views = dict(re.findall(r"\[SurveyDraw\] lens=(\w+) layout=(\d+)", log))
    assert views["street"] == views["flight"]
    shutil.copy(sequence / "00001.ppm", captures / "01_street_city_continuity.ppm")
    shutil.copy(sequence / "00002.ppm", captures / "02_takeoff_matching_city.ppm")
    restart(flight, False)

    car = root / "car"
    log = render(car, "--xiangzhou-view", "roam", "--capture", captures / "03_road_drive_roam.ppm")
    assert float(re.search(r"\[SurveyDrive\] x=(\S+)", log)[1]) > 110
    assert car.read_text().splitlines()[2].split()[-4] == "2"
    restart(car, True)

    home = root / "home"
    log = render(home, "--xiangzhou-view", "survey-home", "--capture",
                 captures / "04_indoor_climate_hud.ppm", frames=2)
    entered = re.search(r"\[SurveyHome\] entered=(\d+)", log)[1]
    samples = re.findall(rf"\[PlanetIndoor\] building={entered} .*?CO2_ppm=(\S+) hud=true", log)
    assert len(samples) == 2 and float(samples[0]) != float(samples[1]), samples
    restart(home, True, indoor=True)
