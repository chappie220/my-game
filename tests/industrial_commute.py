"""Drive the public industrial route and reopen the same world through its alias."""
from pathlib import Path
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1]).resolve()
out = Path(sys.argv[2]).resolve()
out.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    slot = Path(tmp) / "route.world"
    seq = Path(tmp) / "commute"
    common = [exe, "--validation", "--headless", "--size", "1280x720", "--world-save", slot]
    cmd = common + ["--planet", "--play", "--study", "industrial-city", "--industrial-replay",
                    "--frames", "8", "--capture-sequence", seq, "--profile", out / "profile.csv"]
    result = subprocess.run(cmd, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if sys.platform != "win32":
        import resource
        print("commute_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)
    (out / "replay.log").write_text(result.stdout)
    print(result.stdout, flush=True)
    for i, file in enumerate(sorted(seq.glob("*.ppm"))):
        data = file.read_bytes()
        assert data.startswith(b"P6\n1280 720\n255\n") and len(set(data[24:])) > 60
        (out / f"{i+1:02}.ppm").write_bytes(data)
    result.check_returncode()
    log = result.stdout
    assert "core and synchronization validation requested" in log or "[DX12] debug layer enabled" in log
    assert "[Vulkan validation]" not in log and "VUID-" not in log
    assert log.count("[Commute] frame=") == 8 and "Rendered=8 " in log
    assert "rework=1 qualified=1 cents=15000 receipts=1" in log
    assert len(list(seq.glob('*.ppm'))) == 8
    assert slot.read_bytes().startswith(b"OMG-WORLD-3 ")
    restart = subprocess.run(common + ["--settlement","study-industrial-city","--play","--frames","1"],
                             text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    print(restart.stdout)
    restart.check_returncode()
    assert "[Vulkan validation]" not in restart.stdout and "revision=9" in restart.stdout
    conflict = subprocess.run(common + ["--planet","--play","--frames","1"],text=True,capture_output=True)
    assert conflict.returncode and "industrial world requires" in conflict.stderr
