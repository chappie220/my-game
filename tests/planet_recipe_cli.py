"""New-process identity, replay compatibility, and output checks for an AI atlas."""
from hashlib import sha256
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

exe = Path(sys.argv[1]).resolve()
deterministic_outputs = ["regions.csv", "places.csv", "roads.svg"]
baseline = (
    b"OMG-CIV1 3 1 1 2 1 1\n"
    b"13423705662835032088 1 93264 1 1 4708598820135501824 1 3642211 0\n"
)


def run(*args, okay=True):
    result = subprocess.run(
        [str(exe), *(str(arg) for arg in args)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=90,
    )
    if (result.returncode == 0) != okay:
        raise AssertionError(
            f"unexpected exit {result.returncode} for {args}:\n"
            f"{result.stdout}\n{result.stderr}"
        )
    return result


with TemporaryDirectory(prefix="omg-planet-ai-identity-") as temp:
    root = Path(temp)
    opts = ["--seed", "93264", "--region-level", "1", "--population", "3642211"]
    off = root / "off.plan"
    run("--planet-ai", "off", *opts, "--save", off)
    assert off.read_bytes() == baseline, "procedural recipe changed vs the previous binary"

    legacy = root / "legacy.plan"
    legacy.write_bytes(baseline)
    off_again = root / "legacy-copy.plan"
    run("--replay", legacy, "--save", off_again)
    assert off_again.read_bytes() == baseline

    plans = {}
    for name, tier in (("high", 3), ("ultra", 5)):
        path = root / f"{name}.plan"
        atlas = root / f"{name}-atlas"
        run("atlas", atlas, *opts, "--planet-ai", "on", "--ai-effort", name,
            "--save", path)
        data = path.read_bytes()
        marker = re.search(rb"\nmacro 1 (\d) ([1-9]\d*)\n", data)
        assert marker and int(marker[1]) == tier
        plans[name] = (int(data.splitlines()[1].split()[0]), marker[2])
        replayed = root / f"{name}-replayed"
        copy = root / f"{name}-copy.plan"
        run("atlas", replayed, "--replay", path, "--save", copy)
        assert copy.read_bytes() == data
        hashes = []
        for relative in deterministic_outputs:
            expected = (atlas / relative).read_bytes()
            assert (replayed / relative).read_bytes() == expected, relative
            hashes.append(sha256(expected).hexdigest())
        print(f"{name} plan={plans[name][0]} output_sha256={','.join(hashes)}")

        # Negative controls: conflicting CLI tier or toggles cannot mutate the
        # saved world and a stale/corrupt model identity cannot be replayed.
        run("--replay", path, "--planet-ai", "off", okay=False)
        run("--replay", path, "--ai-effort", "low", okay=False)
        tampered = root / f"{name}-wrong-model.plan"
        wrong = str(int(marker[2]) ^ 1).encode()
        tampered.write_bytes(data[:marker.start(2)] + wrong + data[marker.end(2):])
        run("--replay", tampered, okay=False)

    assert plans["high"][0] != plans["ultra"][0]
    assert all(i != 13423705662835032088 for i, _ in plans.values())
    assert plans["high"][1] == plans["ultra"][1], "tiers should reuse one set of weights"
