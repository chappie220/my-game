"""Independent array-space checks of the augmented labels and fixed binary export."""
import argparse
import hashlib
from pathlib import Path
import struct

import numpy as np

from dataset import SIZES


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def check_set(c, x, n):
    require(c.shape == (n, 28) and x.shape == (n, 24, 17), "unexpected data shape")
    require(np.isfinite(c).all() and np.isfinite(x).all(), "non-finite features")
    roles = c[:, 8:12].argmax(-1)
    has = x[:, :, -1] > 0
    require(np.all(np.isin(x[:, :, -1], [-1., 1.])), "existence not binary")
    tags = x[:, :, :8].argmax(-1)
    dimensions = c[:, None, :2] * 12
    ctr = x[:, :, 8:10] * (dimensions*.5)
    front = x[:, :, 10:12]
    door = c[:, 2:4] * (dimensions[:, 0, :]*.5)
    normal = c[:, 4:6]
    require(np.all((front**2).sum(-1) == has), "non-cardinal front")
    require(np.all((normal**2).sum(-1) == 1), "non-cardinal normal")
    require(np.allclose((normal*c[:, 2:4]).sum(-1), -1), "door not on wall")
    size = np.asarray(SIZES)[tags, :2]
    size = np.where(front[:, :, :1] == 0., size, size[:, :, ::-1])
    require(np.all(np.abs(ctr[has]) + size[has]*.5 <= np.broadcast_to(dimensions, ctr.shape)[has]*.5),
            "furniture outside room")
    lo = ctr - size*.5
    hi = ctr + size*.5
    zone = door + normal*.73
    margin = np.where(normal == 0., .86, .73)
    touch = ((hi > (zone-margin)[:, None]) & (lo < (zone+margin)[:, None])).all(-1)
    require(not (touch & has).any(), "door blocked")
    for i in range(24):
        if not has[:, i].any():
            continue
        contact = ((hi[:, i:i+1] > lo[:, :i]) & (lo[:, i:i+1] < hi[:, :i])).all(-1)
        require(not (contact & has[:, i:i+1] & has[:, :i]).any(), "OBB intersection")
    wanted = np.array([2, 0, 1, 3])[roles]
    count = ((tags == wanted[:, None]) & has).sum(-1)
    require(np.all(count == np.where(roles == 1, 4, 1)), "wrong primary cluster count")

    # Check actual D4 transformations, not just the cardinality of the output.
    vectors = np.concatenate((ctr, front, door[:, None], normal[:, None]), axis=1)
    for i in range(8):
        q = np.eye(2) if i < 4 else np.diag([-1., 1.])
        for _ in range(i % 4):
            q = q @ np.array([[0, 1], [-1, 0]])
        require(np.allclose(vectors[i::8], vectors[0::8] @ q, atol=2e-6), "D4 vector mismatch")
        require(np.array_equal(roles[i::8], roles[0::8]), "D4 room mismatch")
        require(np.array_equal(tags[i::8], tags[0::8]), "D4 category mismatch")
        require(np.array_equal(has[i::8], has[0::8]), "D4 mask mismatch")
    print(f"PASS {n} labels: D4, extents, disjoint cardinal OBBs, entry, primary counts",
          "sha256(c,x)=" + hashlib.sha256(c.tobytes()+x.tobytes()).hexdigest())
    return {row.tobytes() for row in c}


def verify(name, size):
    data = name.read_bytes()
    magic, version, order, n, d, l, h, c, count, length = struct.unpack_from("<8s8IQ", data)
    require((magic, version, order, n, d, l, h, c, count, length) ==
            (b"OMGMIC02", 2, 0x01020304, 24, 128, 4, 4, 8, 56, len(data)), "invalid model header")
    require(1392 + 806545*size == len(data), "payload size mismatch")
    cursor = 1392
    for i in range(count):
        index, dtype, num, reserved, offset = struct.unpack_from("<4IQ", data, 48+24*i)
        require((index, dtype, reserved, offset) == (i, 4//size, 0, cursor), "wrong offset or dtype")
        cursor += size*num
    require(cursor == len(data), "unclaimed bytes")
    print(f"PASS {name.name}: {length} B, 806545 parameters")
    return np.frombuffer(data, dtype=f'<f{size}', offset=1392)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("data", type=Path)
    p.add_argument("out", type=Path)
    args = p.parse_args()
    with np.load(args.data, allow_pickle=False) as src:
        train = check_set(src['c'], src['x'], 50000)
        hold = check_set(src['vc'], src['vx'], 2048)
    require(train.isdisjoint(hold), "shared train/validation conditions")
    print("PASS train/validation conditions disjoint:", len(train), len(hold))
    f = verify(args.out/'commercial.bin', 4)
    h = verify(args.out/'commercial_fp16.bin', 2)
    require(np.array_equal(f.astype('<f2'), h), "not the same checkpoint")
    print("PASS exact quantization of one learned checkpoint")
