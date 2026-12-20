#!/usr/bin/env python3
"""Bake the Planet humanoid's in-place clips. Python 3.10+, standard library.

The reference motion is Quaternius' Universal Animation Library, exported
by KinemIQ (CC0 1.0). See https://github.com/Kinemiq/free-game-animations
and the archive's README.txt. The target skeleton is from human.glb.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
from urllib.request import urlopen
import zipfile

ARCHIVE = "KinemIQ_Free_Animations_CC0_GLB.zip"
URL = "https://github.com/Kinemiq/free-game-animations/releases/download/v1.0/" + ARCHIVE
SHA = "64ca5ab4a92c9da079c5e88ca509391b0a58a24ccf2a1307b16e2f0fc6b23ffc"
ROOT = Path(__file__).resolve().parents[1]
HUMAN = ROOT / "assets/character/human.glb"
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)
REST = (0, 0, 0, 1)
ZERO = (0, 0, 0)


def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def mul(a, t):
    return tuple(x * t for x in a)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    x, y, z = a
    i, j, k = b
    return y*k-z*j, z*i-x*k, x*j-y*i


def unit(a):
    return mul(a, 1 / math.sqrt(dot(a, a)))


def align(a, b):
    u, v = unit(a), unit(b)
    return unit((*cross(u, v), 1 + dot(u, v)))


def rot(axis, angle):
    return (*mul(axis, math.sin(angle/2)), math.cos(angle/2))


def compose(p, q):
    a, b = p[:3], q[:3]
    return (*add(add(mul(a, q[3]), mul(b, p[3])), cross(a, b)), p[3]*q[3]-dot(a, b))


def inv(q):
    return (*mul(q[:3], -1), q[3])


def apply(q, v):
    return compose(compose(q, (*v, 0)), inv(q))[:3]


def glb(data):
    length = struct.unpack_from("<I", data, 12)[0]
    return json.loads(data[20:20+length]), data[28+length:]


def reference(archive, name):
    """Decode the fixed 30 Hz clips and recover world-space joint trajectories."""
    doc, binary = glb(archive.read(f"GLB/{name}.glb"))
    nodes = doc["nodes"]
    anim = doc["animations"][0]
    tracks = {}
    for channel in anim["channels"]:
        target = channel["target"]
        sampler = anim["samplers"][channel["sampler"]]
        acc = doc["accessors"][sampler["output"]]
        view = doc["bufferViews"][acc["bufferView"]]
        raw = binary[view["byteOffset"]:view["byteOffset"] + view["byteLength"]]
        tracks[target["node"], target["path"]] = list(struct.iter_unpack("<" + acc["type"][-1]+"f", raw))
    for k in range(len(tracks[64, "translation"])):
        points = {}

        def visit(i, parent, orientation):
            node = nodes[i]

            def value(path, default):
                if (i, path) in tracks:
                    return tracks[i, path][k]
                return node.get(path, default)
            position = add(parent, apply(orientation, value("translation", ZERO)))
            points[node["name"]] = position
            rotation = compose(orientation, value("rotation", REST))
            for child in node.get("children", []):
                visit(child, position, rotation)

        visit(doc["scenes"][doc["scene"]]["nodes"][0], ZERO, REST)
        yield points

# The OMG bind does not contain a separate spine chain. Its pelvis drives
# the shirt and the neck. Legs counter-rotate against that single trunk.
SIDES = [(1, "l", 3, 13), (-1, "r", 8, 29)]
PARENTS = [-1, 0, 1, 0, 3, 0, 5, 6, 0, 8, 0, 10, 11]
for _, _, shoulder, wrist in SIDES:
    PARENTS.append(shoulder+1)
    for finger in range(wrist+1, wrist+16, 3):
        PARENTS.extend([wrist, finger, finger+1])


def hand(q, bind, side, wrist, flex, grip):
    """Shape the five fingers around their own palm and knuckle axes."""
    def direction(i):
        return sub(bind[wrist+i], bind[wrist])
    palm = mul(unit(cross(direction(4), direction(13))), -side)
    q[wrist] = rot(unit(cross(direction(7), palm)), flex)
    for n, curl in enumerate((.42, .72, .86, 1., 1.06)):
        root = wrist+1+n*3
        opposing = sub(bind[wrist+4], bind[root]) if n == 0 else palm
        axis = unit(cross(sub(bind[root+1], bind[root]), opposing))
        q[root:root+3] = [rot(axis, a*grip*curl) for a in (.19, .36, .19)]


def rest_pose(bind, t, seated):
    q = [REST]*len(bind)
    breath = math.sin(2*math.pi*t)
    q[0] = rot(Z, 0 if seated else .021+.003*breath)
    q[1] = rot(Z, 0 if seated else -.034)
    q[2] = rot(X, 0 if seated else .013+.009*breath)
    for s, _, j, w in SIDES:
        pitch = -.65 if seated else .035+.03*s+.01*breath
        q[j] = compose(rot(X, pitch), rot(Z, -s*(.73 if seated else .554)))
        elbow = -.38 if seated else .235-.02*s
        q[j+1] = compose(compose(rot(X, elbow), rot(Z, -s*(.10 if seated else .068))), rot(Y, .14*s))
        hand(q, bind, s, w, .14 if seated else .005-.018*s, 1.55 if seated else 1.)
        leg = compose(rot(X, -1.43 if seated else 0), rot(Z, -s*.064))
        q[j+2] = compose(inv(q[0]), leg)
        q[j+3] = rot(X, 1.17 if seated else 0.)
        q[j+4] = rot(X, .25 if seated else 0.)
    return bind[0], q


# Seconds, source name, loop. All game travel belongs to the controller.
CLIPS = {
    "idle": (3.4, None, True),
    "walk": (1., None, True),
    "jog": (.70, None, True),
    "sprint": (.56, None, True),
    "crouch_idle": (3., "Idle_crouching", True),
    "crouch_walk": (1.1, "Walk_crouched_forwards", True),
    "jump": (.5, None, False),
    "fall": (.5, None, False),
    "slide": (1.1, "Idle_crouching", True),
    "mantle": (.65, "Move_climb_up_1_m", False),
    "vault": (.45, "Move_climb_up_1_m", False),
    "swim_idle": (2., None, True),
    "swim": (1.4, None, True),
    "dive": (1.2, None, True),
    "seated": (3., None, True),
}
# Stride distance and planted fraction. Phase zero is left heel strike.
STRIDES = {"crouch_walk": (1.32, .5)}


def planted_leg(q, bind, hip, root, target, pitch):
    """Fit the reference motion to the target's shorter femur and shin."""
    thigh = sub(bind[hip+1], bind[hip])
    shin = sub(bind[hip+2], bind[hip+1])
    delta = sub(target, add(root, apply(q[0], sub(bind[hip], bind[0]))))
    a2, b2 = dot(thigh, thigh), dot(shin, shin)
    reach = min(math.sqrt(dot(delta, delta)), math.sqrt(a2)+math.sqrt(b2))
    axis = unit(delta)
    bend = unit(sub(Z, mul(axis, axis[2])))
    along = (a2-b2+reach*reach)/(2*reach)
    knee = add(mul(axis, along), mul(bend, math.sqrt(max(0., a2-along*along))))
    upper = align(thigh, knee)
    lower = align(shin, sub(mul(axis, reach), knee))
    q[hip] = compose(inv(q[0]), upper)
    q[hip+1] = compose(inv(upper), lower)
    q[hip+2] = compose(inv(lower), rot(X, pitch))


