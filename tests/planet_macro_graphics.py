"""Validate offscreen readback and ground support through real runtime entry points."""
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

exe, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix="macro-", dir=out) as tmp:
    root = Path(tmp)
    command = [str(exe), "--planet", "--headless", "--frames", "1",
               "--validation", "--size", "768x512", "--seed", "74821"]
    def run(name, options):
        capture = root / (name + ".ppm")
        cp = subprocess.run(command + options + ["--capture", str(capture)],
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=260)
        (out / (name + ".log")).write_text(cp.stdout)
        if cp.returncode or re.search(r"Validation Error|VUID-", cp.stdout):
            raise AssertionError(cp.stdout)
        image = capture.read_bytes()
        if not image.startswith(b"P6\n") or len(image)<768*512*3:
            raise AssertionError("runtime did not read a planet frame back")
        print(name, hashlib.sha256(image).hexdigest())
        return image, cp.stdout
    terrain = ["--terrain-only", "--site", "globe"]
    legacy, _ = run("legacy", terrain)
    off, _ = run("off", terrain + ["--planet-ai", "off"])
    if legacy != off:
        raise AssertionError("procedural off mode changed legacy image bytes")
    slot = root / "legacy-state"
    run("saved", terrain + ["--world-state", str(slot)])
    _, resumed = run("resumed", terrain + ["--world-state", str(slot), "--ai-effort", "low"])
    if "Planet macro tier=" in resumed:
        raise AssertionError("detail effort changed legacy checkpoint identity")
    low, _ = run("low", terrain + ["--ai-effort", "low"])
    ultra, _ = run("ultra", terrain + ["--ai-effort", "ultra"])
    if len({legacy, low, ultra}) != 3:
        raise AssertionError("admitted macro tiers did not alter rendered terrain")
    _, log = run("ground", ["--planet-ai", "on", "--region-level", "3", "--route", "land-coast"])
    if not all(s in log for s in ("origin_altitude=1e+07", "Published region=", "Coastal touchdown altitude=1.75",
                                  "collision_support=1 water=0")):
        raise AssertionError("globe-to-coastal-ground replay did not land on real ground")
    if os.environ.get("OMG_REQUIRE_COASTAL_ENTER")=="1" and "Coastal Enter selection" not in log:
        raise AssertionError("the camera did not pass through the shared Return selection handler")
