"""Fly overseas and back, take W1, then verify independent restarts."""
from pathlib import Path
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1]).resolve()
out = Path(sys.argv[2]).resolve()
out.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    slot = Path(tmp) / "m7.world"
    common = [exe, "--play", "--validation", "--headless", "--size", "1280x720", "--world-save", slot]
    result = subprocess.run(common + ["--planet", "--study", "industrial-city", "--aviation-replay",
        "--frames", "8", "--capture-sequence", Path(tmp)/"seq", "--profile", out/"profile.csv"],
        text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if sys.platform != "win32":
        import resource
        print("aviation_peak_rss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)
    print(result.stdout, flush=True)
    (out/"aviation.log").write_text(result.stdout)
    files = sorted((Path(tmp)/"seq").glob("*.ppm"))
    for i, file in enumerate(files):
        data = file.read_bytes()
        assert data.startswith(b"P6\n1280 720\n255\n") and len(set(data[24:])) > 60
        (out / f"{[1,2,3,5,4,6,7,8][i]:02}.ppm").write_bytes(data)
    result.check_returncode()
    assert len(files) == 8 and result.stdout.count("[Voyage] frame=") == 8
    assert "core and synchronization validation requested" in result.stdout or "[DX12] debug layer enabled" in result.stdout
    assert result.stdout.count("[Air resume]")==6 and "[Global meshes]" in result.stdout
    assert "z=10800" in result.stdout and "cents=600000 qualified=1 checks=15" in result.stdout
    assert "Rendered=8 " in result.stdout
    assert slot.read_bytes().startswith(b"OMG-WORLD-3 ") and b"industrial-city/8" in slot.read_bytes()
    restart = subprocess.run(common + ["--settlement","study-industrial-city","--frames","1"],
        text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    print(restart.stdout)
    restart.check_returncode()
    for tag in (".climb",".cruise",".approach",".pilot",".ferry"):
        ride=subprocess.run(common[:-1]+[str(slot)+tag,"--settlement","study-industrial-city","--frames","1"],text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
        print(ride.stdout)
        ride.check_returncode()
        assert "Rendered=1 " in ride.stdout
        assert "[Vulkan validation]" not in ride.stdout and "VUID-" not in ride.stdout
    for log in (result.stdout, restart.stdout):
        assert "[Vulkan validation]" not in log and "VUID-" not in log
