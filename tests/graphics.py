"""Exercise real presentation, compare GPU readbacks and check SDL lifecycle."""
import os
import json
import hashlib
import csv
from pathlib import Path
import subprocess
import sys

runtime, directory = sys.argv[1], Path(sys.argv[2])
directory.mkdir(parents=True, exist_ok=True)


def capture(name, *options):
    path = directory / (name + ".ppm")
    path.unlink(missing_ok=True)
    command = [runtime, "--validation", "--frames", "6", "--capture", str(path), *options]
    result = subprocess.run(command, timeout=25, stderr=subprocess.PIPE, text=True)
    print(result.stderr, file=sys.stderr)
    result.check_returncode()
    with path.open("rb") as stream:
        assert stream.readline().strip() == b"P6"
        width, height = map(int, stream.readline().split())
        assert stream.readline().strip() == b"255"
        rgb = stream.read()
    assert width > 0 and height > 0 and len(rgb) == width * height * 3
    manifest = Path(runtime).parent / "shaders/manifest.json"
    path.with_suffix(".json").write_text(json.dumps({
        "command": command, "resolution": [width, height], "runtime_log": result.stderr,
        "shaders": json.loads(manifest.read_text()), "rgb_sha256": hashlib.sha256(rgb).hexdigest(),
        "scene": hashlib.sha256((Path(__file__).resolve().parents[1] /
                                  "engine/renderer/reference_scene.hpp").read_bytes()).hexdigest()
    }, indent=2))
    return width, height, rgb


def different_pixels(a, b, threshold):
    assert a[:2] == b[:2]
    count = sum(max(abs(x-y) for x,y in zip(a[2][i:i+3], b[2][i:i+3])) > threshold
                for i in range(0, len(a[2]), 3))
    return count / (a[0] * a[1])


triangle = capture("triangle", "--triangle")
pixels = triangle[2]
corner = pixels[:3]
foreground = sum(pixels[i:i+3] != corner for i in range(0,len(pixels),3))
assert .03 < foreground / (triangle[0]*triangle[1]) < .8, "Triangle coverage"
lit = capture("scene")
orthographic = capture("orthographic", "--orthographic")
assert different_pixels(lit, orthographic, 10) > .05, "Camera projection did not change the rendered scene"
unshadowed = capture("unshadowed", "--no-shadows")
assert different_pixels(triangle, lit, 10) > .05, "Mesh and triangle frames match"
shadow_fraction = different_pixels(lit, unshadowed, 5)
assert .005 < shadow_fraction < .10, f"Shadow coverage {shadow_fraction}"
print(f"Shadow changed {shadow_fraction:.2%} of pixels", flush=True)
far = capture("far", "--far-origin")
assert different_pixels(lit, far, 5) < .001, "Large-world translation changed the image"
for mode in ("material-test", "move-camera", "lights"):
    options = ["--lights", "0"] if mode == "lights" else ["--" + mode]
    assert different_pixels(lit, capture(mode, *options), 5) > .01, mode

profile = directory / "visibility.csv"
edge = capture("edge", "--visibility-test", "--profile", str(profile))
clear = capture("edge-clear", "--visibility-test", "--no-shadows")
with profile.open() as f:
    row = next(csv.DictReader(f))
assert all(float(row[key]) == -1 for key in ("previous_gpu_ms", "previous_shadow_ms", "previous_pbr_ms"))
assert (row["visible"], row["culled"], row["draws"]) == ("4", "1", "6")
assert different_pixels(edge, clear, 5) > .002, "Missing offscreen shadow"
w, h, rgb = edge
def color(x, y):
    offset = 3 * (int(h*y) * w + int(w*x))
    return rgb[offset:offset+3]

r, g, b = color(.5, .38)
assert b > r and b > g, "Rear geometry overwrote nearer surface"
r, g, b = color(.99, .41)
assert g > r and g > b, "Frustum clipped a crossing sphere"
# Wayland does not standardize restoring a minimized toplevel from the client.
# Exercise the window manager round trip using SDL's X11 backend in that session.
env = os.environ.copy()
if env.get("WAYLAND_DISPLAY") and env.get("DISPLAY"):
    env["SDL_VIDEO_DRIVER"] = "x11"
subprocess.run([runtime, "--validation", "--window-check", "--stress-resources"], env=env, check=True, timeout=25)
