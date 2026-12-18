"""Real Vulkan/SDL-offscreen hillside readback plus controller replay regression."""
import hashlib
import itertools
from pathlib import Path
import re
import subprocess
import sys

runtime, directory = sys.argv[1], Path(sys.argv[2])
directory.mkdir(parents=True, exist_ok=True)


def capture(name, style, view, *options, size="384x256"):
    path = directory / (name + ".ppm")
    path.unlink(missing_ok=True)
    proc = subprocess.run([runtime, "--hillside-house", "--seed", "4", "--style", style,
                           "--headless", "--validation", "--house-view", view, *options,
                           "--size", size, "--capture", str(path)],
                          capture_output=True, text=True, timeout=70)
    trace = proc.stderr + proc.stdout
    path.with_suffix(".log").write_text(trace)
    print(trace, flush=True)
    proc.check_returncode()
    assert "core and synchronization validation requested" in trace or "[DX12] debug layer enabled" in trace
    assert any(f"[{api}] offscreen " in trace for api in ("Vulkan", "DX12")) and "swapchain" not in trace.lower()
    assert "Rendered=1 " in trace
    assert re.search(r"R2_triangles=[1-9][0-9]{3,}", trace)
    assert re.search(r"instance_batches=[1-9]", trace)
    assert "[Vulkan validation]" not in trace or "Validation Error" not in trace
    if view != "exterior":
        assert re.search(rf"Hillside tour={view} ticks=[1-9][0-9]+ walked_m=[1-9]", trace)
    if view in ("stairs", "terrace", "return"):
        assert re.search(r"climbed=[1-9]", trace)
    if view == "return":
        assert re.search(r"descended=[1-9]", trace)
    with path.open("rb") as file:
        assert file.readline().strip() == b"P6"
        w, h = map(int, file.readline().split())
        assert file.readline().strip() == b"255"
        rgb = file.read()
    assert (w, h) == tuple(map(int, size.split("x"))) and len(rgb) == w*h*3
    assert len(set(rgb)) > 40
    print(f"{name} RGB sha256={hashlib.sha256(rgb).hexdigest()}")
    return rgb


def fraction(a, b, minimum=6):
    delta = (abs(x-y) for x, y in zip(a, b))
    return sum(max(x, y, z) > minimum for x, y, z in zip(delta, delta, delta)) / (len(a)/3)


styles = ["urban_modern", "rural_cabin", "coastal_villa"]
facades = [capture(style, style, "exterior") for style in styles]
for a, b in itertools.combinations(facades, 2):
    assert fraction(a, b) > .015, "Style switch affected too few facade pixels"

base = capture("no_shadow", styles[0], "exterior", "--no-shadows")
assert fraction(facades[0], base, 4) > .007, "No observable shadow pass"

scenes = [capture(view, styles[0], view, "--play") for view in
          ("living", "flex", "stairs", "terrace", "return")]
for a, b in itertools.combinations(scenes, 2):
    assert fraction(a, b) > .03, "Different positions yielded the same frame"
for flags, error in (
        (("--hillside-house", "--style", "unknown"), "unknown hillside style"),
        (("--style", styles[0]), "require --hillside-house"),
        (("--hillside-house", "--planet"), "conflicting hillside scene"),
):
    result = subprocess.run([runtime, *flags, "--headless", "--frames", "1"],
                            text=True, capture_output=True, timeout=8)
    assert result.returncode != 0 and error in result.stderr
