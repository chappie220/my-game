"""Generate all eight D4 copies of validated canonical commercial layouts (XY, metres)."""
import argparse
from pathlib import Path
import random

import numpy as np

LOBBY, OFFICE_OPEN, MEETING_ROOM, PANTRY, CAFE, CONVENIENCE_STORE = range(6)
WORKSTATION_4X, MEETING_TABLE_6X, RECEPTION_DESK, PANTRY_COUNTER, \
    LOUNGE_SOFA, PLANTER, STORAGE_CABINET, CAFE_TABLE = range(8)
# Full XY cluster bounds including chairs, followed by height.
SIZES = ((2.80, 2.85, 1.35), (3., 2.50, 1.), (3.40, 1.90, 1.19), (3., .60, .93),
         (2.20, .95, .86), (.45, .45, 1.30), (1.15, .45, 1.55), (1.4, 2.30, .95))


COFFEE_BAR_COUNTER, CAFE_TABLE_2X, CAFE_BOOTH_4X, PASTRY_DISPLAY = range(4)
CHECKOUT_COUNTER, GONDOLA_SHELF, DRINK_COOLER_WALL, HOT_FOOD_COUNTER = range(4)
# Channels 0..3 denote different prefabs in retail. Width is perpendicular to front.
CAFE_SIZES = ((4.50, .80, 1.1), (1.93, .78, .95), (2.48, 2.42, 1.12), (1.67, .80, 1.39),
              SIZES[4], (.54, .54, 1.3), *SIZES[6:])
STORE_SIZES = ((1.70, .76, 1.1), (1.80, .74, 1.45), (4.65, .76, 2.18), (1.48, .76, 1.36),
               SIZES[4], (.54, .54, 1.3), *SIZES[6:])
ROOM_SIZES = (SIZES,)*4 + (CAFE_SIZES, STORE_SIZES)
TRAIN, HOLDOUT = 24000, 1920


def canonical(r, room):
    """Place optional accents only after checking footprint bounds and the entry."""
    w, d = r.uniform(10.56, 11.54), r.uniform(8.65, 9.65)
    door = (r.uniform(-.38, .38), -d/2)
    items, bounds = [], [(door[0], door[1]+.73, 1.72, 1.46)]

    if room >= CAFE:
        w, d = r.uniform(9.28, 9.95), r.uniform(7.54, 8.10)
        door = (r.uniform(-.84, -.44), -d/2)
        bounds = [(door[0], door[1]+.73, 1.72, 1.46)]
        if room == CONVENIENCE_STORE:
            # Staff-only corner is unavailable for public fixture proposals.
            bounds.append((2.30/2+w/4, 2.06/2+d/4, w/2-2.30, d/2-2.06))

    def place(tag, x, y, fx=0, fy=-1, required=True):
        sx, sy, _ = ROOM_SIZES[room][tag]
        if fx:
            sx, sy = sy, sx
        clear = abs(x)+sx/2 < w/2-.02 and abs(y)+sy/2 < d/2-.02
        clear &= all(abs(x-xx) > (sx+ww)/2+.08 or abs(y-yy) > (sy+dd)/2+.08
                     for xx, yy, ww, dd in bounds)
        if not clear:
            if required:
                raise ValueError(f"conflicting teacher geometry {tag} at {x}, {y}")
            return
        bounds.append((x, y, sx, sy))
        items.append((tag, x, y, fx, fy))

    def jitter(a=.08):
        return r.uniform(-a, a)

    if room == CAFE:
        back_shift = jitter()
        place(COFFEE_BAR_COUNTER, -.55+back_shift, d/2-.61)
        place(PASTRY_DISPLAY, 2.64+back_shift, d/2-.61)
        # Whole group centre, including the seats and round tables; not the banquette pivot.
        place(CAFE_BOOTH_4X, -w/2+1.49, -.18+jitter(), 1, 0)
        for x, y in ((-2.82, -2.93), (2.27, -2.93), (2.38, -.24)):
            place(CAFE_TABLE_2X, x+jitter(), y+jitter())
        for x, y in ((-4.28, -3.12), (4.2, -3.14), (4.13, .35), (-4.2, 3.2)):
            place(PLANTER, x+jitter(.026), y+jitter(.026))
        return w, d, door, items
    if room == CONVENIENCE_STORE:
        place(CHECKOUT_COUNTER, 3.06+jitter(), -2.16+jitter(.05), -1, 0)
        place(HOT_FOOD_COUNTER, 3.06+jitter(), -.26+jitter(.05), -1, 0)
        place(DRINK_COOLER_WALL, -1.20+jitter(), d/2-.60)
        centres = (-3., -.94, 1.10) if r.random() < .79 else (-2.72, .39)
        for x in centres:
            place(GONDOLA_SHELF, x+jitter(), -.12+jitter(), 1, 0)
        if r.random() < .88:
            place(PLANTER, -4.18+jitter(.04), d/2-.55)
        return w, d, door, items

    if room == OFFICE_OPEN:
        u, v = r.uniform(2.77, 3.08), r.uniform(1.96, 2.22)
        for sx, sy in [(-1, 1), (1, 1), (-1, -1), (1, -1)]:
            place(WORKSTATION_4X, sx*u, sy*v)
        place(STORAGE_CABINET, 0., d/2-.31)
    elif room == MEETING_ROOM:
        place(MEETING_TABLE_6X, r.uniform(-.22, .22), r.uniform(.04, .4))
        place(STORAGE_CABINET, 0., d/2-.36)
        place(STORAGE_CABINET, -1.37, d/2-.36)
        place(STORAGE_CABINET, 1.37, d/2-.36)
    elif room == LOBBY:
        place(RECEPTION_DESK, r.uniform(3.32, 3.46), r.uniform(1.48, 2.63))
        place(LOUNGE_SOFA, -w/2+.70, 0., 1, 0)
        place(LOUNGE_SOFA, -w/2+.70, 2.57, 1, 0)
        place(PLANTER, -w/2+.66, -1.95)
    elif room == PANTRY:
        place(PANTRY_COUNTER, 0., d/2-.40)
        place(CAFE_TABLE, -2.75, -.30)
        place(CAFE_TABLE, 2.75, -.30)
        place(STORAGE_CABINET, -2.32, d/2-.33)
    else:
        raise ValueError("unknown room")
    for x, y in [(1, 1), (-1, -1), (1, -1), (-1, 1)]:
        if r.random() < .78:
            place(PLANTER, x*(w/2-.49), y*(d/2-.55), required=False)
    return w, d, door, items


