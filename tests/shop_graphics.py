"""Real game Vulkan readback and storefront CLI isolation."""
from pathlib import Path
import hashlib
import re
import subprocess
import sys

exe, dest = sys.argv[1], Path(sys.argv[2])
dest.mkdir(parents=True, exist_ok=True)
digests = set()
for kind in ("cafe", "store"):
    for view in ("exterior", "interior"):
        ppm = dest / f"{kind}-{view}.ppm"
        ppm.unlink(missing_ok=True)
        args = [exe, "--shop", "--type", kind, "--seed", "4", "--play", "--headless",
                "--validation", "--shop-view", view, "--size", "640x432", "--capture", str(ppm)]
        result = subprocess.run(args, text=True, capture_output=True, timeout=50)
        log = result.stdout + result.stderr
        ppm.with_suffix(".log").write_text(log, encoding="utf-8")
        print(log, flush=True)
        result.check_returncode()
        assert "core and synchronization validation requested" in log or "[DX12] debug layer enabled" in log
        assert any(f"[{api}] offscreen" in log for api in ("Vulkan", "DX12")) and "Rendered=1 " in log
        assert not re.search("Validation Error|Validation reported errors|VUID-", log)
        assert f"mode={kind} floors=1 seed=4" in log and "commercial=1" in log
        if view == "interior":
            assert re.search(r"tour=interior ticks=[1-9][0-9]+ .*doors=1 floor=1", log)
        with ppm.open("rb") as stream:
            assert stream.readline().strip() == b"P6"
            assert stream.readline().strip() == b"640 432"
            assert stream.readline().strip() == b"255"
            pixels = stream.read()
        assert len(pixels) == 640*432*3 and len(set(pixels))>=32
        digests.add(hashlib.sha256(pixels).hexdigest())
assert len(digests) == 4

for args, expected in [
    (["--shop", "--type", "invalid"], "cafe or store"),
    (["--type", "cafe"], "require --shop"),
    (["--shop", "--planet"], "conflicting shop"),
    (["--shop", "--settlement", "plain"], "conflicting shop"),
    (["--shop", "--frontage-side", "up"], "south/east/north/west"),
    (["--shop", "--shop-view", "missing"], "named headless"),
]:
    result = subprocess.run([exe, *args, "--headless", "--frames", "1"],
                            text=True, capture_output=True, timeout=5)
    assert result.returncode and expected in result.stderr, result.stderr
