"""Real game runtime GPU gate. Every capture is P6 read back from Vulkan."""
import hashlib
from pathlib import Path
import re
import subprocess
import sys

runtime, output = sys.argv[1], Path(sys.argv[2])
output.mkdir(parents=True, exist_ok=True)


def capture(mode, view, floors=5):
    path = output / f"{mode}-{view}.ppm"
    path.unlink(missing_ok=True)
    proc = subprocess.run(
        [runtime, "--highrise", "--mode", mode, "--floors", str(floors), "--seed", "4",
         "--headless", "--validation", "--play", "--highrise-view", view,
         "--size", "480x320", "--capture", str(path)],
        capture_output=True, text=True, timeout=72)
    log = proc.stderr + proc.stdout
    path.with_suffix(".log").write_text(log)
    print(log, flush=True)
    proc.check_returncode()
    assert "core and synchronization validation requested" in log or "[DX12] debug layer enabled" in log
    assert any(f"[{api}] offscreen" in log for api in ("Vulkan", "DX12")) and "Rendered=1 " in log
    assert "Validation Error" not in log and "Validation reported errors" not in log
    assert re.search(r"props=[1-9][0-9]+ .*instance_batches=[1-9]", log)
    if mode == "office":
        assert re.search(r"commercial=[1-9]", log)
    else:
        assert re.search(r"residential_a=[1-9][0-9]* residential_b=[1-9]", log)
    visible = re.search(r"visible_props=(\d+) total_props=(\d+)", log)
    assert visible and 0 < int(visible[1]) < int(visible[2]), "No useful floor/room culling"
    if view != "exterior":
        assert re.search(rf"Highrise tour={view} ticks=[1-9]{{1}}", log)
    with path.open("rb") as f:
        assert f.readline().strip() == b"P6"
        assert f.readline().strip() == b"480 320"
        assert f.readline().strip() == b"255"
        pixels = f.read()
    assert len(pixels) == 480*320*3 and len(set(pixels)) >= 38
    return hashlib.sha256(pixels).hexdigest()


cases = (("apartment", "exterior"), ("office", "lobby"),
         ("apartment", "apartment"), ("office", "office"), ("office", "meeting"))
hashes = [capture(mode, view) for mode, view in cases]
assert len(set(hashes)) == len(cases)
print(dict(zip(cases, hashes, strict=True)))

for args, error in (
    (("--highrise", "--floors", "3"), "4..6"),
    (("--highrise", "--floors", "7"), "4..6"),
    (("--highrise", "--mode", "retail"), "apartment or office"),
    (("--highrise", "--planet"), "conflicting highrise"),
    (("--highrise", "--hillside-house"), "conflicting highrise"),
    (("--mode", "office"), "require --highrise"),
):
    result = subprocess.run([runtime, *args, "--headless", "--frames", "1"],
                            text=True, capture_output=True, timeout=8)
    assert result.returncode and error in result.stderr, result.stderr