# Contact sheets in glTF model axes, left foot flat at phase zero.
# Each row is (cycle, forward ankle position, height, toe pitch in degrees).
# During support the sole travels at -v. After toe-off the heel folds
# behind the thigh, then the knee leads the recovery into the next plant.
FOOT = {
    "walk": [
        (0, .292, .087, 0), (.46, -.329, .087, 0),
        (.52, -.366, .148, 22), (.59, -.328, .208, 47),
        (.67, -.194, .203, 39), (.75, .001, .155, 16),
        (.83, .192, .143, -3), (.91, .311, .139, -13),
        (.967, .326, .110, -8)],
    "jog": [
        (0, .235, .087, 0), (.25, -.3425, .087, 0),
        (.32, -.471, .216, 45), (.40, -.545, .347, 77),
        (.49, -.502, .426, 90), (.58, -.338, .418, 81),
        (.67, -.100, .349, 53), (.76, .154, .264, 19),
        (.85, .337, .202, -4), (.915, .364, .164, -10),
        (.97, .301, .114, -4)],
    "sprint": [
        (0, .188, .087, 0), (.165, -.3664, .087, 0),
        (.24, -.533, .238, 54), (.33, -.643, .403, 81),
        (.44, -.567, .578, 101), (.54, -.387, .634, 104),
        (.63, -.133, .544, 80), (.73, .175, .427, 36),
        (.83, .377, .278, 3), (.89, .394, .202, -6),
        (.96, .302, .130, -2)],
}