def augment(w, d, door, items):
    """Mirror in X, rotate a quarter turn; apply each map to all vectors and dimensions."""
    for mirror in (1, -1):
        for turn in range(4):
            def transform(x, y):
                x *= mirror
                for _ in range(turn):
                    x, y = -y, x
                return x, y
            width, depth = (d, w) if turn & 1 else (w, d)
            yield (width, depth, transform(*door), transform(0, 1),
                   [(tag, *transform(x, y), *transform(fx, fy)) for tag, x, y, fx, fy in items])


def encode(room, w, d, door, normal, items):
    c = np.zeros(28, dtype='<f4')
    c[:8] = w/12, d/12, door[0]*2/w, door[1]*2/d, *normal, w/d, d/w
    gate = room % 4
    c[8+gate] = 2. if room < 4 else -2.
    c[12+4*gate:16+4*gate] = c[2:6]
    x1 = np.zeros((24, 17), dtype='<f4')
    x1[:, -1] = -1.
    for i, (tag, x, y, fx, fy) in enumerate(items):
        sx, sy, sz = ROOM_SIZES[room][tag]
        x1[i, tag] = 2.
        x1[i, 8:] = 2*x/w, 2*y/d, fx, fy, sx/4, sy/4, sz/3, 0., 1.
    return c, x1


def generate(count, seed):
    if count <= 0 or count % 8:
        raise ValueError("count must be a positive multiple of 8")
    rng = random.Random(seed)
    cond = np.empty((count, 28), dtype='<f4')
    goal = np.empty((count, 24, 17), dtype='<f4')
    for i in range(count // 8):
        room = i % 6
        for j, sample in enumerate(augment(*canonical(rng, room))):
            cond[8*i+j], goal[8*i+j] = encode(room, *sample)
    return cond, goal


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("out", type=Path)
    p.add_argument("--seed", type=int, default=2417)
    args = p.parse_args()
    train = generate(TRAIN, args.seed)
    val = generate(HOLDOUT, args.seed+1)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    np.savez_compressed(args.out, c=train[0], x=train[1], vc=val[0], vx=val[1])
