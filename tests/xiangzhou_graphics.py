"""Use the actual offscreen Vulkan runtime to exercise each public view."""
import hashlib
from pathlib import Path
import re
import subprocess
import sys
import tempfile

exe, root = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
root.mkdir(parents=True, exist_ok=True)
command = [str(exe), "--settlement", "study-xiangzhou", "--headless", "--validation"]
with tempfile.TemporaryDirectory(prefix="run-", dir=root) as tmp:
    output = Path(tmp)
    captures = {}
    for view in ("creator", "street", "drive", "quest", "aerial", "audit"):
        capture = output / (view + ".ppm")
        log = subprocess.run(
            command + ["--play", "--ai-effort", "low", "--xiangzhou-view", view,
                       "--size", "768x512", "--capture", str(capture)],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=240,
        )
        (root / (view + ".log")).write_text(log.stdout)
        if log.returncode or re.search(r"Validation Error|VUID-", log.stdout):
            raise AssertionError(log.stdout)
        image = capture.read_bytes()
        if not image.startswith(b"P6\n") or len(image)<768*512*3:
            raise AssertionError(f"{view}: not an offscreen pixel readback")
        captures[view] = hashlib.sha256(image).hexdigest()
        if view == "audit" and "coffee=complete office=complete drive=complete archetypes=4" not in log.stdout:
            raise AssertionError("runtime interaction audit did not complete")
        if view == "drive" and "driving replay x=" not in log.stdout:
            raise AssertionError("only parked vehicles were rendered")
        print(view, captures[view], re.findall(r"draws=\d+", log.stdout))
    if len(set(captures.values())) != len(captures):
        raise AssertionError("several unrelated views reused a frame")
