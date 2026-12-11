#!/usr/bin/env python3
"""Measure the release renderer in a fixed 960x640 FIFO desktop session."""
import argparse
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import statistics
import subprocess

CASES = [(12, 2), (256, 2), (1024, 2), (12, 0), (12, 8)]
ROUNDS, FRAMES, WARMUP = 3, 150, 30


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def stats(values):
    ordered = sorted(values)
    if not ordered:
        return {"n": 0}
    return {"n": len(ordered), "p50": statistics.median(ordered),
            "p95": ordered[math.ceil(.95 * len(ordered)) - 1], "max": ordered[-1]}


def measure(runtime, folder, objects, lights, index):
    stem = folder / f"objects{objects}-lights{lights}-run{index}"
    command = [str(runtime), "--frames", str(FRAMES), "--profile", str(stem.with_suffix(".csv")),
               "--objects", str(objects), "--lights", str(lights)]
    log = stem.with_suffix(".log")
    with log.open("w") as stream:
        subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT, check=True, timeout=90)
    text = log.read_text()
    if text.count("[Vulkan] swapchain setup") != 1 or "[Vulkan] swapchain 960x640," not in text:
        raise RuntimeError(f"Unexpected resize or resolution: {log}")
    with stem.with_suffix(".csv").open() as stream:
        rows = list(csv.DictReader(stream))
    if [int(r["frame"]) for r in rows] != list(range(1, FRAMES + 1)):
        raise RuntimeError(f"Incomplete run: {log}")
    if any(int(r["visible"]) + int(r["culled"]) != objects for r in rows):
        raise RuntimeError(f"Visibility accounting failed: {log}")
    # The GPU columns reference the preceding submission. The final frame
    # has no subsequent query in this run. A negative duration means unavailable.
    values = {}
    for key in rows[0]:
        if key == "frame":
            continue
        start = WARMUP + int(key.startswith("previous_"))
        data = [float(r[key]) for r in rows[start:]]
        if not all(map(math.isfinite, data)):
            raise ValueError(f"Non-finite sample: {log} {key}")
        values[key] = [x for x in data if x >= 0]
    values["first_mesh_upload_ms"] = [float(rows[0]["mesh_upload_ms"])]
    return values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runtime", type=Path)
    parser.add_argument("output", type=Path, help="New results directory")
    args = parser.parse_args()
    binary = args.runtime.resolve(strict=True)
    manifest = binary.parent / "shaders/manifest.json"
    args.output.mkdir(parents=True, exist_ok=False)
    metadata = {"binary": digest(binary), "manifest": digest(manifest),
                "frames": FRAMES, "warmup": WARMUP, "rounds": ROUNDS,
                "display": {k: os.environ.get(k) for k in ("SDL_VIDEO_DRIVER", "XDG_SESSION_TYPE")}}
    runs = {case: [] for case in CASES}
    for index in range(1, ROUNDS + 1):
        for obj, lights in CASES:
            runs[obj, lights].append(measure(binary, args.output, obj, lights, index))
    if metadata["binary"] != digest(binary) or metadata["manifest"] != digest(manifest):
        raise RuntimeError("Renderer or shaders changed during profiling")
    results = {}
    for (obj, lights), samples in runs.items():
        entry = {}
        for key in samples[0]:
            entry[key] = stats(x for run in samples for x in run[key])
            entry[key]["runs"] = [stats(run[key]) for run in samples]
        results[f"{obj}/{lights}"] = entry
        print(obj, lights, entry["previous_gpu_ms"])
    (args.output / "results.json").write_text(json.dumps(
        {"metadata": metadata, "results": results}, indent=2) + "\n")


if __name__ == "__main__":
    main()
