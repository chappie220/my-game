"""Cross-check offline inspector identities and area budgets via the CLI."""
import csv
import io
import json
import re
import subprocess
import sys


def export(mode, population):
    return subprocess.check_output(
        [sys.argv[1], mode, "--region-level", "2", "--seed", "0",
         "--population", str(population)], text=True, timeout=60)


for target in (3000000, 0):
    page = export("inspect", target)
    assert page == export("inspect", target)
    assert "<script src=" not in page
    assert len(re.search(r"const labels='([^']+)'", page)[1].split()) == 15
    data = json.loads(page.split('<script id="data" type="application/json">')[1]
                      .split("</script>")[0])
    assert data["seed"] == "0" and data["residents"] == target
    rows = list(csv.DictReader(io.StringIO(export("regions", target))))
    assert len(rows) == len(data["regions"]) == 96
    ids = set()
    for row, r in zip(rows, data["regions"]):
        assert row["id"] == r["id"]
        assert int(row["population"]) == r["population"]
        assert row["center"] == (r["center"] or "")
        assert len(r["admins"]) == 4
        parent = "0"
        for level in r["admins"]:
            assert level["parent"] == parent
            parent = level["id"]
        assert abs(sum(z[2] for z in r["zones"]) - r["area"]) < r["area"] * 1e-8
        for z in r["zones"]:
            assert z[0] not in ids and isinstance(z[0], str)
            assert z[2] > 0 and len(z) == 12
            ids.add(z[0])
    assert sum(p["residents"] for p in data["places"]) == target
    for p in data["places"]:
        assert data["regions"][p["region"]]["population"] >= p["residents"]
    for route in data["routes"]:
        assert not data["regions"][route["a"]]["exclude"]
        assert not data["regions"][route["b"]]["exclude"]
        assert route["km"] > 0
