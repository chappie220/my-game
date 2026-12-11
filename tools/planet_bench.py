#!/usr/bin/env python3
"""Measure seven fixed planetary camera paths in a 960x640 FIFO desktop session."""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import statistics
import subprocess

ROUTES = ("walk", "fast", "turn", "down", "up", "cross", "churn")
FRAMES, ROUNDS, SEED = 150, 2, 74821
WORK = ("generation_ms", "mesh_ms", "collision_ms")
COUNTS = ("generated", "cancelled", "evicted", "hits")
GPU = ("gpu_ms", "transfer_gpu_ms")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def percentiles(values):
    ordered = sorted(values)
    if not ordered:
        return {"n": 0}
    return {"n": len(ordered), "min": ordered[0], "p50": statistics.median(ordered),
            "p95": ordered[math.ceil(.95 * len(ordered)) - 1], "max": ordered[-1]}


def split(rows):
    """Align GPU results to submissions, count latency once per completed cover."""
    if sum(r["phase"] == "run" for r in rows) != FRAMES:
        raise ValueError("Unexpected runtime sample count")
    phases = {p: defaultdict(list) for p in ("loading", "run")}
    previous = Counter()
    for i, row in enumerate(rows):
        values = phases["run" if row["phase"] == "run" else "loading"]
        current = {k: float(v) for k, v in row.items() if k not in ("phase", "lod")}
        if not all(map(math.isfinite, current.values())):
            raise ValueError(f"Non-finite sample at row {i}")
        for key in ("frame_ms", "mesh_bytes", "cache_bytes", "visible", "resident",
                    "uploads", "altitude", "walk_m", "face"):
            values[key].append(current[key])
        if current["uploads"]:
            values["upload_cpu_ms"].append(current["upload_cpu_ms"])
        # The last submission has no following GPU query. Missing timings stay missing.
        if i + 1 < len(rows):
            for key in GPU:
                t = float(rows[i+1][key])
                if t >= 0 and (key == "gpu_ms" or current["uploads"]):
                    values[key].append(t)
        # Session records the state before submitted() atomically activates the
        # complete cover, so a new epoch belongs to the previous submission.
        if current["epoch"] > previous["epoch"]:
            phase = "run" if i and rows[i-1]["phase"] == "run" else "loading"
            phases[phase]["latency_ms"].append(current["latency_ms"])
        if i and row["phase"] == rows[i-1]["phase"]:
            reduced = previous["mesh_bytes"] - current["mesh_bytes"] > 2_000_000
            key = "mesh_drop_gt_2MB_ms" if reduced else "other_frames_ms"
            values[key].append(current["frame_ms"])
        for key in WORK + COUNTS:
            values[key].append(current[key] - previous[key])
        for item in row["lod"].strip("|").split("|"):
            if item:
                level, count = map(int, item.split(":"))
                values["levels"].extend([level] * count)
        previous = current
    return phases


def summarize(samples):
    result = {}
    for phase in ("loading", "run"):
        combined = defaultdict(list)
        for sample in samples:
            for k, values in sample[phase].items():
                combined[k].extend(values)
        output = {key: percentiles(combined[key]) for key in (
            "frame_ms", "gpu_ms", "transfer_gpu_ms", "upload_cpu_ms", "uploads",
            "cache_bytes", "mesh_bytes", "visible", "resident", "latency_ms",
            "altitude", "walk_m", "mesh_drop_gt_2MB_ms", "other_frames_ms")}
        for key in ("mesh_drop_gt_2MB_ms", "other_frames_ms"):
            output[key]["frames_above_16_67_ms"] = sum(t > 1000/60 for t in combined[key])
        output["faces"] = sorted(set(map(int, combined["face"])))
        output["tile_frames_by_level"] = dict(sorted(Counter(combined["levels"]).items()))
        output["frames_above_16_67_ms"] = sum(t > 1000/60 for t in combined["frame_ms"])
        for k in COUNTS:
            output[k] = int(sum(combined[k]))
        for k in WORK:
            output[k + "_per_tile"] = (sum(combined[k]) / output["generated"]
                                       if output["generated"] else None)
        result[phase] = output
    return result


def measure(binary, path, route, index):
    name = path / f"{route}-{index}"
    command = [str(binary), "--planet", "--route", route, "--seed", str(SEED),
               "--frames", str(FRAMES), "--planet-stats", str(name.with_suffix(".csv"))]
    log = name.with_suffix(".log")
    with log.open("w") as f:
        subprocess.run(command, stdout=f, stderr=subprocess.STDOUT, check=True, timeout=150)
    text = log.read_text()
    if text.count("[Vulkan] swapchain setup") != 1 or "[Vulkan] swapchain 960x640," not in text:
        raise RuntimeError(f"Unexpected resize or resolution in {log}")
    with name.with_suffix(".csv").open() as f:
        return split(list(csv.DictReader(f)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runtime", type=Path)
    parser.add_argument("output", type=Path, help="New directory for raw logs and JSON results")
    args = parser.parse_args()
    binary = args.runtime.resolve(strict=True)
    manifest = binary.parent / "shaders/manifest.json"
    args.output.mkdir(parents=True, exist_ok=False)
    metadata = {"binary": digest(binary), "manifest": digest(manifest), "seed": SEED,
                "frames": FRAMES, "rounds": ROUNDS, "host": platform.platform(),
                "display": {k: os.environ.get(k) for k in ("SDL_VIDEO_DRIVER", "XDG_SESSION_TYPE")}}
    runs = defaultdict(list)
    for index in range(1, ROUNDS + 1):
        for route in ROUTES:
            data = measure(binary, args.output, route, index)
            runs[route].append(data)
            print(route, index, percentiles(data["run"]["frame_ms"]), flush=True)
    if (metadata["binary"], metadata["manifest"]) != (digest(binary), digest(manifest)):
        raise RuntimeError("Renderer or shader manifest changed during sampling")
    results = {k: dict(summarize(v), rounds=[summarize([sample]) for sample in v])
               for k, v in runs.items()}
    (args.output / "results.json").write_text(json.dumps(
        {"metadata": metadata, "results": results}, indent=2) + "\n")


if __name__ == "__main__":
    main()
