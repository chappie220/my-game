"""Accept actual Vulkan readbacks from the continuous walkable settlement."""
from hashlib import sha256
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def check_pixels(p):
    with p.open("rb") as f:
        assert f.readline().strip() == b"P6", p
        assert f.readline().strip() == b"512 320", p
        assert f.readline().strip() == b"255", p
        pixels = f.read()
    assert len(pixels) == 512 * 320 * 3 and len(set(pixels)) >= 36, p
    return sha256(pixels).hexdigest()


def main():
    runtime, folder = sys.argv[1:3]
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    base = [runtime, "--settlement", "walkable", "--seed", "4", "--headless",
            "--validation", "--size", "512x320"]
    captures = []
    with tempfile.TemporaryDirectory(dir=folder) as temporary:
        out = Path(temporary)
        for mode in ("overview", "street", "tour", "corner"):
            target = out / mode
            if mode == "tour":
                args = ["--play", "--frames", "2", "--capture-sequence", str(target)]
            else:
                args = ["--capture", str(target.with_suffix(".ppm"))]
            r = subprocess.run(base + ["--walkable-view", mode] + args,
                               capture_output=True, text=True, timeout=200)
            log = r.stderr + r.stdout
            (folder / (mode + ".log")).write_text(log)
            print(log, flush=True)
            r.check_returncode()
            assert "core and synchronization validation requested" in log or "[DX12] debug layer enabled" in log
            assert "Validation Error" not in log and "Validation reported errors" not in log
            assert "Walkable startup parcels=7 active=0 model_requests=0" in log
            assert re.search(r"Walkable (?:DX12|Vulkan) frame=0 draws=[1-9]\d*", log)
            assert re.search(r"street_props=[1-9]\d* batches=[1-9]\d*", log)
            draws = list(map(int,re.findall(r"Walkable (?:DX12|Vulkan) frame=\d+ draws=(\d+)", log)))
            if mode in {"overview","street"}:
                assert draws[0] <= (220 if mode == "overview" else 320), draws
            if mode == "overview":
                assert "loads=0 unloads=0 active=0 peak=0 models=0" in log
            if mode == "tour":
                assert "Rendered=2 " in log
                assert re.search(r"Walkable tour=mixed owner=10[12] feet=\([^\n]+,6\.57\)", log)
                assert re.search(r"Walkable tour=house owner=30[12] feet=", log)
                assert "Walkable replay=mixed" in log and "Walkable replay=house" in log
                captures += [check_pixels(target / f"{i:05}.ppm") for i in range(2)]
            else:
                assert "Rendered=1 " in log
                captures.append(check_pixels(target.with_suffix(".ppm")))
    assert len(set(captures)) == 5
    print("PASS actual GPU readbacks:", *captures)


if __name__ == "__main__":
    main()