# Half-stride pelvis height relative to bind, in metres. A walk passes
# over an extended support leg. Running compresses over that same leg.
RISE = {
    "walk": [(0, -.055), (.07, -.060), (.24, -.007), (.36, -.024), (.46, -.053)],
    "jog": [(0, -.065), (.117, -.111), (.24, -.079), (.374, -.024), (.45, -.041)],
    "sprint": [(0, -.059), (.078, -.099), (.18, -.073), (.327, -.002), (.425, -.018)],
}

# Shoulder extension and elbow flexion. The wrist trails the elbow,
# crossing the hip only after the opposite leg has passed vertical.
ARM = {
    "walk": [(0, 21, 13), (.09, 18, 12), (.25, 1, 17), (.43, -16, 21),
             (.53, -18, 20), (.72, -3, 16), (.90, 17, 13)],
    "jog": [(0, 38, 71), (.14, 10, 77), (.29, -15, 85), (.415, -27, 78),
            (.52, -20, 69), (.67, 7, 73), (.83, 38, 76), (.92, 44, 73)],
    "sprint": [(0, 42, 70), (.12, 15, 79), (.28, -29, 87), (.39, -42, 83),
               (.50, -27, 73), (.65, 8, 75), (.8, 49, 80), (.89, 57, 76)],
}


def curve(rows, phase, period=1.):
    """Periodic, shape-preserving Hermite interpolation of authored keys."""
    t = phase % period
    i = next(j for j in reversed(range(len(rows))) if rows[j][0] <= t)

    def key(j):
        cycle, index = divmod(j, len(rows))
        x, *values = rows[index]
        return x+period*cycle, values

    (a, p), (b, q), (c, r), (d, s) = (key(j) for j in range(i-1, i+3))
    u = (t-b)/(c-b)

    def slope(x, y):
        return 2*x*y/(x+y) if x*y > 0 else 0.

    def hermite(w, x, y, z):
        chord = (y-x)/(c-b)
        left = slope((x-w)/(b-a), chord)
        right = slope(chord, (z-y)/(d-c))
        return x + u*u*(3-2*u)*(y-x) + (c-b)*u*(1-u)*((1-u)*left-u*right)

    return tuple(map(hermite, p, q, r, s))


def stride_pose(bind, name, phase):
    q = [REST]*len(bind)
    height, = curve(RISE[name], phase, .5)
    root = add(bind[0], (0, height, 0))
    # Pitch, shoulder twist, roll and track width for this gait.
    pitch, twist, roll, width = {"walk": (0., 4., 1.1, .092),
                                 "jog": (5., 8., 1.8, .080),
                                 "sprint": (10., 11., 2., .068)}[name]
    extension, _ = curve(ARM[name], phase)
    swing = extension/max(row[1] for row in ARM[name])
    transfer, = curve([(0, 0.), (.21, 1.), (.5, 0.), (.71, -1.)], phase)
    q[0] = compose(rot(Y, math.radians(twist*swing)),
                   compose(rot(X, math.radians(pitch)), rot(Z, math.radians(roll*transfer))))
    q[1] = compose(inv(q[0]), rot(Y, math.radians(twist*swing*.22)))
    q[2] = rot(X, math.radians(pitch*.13))
    for side, _, shoulder, wrist in SIDES:
        t = (phase + (.5 if side < 0 else 0.)) % 1.
        z, y, toe = curve(FOOT[name], t)
        end, last, *_ = FOOT[name][1]
        if t <= end:
            z = FOOT[name][0][1] + t/end*(last-FOOT[name][0][1])
        planted_leg(q, bind, shoulder+2, root, (side*width, y, z), math.radians(toe))
        extension, flexion = map(math.radians, curve(ARM[name], t))
        walk = name == "walk"
        arm = compose(rot(X, extension), rot(Z, -side*(.515 if walk else .49)))
        # Keep elbows close and carry the hands inward on the forward stroke.
        inward = -.12 if walk else .14-.24*extension
        fore = apply(rot(X, extension-flexion), (-side*inward, -1., 0.))
        forearm = compose(align(apply(arm, sub(bind[wrist], bind[shoulder+1])), fore), arm)
        q[shoulder] = compose(inv(q[0]), arm)
        q[shoulder+1] = compose(inv(arm), forearm)
        hand(q, bind, side, wrist, .04, 1.12 if walk else 1.78)
    return root, q


