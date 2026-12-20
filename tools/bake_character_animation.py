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
    "walk": (1., "Walk_forwards", True),
    "jog": (.70, "Run_jog_forwards", True),
    "sprint": (.56, "Run_sprint", True),
    "crouch_idle": (3., "Idle_crouching", True),
    "crouch_walk": (1.1, "Walk_crouched_forwards", True),
    "jump": (.28, "Jump_take_off", False),
    "fall": (1., "Jump_in_the_air", True),
    "slide": (1.1, "Idle_crouching", True),
    "mantle": (.65, "Move_climb_up_1_m", False),
    "vault": (.45, "Move_climb_up_1_m", False),
    "swim_idle": (2., None, True),
    "swim": (1.4, None, True),
    "dive": (1.2, None, True),
    "seated": (3., None, True),
}
# Stride distance and planted fraction. Phase zero is left heel strike.
STRIDES = {"walk": (1.35, .5), "jog": (2.31, .30), "sprint": (3.36, .22), "crouch_walk": (1.32, .5)}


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
    if name in ("walk", "jog", "sprint"):
        lean *= .59
        lift = (root[1]-.97)*.64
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
        hand(q, bind, s, w, .07, 1.25 if name in ("jog", "sprint") else 1.)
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
            pull = -.26 - 1.27*math.cos(phase)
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
    level = {"swim_idle": -.055, "swim": .17, "dive": .04}[name]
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
