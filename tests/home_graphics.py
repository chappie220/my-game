"""Replay actual walk inputs on an isolated Vulkan target. Keep last-run captures."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile
import wave


runtime, root = map(Path, sys.argv[1:])
root.mkdir(parents=True, exist_ok=True)
env = os.environ.copy()
for key in ('DISPLAY', 'WAYLAND_DISPLAY', 'WAYLAND_SOCKET', 'XAUTHORITY'):
    env.pop(key, None)
env['SDL_VIDEO_DRIVER'] = 'dummy'
env['SDL_AUDIO_DRIVER'] = 'dummy'
size = '401x269'  # exercise partial quads in the post process
house = '16419026036488439445'  # same facade at both times of day
options = ['--play', '--building', house, '--no-hud']


def run(name, *args, ok=True, frames=1, dimensions=size):
    command = [runtime, '--headless', '--validation', '--size', dimensions, '--frames',
               str(frames), *args]
    result = subprocess.run(command, env=env, timeout=120, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    log = result.stdout
    (root / f'{name}.log').write_text(log)
    if ok:
        assert result.returncode == 0 and f'Rendered={frames} ' in log, log
        assert 'offscreen ' + dimensions in log and 'Walk finish' in log, log
    else:
        assert result.returncode > 0 and '[ERROR]' in log, log
    assert not any(key in log for key in ('Validation Error', 'VUID-', 'SYNC-HAZARD')), log
    return log


def pixels(path, dimensions=size):
    with path.open('rb') as f:
        assert f.readline().strip() == b'P6'
        w, h = map(int, f.readline().split())
        assert f'{w}x{h}' == dimensions and f.readline().strip() == b'255'
        data = f.read()
    assert len(data) == w * h * 3 and len(set(data)) > 40, path
    return data


def shot(name, *args, frames=1, building=house, dimensions=size):
    path = root / f'{name}.ppm'
    path.unlink(missing_ok=True)
    log = run(name, '--play', '--building', building, '--no-hud', *args,
              '--capture', path, frames=frames, dimensions=dimensions)
    assert f'Walk building={building} ' in log
    return pixels(path, dimensions), log


def change(a, b, tolerance=15):
    return sum(abs(i-j) > tolerance for i, j in zip(a, b)) / len(a)


def pose(log):
    return re.search(r'Walk finish (x=.+? room=\d+) ', log)[1]


def plank_joints():
    # The eight grooves used to break into dashes as their width fell below
    # a pixel. Compare at the same pose against an area-averaged reference.
    address = '9523210320405049838'
    width, height, scale = 601, 401, 4
    args = ('--route', 'entrance', '--hour', '15.75')
    regular, a = shot('planks', *args, building=address, dimensions=f'{width}x{height}')
    sharp, b = shot('planks-reference', *args, building=address,
                    dimensions=f'{scale*width}x{scale*height}')
    assert pose(a) == pose(b)

    def value(image, stride, x, y):
        i = 3 * (y * stride + x)
        return .2126*image[i] + .7152*image[i+1] + .0722*image[i+2]

    # Inside the boards, clear of the hinge, trim and handle.
    errors = 0
    for y in range(78, 296):
        for x in range(270, 354):
            mean = sum(value(sharp, scale*width, scale*x+i, scale*y+j)
                       for i in range(scale) for j in range(scale)) / (scale*scale)
            errors += abs(value(regular, width, x, y) - mean) > 20
    assert errors < .005 * (296-78) * (354-270), errors


def frontage(work, shop, hour, count):
    # At 3/8 of the walk the near and street facades share the shop windows.
    # Reject high-frequency coverage noise without requiring exact RGB values.
    folder = Path(work) / f'frontage-{hour}'
    log = run(folder.name, '--play', '--building', shop, '--no-hud', '--hour', hour,
              '--route', 'frontage', '--capture-sequence', folder, frames=count)
    assert 'room=0 ' not in log and 'visited=1 ' in log
    assert len(list(folder.glob('*.ppm'))) == count
    patch = folder / f'{3*(count-1)//8:05}.ppm'
    image = pixels(patch)
    (root / f'{folder.name}.ppm').write_bytes(patch.read_bytes())

    def light(x, y):
        r, g, b = image[3*(401*y+x):3*(401*y+x+1)]
        return .2126*r + .7152*g + .0722*b

    dots = 0
    for y in range(125, 149):
        for x in range(218, 246):
            middle = sorted(light(x+i, y+j) for i in (-1, 0, 1) for j in (-1, 0, 1))[4]
            dots += abs(middle-light(x, y)) > 10
    assert dots < .2*28*24, (folder, dots)
    if hour == '18.35':
        # Outbound, distant shell and return must all have a lit entrance.
        for i in range(5, 12):
            frame = pixels(folder / f'{i:05}.ppm')
            lit = sum(frame[3*(y*401+x)] > 92 for y in range(118, 154) for x in range(182, 207))
            assert lit > 20, (i, lit)
    return pose(log)


plank_joints()
day, living = shot('living', '--route', 'living')
night, after = shot('night', '--route', 'living', '--hour', '21')
off, dark = shot('lights-out', '--route', 'lights-out', '--hour', '21')
assert pose(living) == pose(after) == pose(dark)
assert change(day, night) > .35 and change(night, off) > .2
assert sum(day) > sum(night) > sum(off)
upper, upstairs = shot('upstairs', '--route', 'upstairs')
assert 'room=0 ' not in upstairs and pose(upstairs) != pose(living)
assert change(day, upper) > .2
floor1, _ = shot('section-1', '--cutaway', '1')
floor2, _ = shot('section-2', '--cutaway', '2')
# The starting point in the street is closer to a different property.
bad_section = run('section-neighbour', '--play', '--building', '1972274169496020430',
                  '--cutaway', '2', ok=False)
assert 'cutaway floor above this building' in bad_section
assert change(floor1, floor2) > .02

with tempfile.TemporaryDirectory(dir=root) as work:
    # No audio device. The same control inputs must produce the same
    # mechanically timed sound regardless of how many pictures we read back.
    visit = Path(work) / 'visit.wav'
    other = Path(work) / 'other.wav'
    closed, log = shot('doorstep', '--route', 'doorstep', '--capture-audio', visit, frames=19)
    once, _ = shot('single', '--route', 'doorstep', '--capture-audio', other)
    assert change(once, closed, 4) < .005 and 'room=0 ' not in log
    # The optical path sees the live street without taking the body outside.
    # On load the player is still looking at a closed door from the hall.
    optical_slot = ['--home-state', Path(work)/'optical']
    view, eye = shot('peephole', '--route', 'peephole', *optical_slot)
    interior, body = shot('viewer-released', '--paused', *optical_slot)
    assert pose(eye) == pose(body) and 'room=0 ' not in eye
    # Exercise odd patch origins and the transition from the load notice
    # to a longer combination of door bindings on the live HUD.
    seq = Path(work)/'door-hud'
    run('door-hud', '--play', '--building', house, *optical_slot, '--paused', '--fps', '3',
        '--capture-sequence', seq, frames=14, dimensions='401x302')
    assert len(list(seq.glob('*.ppm'))) == 14
    assert (seq/'00013.ppm').read_bytes().startswith(b'P6\n401 302\n255\n')
    assert change(view, interior) > .4
    assert not any(view[:401*6*3]) and not any(view[-401*6*3:])
    assert sum(view[(y*401+x)*3] for y in range(104,164) for x in range(140,260)) > 7200*35
    assert visit.read_bytes() == other.read_bytes()
    ticks = int(re.search(r'sequence_ticks=(\d+)', log)[1])
    with wave.open(str(visit), 'rb') as sound:
        assert sound.getparams()[:4] == (2, 2, 48000, ticks*800)
        active = [i for i in range(ticks) if any(sound.readframes(800))]
        assert len(active) > 60 and active[0] > 120 and active[-1] < ticks-30
        assert sum(b-a > 10 for a, b in zip(active, active[1:])) >= 3
    run('existing-track', *options, '--route', 'door', '--capture-audio', visit, ok=False)
    assert visit.read_bytes() == other.read_bytes()
    run('silent-fixed', *options, '--capture-audio', Path(work)/'unused.wav', ok=False)
    run('same-output', *options, '--route', 'door', '--capture-audio', Path(work)/'both',
        '--capture', Path(work)/'both', ok=False)
    entrance, midday = shot('entrance', '--route', 'entrance')
    dusk, evening = shot('porch', '--route', 'entrance', '--hour', '21')
    assert pose(midday) == pose(evening) and change(entrance, dusk) > .35
    # Top half of the recessed leaf must stay lit at night.
    assert sum(dusk[((y*401+x)*3)] for y in range(59,121) for x in range(175,225)) > 3100*45
    hardware, _ = shot('hardware', '--route', 'hardware')
    assert change(hardware, entrance) > .25
    loose, hand = shot('thumbturn', '--route', 'thumbturn')
    latch_slot = ['--home-state', Path(work)/'locked']
    secured, locked = shot('locked', '--route', 'locked', *latch_slot)
    latched, resumed = shot('locked-load', '--paused', *latch_slot)
    assert pose(hand) == pose(locked) == pose(resumed)
    assert change(secured, latched, 4) < .005
    # The knob turns under a stationary lever. Both stops should change
    # only a small part of the frame at this fixed close-up.
    assert .00004 < change(loose, secured, 26) < .01
    assert sum(abs(loose[j]-secured[j]) > 26
               for y in range(143,167) for x in range(191,217)
               for j in range((y*401+x)*3, (y*401+x)*3+3)) > 24
    angled, a = shot('ajar', '--route', 'ajar', '--home-state', Path(work)/'hinge')
    restored, b = shot('ajar-load', '--paused', '--home-state', Path(work)/'hinge')
    assert pose(a) == pose(b) and change(angled, restored, 4) < .005
    assert change(angled, closed) > .25
    # The shop frame stays fixed. The pane and its metalwork must restore
    # at the same angle under the exterior and hall lights.
    shop = '6420633451704098691'
    glass_slot = ['--home-state', Path(work)/'glass', '--hour', '18.35']
    glazed, opened = shot('shop', '--route', 'ajar', *glass_slot, building=shop)
    reloaded, again = shot('shop-load', '--paused', *glass_slot, building=shop)
    assert pose(opened) == pose(again) and 'loaded=1 recovered=false' in again
    assert change(glazed, reloaded, 4) < .005
    assert change(glazed, angled) > .25
    opaque_only = run('shop-viewer', '--play', '--building', shop, '--route', 'peephole', ok=False)
    assert 'address has no door viewer' in opaque_only
    day_return = frontage(work, shop, '15.75', 9)
    dusk_return = frontage(work, shop, '18.35', 17)
    assert day_return == dusk_return
    slot = Path(work) / 'progress'
    previous = Path(str(slot) + '.prev')
    flags = ['--home-state', slot]
    window, saved = shot('window', '--route', 'window', *flags, frames=6)
    assert 'revision=1' in saved and 'room=0 ' not in saved
    restart, loaded = shot('loaded', *flags, '--paused')
    assert pose(saved) == pose(loaded) and 'loaded=1 recovered=false' in loaded
    assert change(window, restart, 4) < .01
    assert previous.is_file()
    original = previous.read_bytes()
    slot.write_bytes(slot.read_bytes()[:14])
    recovered, backup = shot('recovered', *flags, '--paused')
    assert pose(saved) == pose(backup) and 'loaded=1 recovered=true' in backup
    assert change(window, recovered, 4) < .01
    assert previous.read_bytes() == original and len(slot.read_bytes()) > 14
    current = slot.read_bytes()
    for name, args in [('slot-alias', ['--capture', previous]),
                       ('primary-alias', ['--profile', slot]),
                       ('wrong-world', ['--hour', '7']),
                       ('tour-restart', ['--route', 'home'])]:
        run(name, *options, *flags, *args, ok=False)
        assert slot.read_bytes() == current and previous.read_bytes() == original

    seq = Path(work) / 'tour'
    log = run('tour', *options, '--route', 'home', '--capture-sequence', seq, frames=15)
    front, street = shot('front', '--paused')
    assert pose(log) == pose(street) and 'room=0 ' in log and 'visited=1 ' in log
    frames = list(map(pixels, sorted(seq.glob('*.ppm'))))
    assert len(frames) == 15 and change(front, frames[0], 4) < .005
    assert min(change(a, b) for a, b in zip(frames, frames[1:])) > .03
    assert change(front, frames[-1], 12) < .12
    (root / 'steps.ppm').write_bytes((seq / '00008.ppm').read_bytes())

for name, args in [('unknown-address', ['--play', '--building', '1']),
                   ('bad-floor', [*options, '--cutaway', '999']),
                   ('invalid-hour', ['--play', '--hour', 'nan']),
                   ('camera-clash', ['--play', '--city-view', 'street']),
                   ('inconsistent-tour', [*options, '--route', 'living', '--paused']),
                   ('conflicting-slot', [*options, '--world-state', root / 'other']),
                   ('wrong-view', ['--settlement', 'plain', '--route', 'home'])]:
    run(name, *args, ok=False)
print('Walk, hinged doors, offline sound, lighting, two sections, stairs and checkpoint recovery verified.')