# One second at 5 m/s takeoff speed. Both one-shots include the apex.
# Time, pitch, twist, then left and right (ankle Z/Y, toe pitch,
# shoulder extension, elbow flexion). Distances in metres, angles in degrees.
FLIGHT = [
    (0.,  7, 2,  .056,.105,  6,  5,50,  -.108,.120, 10,  -5,57),
    (.12, 5, 4,  .131,.181, 15, 11,63,  -.184,.175, 22, -13,78),
    (.28, 4, 6,  .180,.279, 18, 14,72,  -.269,.236, 34, -21,87),
    (.39, 4, 6,  .174,.290, 16, 13,74,  -.276,.258, 37, -20,90),
    (.50, 5, 5,  .169,.255, 11, 11,72,  -.235,.253, 35, -17,86),
    (.66, 6, 3,  .151,.163,  5,  5,67,  -.162,.209, 26,  -9,78),
    (.83, 7, 1,  .114,.126,  2, -3,60,  -.075,.143, 13,  -6,67),
    (1.,  8, 0,  .059,.100,  0, -9,52,  -.033,.107,  4,  -7,55),
]


def flight_pose(bind, t):
    # Hold the landing keys on long falls. No displacement of the root.
    pitch, twist, *limbs = curve(FLIGHT, t, 2.)
    q = [REST]*len(bind)
    q[0] = compose(rot(Y, math.radians(twist)), rot(X, math.radians(pitch)))
    q[1] = compose(inv(q[0]), rot(X, math.radians(2.)))
    for side, _, j, w in SIDES:
        z, y, toe, extension, flexion = limbs[:5] if side > 0 else limbs[5:]
        planted_leg(q, bind, j+2, bind[0], (side*.103, y, z), math.radians(toe))
        arm = compose(rot(X, math.radians(extension)), rot(Z, -side*.55))
        fore = apply(rot(X, math.radians(extension-flexion)), (-side*.14, -1., 0.))
        q[j] = compose(inv(q[0]), arm)
        q[j+1] = align(sub(bind[w], bind[j+1]), apply(inv(arm), fore))
        hand(q, bind, side, w, .04, 1.42)
    return bind[0], q


def contact_pose(name, phase, s, ref, ankle, toe):
    pos = sub(ankle, ref)
    pitch = math.atan2(ankle[1]-toe[1], toe[2]-ankle[2])-.52
    if name in ("slide", "crouch_idle"):
        return (s*.17, .087, s*.22), 0.
    stride, support = STRIDES[name]
    if phase <= support:
        return (s*.124, .087, stride*(support*.5-phase)), 0.
    # Ease from toe-off back to the reference trajectory, then into
    # heel strike. The heel must clear the floor when the toe is down.
    u = (phase-support)/(1-support)
    mix = min(1., u*4, (1-u)*5)
    pitch = mix * max(-.25, min(1.1, pitch))
    z = stride*support*(u-.5)*(1-mix) + pos[2]*.86*mix
    lift = max(0., ankle[1]-.12)
    y = .087 + max(.15*math.sin(pitch), .68*lift*mix)
    return (s*.124, y, z), pitch


