"""Run mine, dispatch and repair orders in the same slot, then restart via the alias."""
from pathlib import Path
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1]).resolve()
out = Path(sys.argv[2]).resolve()
out.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    slot = Path(tmp) / "m4.world"
    common = [exe, "--play", "--validation", "--headless", "--size", "1280x720", "--world-save", slot]
    result = subprocess.run(common + ["--planet", "--study", "industrial-city", "--energy-replay",
        "--frames", "8", "--capture-sequence", Path(tmp)/"seq", "--profile", out/"profile.csv"],
        text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if sys.platform != "win32":
        import resource
        print("energy_peak_rss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)
    print(result.stdout, flush=True)
    (out/"energy.log").write_text(result.stdout)
    files = sorted((Path(tmp)/"seq").glob("*.ppm"))
    for i, file in enumerate(files):
        data = file.read_bytes()
        assert data.startswith(b"P6\n1280 720\n255\n") and len(set(data[24:])) > 60
        (out / f"{i+1:02}.ppm").write_bytes(data)
    result.check_returncode()
    assert len(files) == 8 and result.stdout.count("[Energy] frame=") == 8
    assert "core and synchronization validation requested" in result.stdout or "[DX12] debug layer enabled" in result.stdout
    assert "pause=2 ore=1" in result.stdout and "pause=128 ore=1" in result.stdout
    assert "cents=67000 receipts=3" in result.stdout and "Rendered=8 " in result.stdout
    assert slot.read_bytes().startswith(b"OMG-WORLD-3 ") and b"industrial-city/8" in slot.read_bytes()
    restart = subprocess.run(common + ["--settlement","study-industrial-city","--frames","1"],
        text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    print(restart.stdout)
    restart.check_returncode()
    for log in (result.stdout, restart.stdout):
        assert "[Vulkan validation]" not in log and "VUID-" not in log
