"""Cross Harbor by road, deliver five orders, rest overnight, return by G101."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1]).resolve()
out = Path(sys.argv[2]).resolve()
out.mkdir(exist_ok=True)


def launch(path, mode, frames, *flags):
    cmd = [exe, "--planet", "--play", "--study", "industrial-city",
           "--headless", "--validation", "--size", "1280x720",
           "--world-save", path, "--frames", str(frames), *flags,
           "--profile", out / (mode + ".csv")]
    # Take each renderer's peak separately. RUSAGE_CHILDREN in the parent
    # would include the previous launch, including the warmup traversal.
    with (out / (mode + ".log")).open("w") as log:
        with subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT) as child:
            _, status, usage = os.wait4(child.pid, 0)
            child.returncode = os.waitstatus_to_exitcode(status)
    r = subprocess.CompletedProcess(cmd, child.returncode, (out / (mode + ".log")).read_text())
    print(mode, "peak_rss_KiB", usage.ru_maxrss)
    print(r.stdout, flush=True)
    if mode == "showcase":
        files = sorted((path.parent / "seq").glob("*.ppm"))
        for i, file in enumerate(files):
            data = file.read_bytes()
            assert data.startswith(b"P6\n1280 720\n255\n") and len(set(data[24:])) > 60
            (out / f"{i+1:02}.ppm").write_bytes(data)
    r.check_returncode()
    assert "core and synchronization validation requested" in r.stdout or "[DX12] debug layer enabled" in r.stdout
    assert "[Vulkan validation]" not in r.stdout and "VUID-" not in r.stdout
    assert f"Rendered={frames} " in r.stdout
    return r.stdout


with tempfile.TemporaryDirectory() as folder:
    slot = Path(folder) / "m8.world"
    log = launch(slot, "showcase", 8, "--city-quality", "high",
                 "--civilization-replay", "--capture-sequence", slot.parent / "seq")
    assert len(list((slot.parent / "seq").glob("*.ppm"))) == 8
    assert log.count("[Civilization] frame=") == 8 and "[Civic meshes]" in log
    records = [line for line in log.splitlines() if line.startswith("[Civilization] frame=")]
    for i, (pay, receipts) in enumerate(zip((0, 0, 18000, 68000, 105000, 105000, 105000, 105000),
                                              (0, 0, 1, 2, 5, 5, 5, 5))):
        assert records[i].startswith(f"[Civilization] frame={i} ")
        assert records[i].endswith(f"cents={pay} receipts={receipts}")
    assert "hour=20 " in records[5] and "wet=1" in records[6]
    assert slot.read_bytes().startswith(b"OMG-WORLD-3 ") and b"industrial-city/8" in slot.read_bytes()
    for mode in ("low", "high"):
        street = slot.with_suffix("." + mode)
        street.write_bytes(Path(str(slot) + ".street").read_bytes())
        run = launch(street, mode, int(os.environ.get("OMG_PROFILE_FRAMES", 2)),
                     "--city-quality", mode)
        assert "[Civic view] quality=" + ("0" if mode == "low" else "2") in run