def retarget(bind, name, ref, phase):
    q = [REST]*len(bind)
    root = ref["pelvis"]
    spine = sub(ref["Head"], root)
    lean = math.atan2(spine[2], spine[1])
    twist = sub(ref["upperarm_l"], ref["upperarm_r"])
    yaw = -.6*math.atan2(twist[2], twist[0])
    lift = .0
    if name in ("crouch_idle", "crouch_walk"):
        lean *= .78
        lift = -.37 + .55*(root[1]-.45)
    if name == "slide":
        lean, lift = -.15, -.27
    if name in ("mantle", "vault"):
        lean *= .76
        lift = (-.1 if name == "mantle" else -.18)*math.sin(math.pi*phase)
    q[0] = compose(rot(Y, yaw), rot(X, lean))
    q[1] = compose(inv(q[0]), rot(X, .32*lean))
    q[2] = rot(X, -.16*lean)
    offset = add(bind[0], (0, lift, 0))
    for s, letter, j, w in SIDES:
        def point(bone):
            return ref[bone+"_"+letter]
        upper = sub(point("lowerarm"), point("upperarm"))
        lower = sub(point("hand"), point("lowerarm"))
        arm = align(sub(bind[j+1], bind[j]), upper)
        forearm = compose(align(apply(arm, sub(bind[w], bind[j+1])), lower), arm)
        q[j] = compose(inv(q[0]), arm)
        q[j+1] = compose(inv(arm), forearm)
        hand(q, bind, s, w, .07, 1.)
        if name in STRIDES or name in ("crouch_idle", "slide"):
            local = (phase + (0. if s == 1 else .5)) % 1.
            ankle, pitch = contact_pose(name, local, s, root, point("foot"), point("ball"))
            planted_leg(q, bind, j+2, offset, ankle, pitch)
        else:
            thigh = align(sub(bind[j+3], bind[j+2]), sub(point("calf"), point("thigh")))
            if name == "vault":
                # Pull both knees outward and up over the obstacle.
                tuck = math.sin(math.pi*phase)**2
                thigh = compose(rot(Z, s*.32*tuck), compose(rot(X, -.31*tuck), thigh))
            shin = align(sub(bind[j+4], bind[j+3]), sub(point("foot"), point("calf")))
            toe = sub(point("ball"), point("foot"))
            q[j+2] = compose(inv(q[0]), thigh)
            q[j+3] = compose(inv(thigh), shin)
            q[j+4] = compose(inv(shin), rot(X, math.atan2(-toe[1], toe[2])-.52))
    return offset, q


def water(bind, name, t):
    """Authored sculling, alternating reach/pull/recovery and flutter kick."""
    q = [REST]*len(bind)
    resting = name == "swim_idle"
    lean = {"swim_idle": .33, "swim": 1.03, "dive": 1.32}[name]
    wave = 2*math.pi*t
    q[0] = compose(rot(X, lean), rot(Y, .12*math.sin(wave)))
    q[1] = rot(X, -.58*lean)
    q[2] = rot(X, -.16*lean)
    for s, _, j, w in SIDES:
        phase = wave if s == 1 else wave+math.pi
        if resting:
            pull, spread = -.65+.16*math.sin(phase), .8+.2*math.cos(phase)
        else:
            pull = -.40 - 1.66*math.cos(phase)
            spread = .24 + .83*max(0., -math.sin(phase))
        arm = compose(rot(X, pull), rot(Z, s*(spread-.75)))
        q[j] = compose(inv(q[0]), arm)
        q[j+1] = rot(X, .04-.33*math.sin(phase))
        hand(q, bind, s, w, .04, .35)
        kick = phase if resting else 3*phase
        hip = lean-.47 if resting else lean
        q[j+2] = compose(inv(q[0]), compose(rot(X, hip+.18*math.sin(kick)), rot(Z, -.055*s)))
        q[j+3] = rot(X, (.56 if resting else .26)+.14*math.cos(kick))
        q[j+4] = rot(X, .39)
    level = {"swim_idle": -.055, "swim": .24, "dive": .04}[name]
    return add(bind[0], (0, level+.015*math.sin(wave*2), 0)), q


def frames(archive, bind, name, source, loop):
    if source:
        poses = list(reference(archive, source))
        # End frames of the reference are close, but not identical.
        if loop:
            poses[-1] = poses[0]
        n = len(poses)-1
        for i, points in enumerate(poses):
            yield retarget(bind, name, points, i/n)
    elif name in ("jump", "fall"):
        for i in range(31):
            yield flight_pose(bind, i/60 + (.5 if name == "fall" else 0.))
    elif name in FOOT:
        for i in range(101):
            yield stride_pose(bind, name, i/100)
    elif name in ("seated", "idle"):
        for i in range(25):
            yield rest_pose(bind, i/24, name == "seated")
    else:
        for i in range(49):
            yield water(bind, name, i/48)


