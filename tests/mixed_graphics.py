"""Headless Vulkan regression: consume raw GPU/CPU-Vulkan attachment readback."""
from hashlib import sha256
from pathlib import Path
import re
import subprocess
import sys


def capture(runtime, root, view):
    image = root / f"mixed-{view}.ppm"
    image.unlink(missing_ok=True)
    result = subprocess.run(
        [runtime, "--mixed-use", "--floors", "5", "--seed", "4", "--play",
         "--mixed-view", view, "--headless", "--validation", "--size", "480x320",
         "--capture", str(image)],
        text=True, capture_output=True, timeout=120)
    log = result.stderr + result.stdout
    image.with_suffix(".log").write_text(log)
    print(log, flush=True)
    result.check_returncode()
    assert "core and synchronization validation requested" in log or "[DX12] debug layer enabled" in log
    assert any(f"[{api}] offscreen" in log for api in ("Vulkan", "DX12")) and "Rendered=1 " in log
    assert "Validation Error" not in log and "Validation reported errors" not in log
    if view in {"apartment2", "apartment3"}:
        assert re.search(
            rf"tour={view} ticks=[1-9]\d* .*floor={view[-1]}\b", log
        ), "capture did not actually traverse the correct residential floor"
    with image.open("rb") as f:
        assert f.readline().strip() == b"P6"
        assert f.readline().strip() == b"480 320"
        assert f.readline().strip() == b"255"
        pixels = f.read()
    assert len(pixels) == 480 * 320 * 3 and len(set(pixels)) >= 38
    return sha256(pixels).hexdigest()


def main():
    runtime, folder = sys.argv[1:3]
    root = Path(folder)
    root.mkdir(parents=True, exist_ok=True)
    views = ("exterior", "street", "apartment2", "apartment3")
    hashes = {view: capture(runtime, root, view) for view in views}
    assert len(set(hashes.values())) == len(views), hashes
    print(hashes)


if __name__ == "__main__":
    main()
