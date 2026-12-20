#!/usr/bin/env python3
"""Bake the pinned Poly Haven rock_07 glTF with NumPy 2.3.2, or verify with stdlib only."""
import argparse
import hashlib
import json
from pathlib import Path
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets/nature/rock_07.inc"
MANIFEST = OUT.with_suffix(".sha256")
API = "https://api.polyhaven.com/files/rock_07"
SOURCES = {
    "rock_07.gltf": "efcc2dcaa133ff8ad5c865dc2135772e8f5dbc83fa38db2ee2cf25382436b6e6",
    "rock_07.bin": "e4a532a6d6cf4a08c288f501b790f32cba0528136a29959ce774c3cd39369e7e",
}


def fetch(url):
    request = Request(url, headers={"User-Agent": "OhMyGame/1.0 (offline Planet rock cooker)"})
    with urlopen(request, timeout=60) as response:
        return response.read(1 << 20)


def load(cache, offline):
    import numpy as np

    urls = {}
    if not offline:
        info = json.loads(fetch(API))["gltf"]["1k"]["gltf"]
        urls = {"rock_07.gltf": info["url"], "rock_07.bin": info["include"]["rock_07.bin"]["url"]}
    sources = {}
    for name, sha in SOURCES.items():
        path = cache / name
        if path.exists() or offline:
            data = path.read_bytes()
        else:
            if not urls[name].startswith("https://dl.polyhaven.org/file/ph-assets/Models/gltf/"):
                raise ValueError("unknown Poly Haven host or model path")
            data = fetch(urls[name])
        if hashlib.sha256(data).hexdigest() != sha:
            raise ValueError(f"source differs from lock: {path}")
        if not path.exists():
            path.write_bytes(data)
        sources[name] = data
    # Exact glTF and buffer digests pin the layout, topology and identity node transform.
    model = json.loads(sources["rock_07.gltf"])
    primitive = model["meshes"][0]["primitives"][0]

    def read(i, fmt):
        view = model["bufferViews"][model["accessors"][i]["bufferView"]]
        count = view["byteLength"] // np.dtype(fmt).itemsize
        return np.frombuffer(sources["rock_07.bin"], fmt, count=count, offset=view["byteOffset"])

    p = read(primitive["attributes"]["POSITION"], "<f4").reshape(-1, 3).astype(float)
    faces = read(primitive["indices"], "<u2").reshape(-1, 3)
    return p[faces]


def remesh(scan, sides, rings):
    """Trace polar rays through the real scan. Retain the outer shell at undercuts."""
    import numpy as np

    lo, hi = scan.min(axis=(0, 1)), scan.max(axis=(0, 1))
    a, b, c = ((scan - (lo + hi)/2) / (hi - lo)).transpose(1, 0, 2)
    e, f = b-a, c-a
    area = np.cross(e, f)
    numer = (area * a).sum(axis=1)
    edge_u, edge_v = np.cross(f, a), np.cross(a, e)

    def trace(direction):
        det = area @ direction
        # Cramer's rule for a + u*e + v*f = distance*direction.
        with np.errstate(divide="ignore", invalid="ignore"):
            u, v = (edge_u @ direction)/det, (edge_v @ direction)/det
            d = numer/det
        valid = (u >= 0) & (v >= 0) & (u+v <= 1) & (d > 0)
        if not valid.any():
            raise ValueError(f"open scan along ray {direction}")
        return direction * d[valid].max() * (hi-lo)

    points, uv, faces = [trace(np.array([0., 1., 0.]))], [[0., 0.]], []
    for j in range(1, rings+1):
        theta = np.pi*j/(rings+1)
        for i in range(sides):
            angle = 2*np.pi*i/sides
            x, z = np.cos(angle), np.sin(angle)
            points.append(trace(np.array([x*np.sin(theta), np.cos(theta), -z*np.sin(theta)])))
            uv.append([theta*x, theta*z])
            k, m = len(points)-1, len(points)-1 + (1 if i+1 < sides else 1-sides)
            if j == 1:
                faces.append([0, k, m])
            else:
                faces.extend(([k-sides, k, m-sides], [k, m, m-sides]))
    bottom = len(points)
    points.append(trace(np.array([0., -1., 0.])))
    uv.append([0., 0.])
    p = np.array(points)
    p[:, (0, 2)] *= .79 / np.linalg.norm(p[:, (0, 2)], axis=1).max()
    p[:, 1] = (p[:, 1]-p[:, 1].min()) * (.90 / np.ptp(p[:, 1])) - .01

    # Area-weighted shading, dP/dU of the polar chart. Terminate the chart below grade.
    uv = np.array(uv)*.32
    normal, tangent = np.zeros_like(p), np.zeros_like(p)
    for i, j, k in faces:
        ab, ac = p[j]-p[i], p[k]-p[i]
        n = np.cross(ab, ac)
        u, v = uv[j]-uv[i], uv[k]-uv[i]
        t = (ab*v[1] - ac*u[1]) / (u[0]*v[1] - u[1]*v[0])
        normal[[i, j, k]] += n
        tangent[[i, j, k]] += np.linalg.norm(n)*t
    for i in range(sides):
        faces.append([bottom, bottom-sides+(i+1)%sides, bottom-sides+i])
    normal[-1], tangent[-1] = [0, -1, 0], [1, 0, 0]
    normal /= np.linalg.norm(normal, axis=1, keepdims=True)
    tangent -= normal * (normal*tangent).sum(axis=1, keepdims=True)
    tangent /= np.linalg.norm(tangent, axis=1, keepdims=True)
    vertices = np.column_stack([p, normal, tangent, uv])
    if not np.isfinite(vertices).all() or np.abs(vertices).max() > 1:
        raise ValueError("invalid rock frame or coordinate overflow")
    packed = np.rint(vertices*30000).astype(int)
    tri = packed[np.array(faces)].astype(float)
    a, b, c = tri[:, :, :3].transpose(1, 0, 2)
    facing = (np.cross(b-a, c-a)*tri[:, :, 3:6].sum(axis=1)).sum(axis=1)
    if (facing <= 0).any():
        raise ValueError("degenerate or inverted triangle after quantization")
    return packed, np.array(faces).flatten()


def bake(cache, offline):
    cache.mkdir(parents=True, exist_ok=True)
    scan = load(cache, offline)
    lines = ["// Generated by tools/bake_rock.py from Poly Haven rock_07 (CC0)."]
    for name, sides, rings in [("Fine", 22, 12), ("Far", 12, 6)]:
        vertices, indices = remesh(scan, sides, rings)
        lines.append(f"constexpr int16_t rock{name}[][11] = {{")
        lines.extend("    {" + ",".join(map(str, row)) + "}," for row in vertices)
        lines += ["};", f"constexpr uint16_t rock{name}Indices[] = {{"]
        lines.extend("    " + ",".join(map(str, indices[i:i+24])) + "," for i in range(0, len(indices), 24))
        lines.append("};")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text("\n".join(lines)+"\n", encoding="ascii", newline="\n")
    MANIFEST.write_text(checksum(), encoding="ascii", newline="\n")


def checksum():
    digest = hashlib.sha256(OUT.read_bytes().replace(b"\r\n", b"\n")).hexdigest()
    return f"{digest}  {OUT.name}\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=ROOT / "build/rock_07")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if args.verify:
        if MANIFEST.read_text(encoding="ascii") != checksum():
            raise ValueError("rock_07 digest mismatch")
    else:
        bake(args.cache, args.offline)
    print(checksum().strip())
