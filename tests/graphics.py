"""Exercise real presentation, compare GPU readbacks and check SDL lifecycle."""
import os
from pathlib import Path
import subprocess
import sys

runtime, directory = sys.argv[1], Path(sys.argv[2])
directory.mkdir(parents=True, exist_ok=True)


def capture(name, *options):
    path = directory / (name + ".ppm")
    path.unlink(missing_ok=True)
    subprocess.run([runtime, "--validation", "--frames", "6", "--capture", str(path), *options],
                   check=True, timeout=25)
    with path.open("rb") as stream:
        assert stream.readline().strip() == b"P6"
        width, height = map(int, stream.readline().split())
        assert stream.readline().strip() == b"255"
        rgb = stream.read()
    assert width > 0 and height > 0 and len(rgb) == width * height * 3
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
# Wayland does not standardize restoring a minimized toplevel from the client.
# Exercise the window manager round trip using SDL's X11 backend in that session.
env = os.environ.copy()
if env.get("WAYLAND_DISPLAY") and env.get("DISPLAY"):
    env["SDL_VIDEO_DRIVER"] = "x11"
subprocess.run([runtime, "--validation", "--window-check"], env=env, check=True, timeout=25)