def smooth(values, loop):
    """Low-pass the retimed strides in the local quaternion hemisphere."""
    n = len(values)-int(loop)
    for _ in range(2):
        curve = []
        for i in range(n):
            prev = values[(i-1) % n] if i or loop else values[i]
            following = values[(i+1) % n] if i+1 < n or loop else values[i]
            centre = values[i]
            assert dot(centre, prev) > 0 and dot(centre, following) > 0
            curve.append(unit(add(mul(centre, 2), add(prev, following))))
        values = curve
    return values+[values[0]] if loop else values


def pack(archive):
    doc, _ = glb(HUMAN.read_bytes())
    nodes = [doc["nodes"][i] for i in doc["skins"][0]["joints"]]
    bind = [n["translation"] for n in nodes]
    assert len(nodes) == len(PARENTS)
    for i, parent in enumerate(PARENTS):
        if parent >= 0:
            nodes[i]["translation"] = sub(bind[i], bind[parent])
            nodes[parent].setdefault("children", []).append(i)

    raw = bytearray()
    views, accessors, animations = [], [], []

    def accessor(values, kind, **metadata):
        index = len(views)
        data = b"".join(struct.pack("<"+"f"*len(v), *v) for v in values)
        views.append(dict(buffer=0, byteOffset=len(raw), byteLength=len(data)))
        raw.extend(data)
        accessors.append(dict(bufferView=index, componentType=5126,
                              count=len(values), type=kind, **metadata))
        return index

    for name, (duration, source, loop) in CLIPS.items():
        samples = list(frames(archive, bind, name, source, loop))
        if loop:
            samples[-1] = samples[0]
        times = [(duration*i/(len(samples)-1),) for i in range(len(samples))]
        time = accessor(times, "SCALAR", min=[0.], max=[duration])
        channels, samplers = [], []

        def channel(node, path, values):
            channels.append(dict(sampler=len(samplers), target=dict(node=node, path=path)))
            out = accessor(values, "VEC3" if path == "translation" else "VEC4")
            samplers.append(dict(input=time, output=out, interpolation="LINEAR"))

        channel(0, "translation", [pos for pos, _ in samples])
        for node in range(len(nodes)):
            values = []
            for _, rotations in samples:
                q = unit(rotations[node])
                if values and dot(values[-1], q) < 0:
                    q = mul(q, -1)
                values.append(q)
            if source:
                values = smooth(values, loop)
            channel(node, "rotation", values)
        animations.append(dict(name=name, channels=channels, samplers=samplers))

    asset = {"version": "2.0", "generator": "OMG bake_character_animation.py",
             "copyright": "Reference motion: Quaternius and KinemIQ (CC0 1.0)"}
    root = dict(asset=asset, scene=0, scenes=[dict(nodes=[0])], nodes=nodes, animations=animations,
                buffers=[dict(byteLength=len(raw))], bufferViews=views, accessors=accessors)
    header = json.dumps(root, separators=(",", ":"), allow_nan=False).encode()
    header += b" " * (-len(header) % 4)
    return (struct.pack("<4sIII4s", b"glTF", 2, 28+len(header)+len(raw), len(header), b"JSON")
            + header + struct.pack("<I4s", len(raw), b"BIN\0") + raw)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, default=ROOT/"build"/ARCHIVE)
    parser.add_argument("--output", type=Path, default=HUMAN.parent/"animations"/"locomotion.glb")
    args = parser.parse_args()
    if not args.archive.exists():
        args.archive.parent.mkdir(parents=True, exist_ok=True)
        with urlopen(URL, timeout=60) as response:
            args.archive.write_bytes(response.read())
    if hashlib.sha256(args.archive.read_bytes()).hexdigest() != SHA:
        raise ValueError("Reference GLB archive checksum mismatch")
    with zipfile.ZipFile(args.archive) as archive:
        asset = pack(archive)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(asset)
    print(hashlib.sha256(asset).hexdigest(), args.output)
