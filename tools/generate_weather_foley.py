#!/usr/bin/env python3
"""Bake the OMG research soundbank on CUDA. See assets/audio/weather/README.md."""
import argparse
import hashlib
import json
from pathlib import Path
import wave
import zlib

import numpy as np
from scipy import signal

MODEL = "declare-lab/TangoFlux"
REVISION = "367005e963cb3a9fb2e03a46104d7de23e34ceea"
CODE = "164420faa2b3f8a28bb013ccde7006422a616fc7"
RATE = 48000
STEMS = [
    ("rain_asphalt_bed.wav", 8, True,
     "steady continuous fine water spray falling onto wet coarse asphalt pavement from twenty meters away, wide open outdoor acoustic, even broadband texture, no thunder, no wind gusts, no voices"),
    ("rain_puddle_drops.wav", 8, True,
     "sparse individual water droplets splashing irregularly into shallow puddles on rough asphalt, crisp liquid plinks and tiny surface splashes, close dry recording, no wind, no thunder"),
    ("rain_glass_pane.wav", 8, True,
     "steady small water drops tapping softly against a thick tempered glass storefront window from indoors, subtle hollow glass resonance, dry close stereo recording, no music, no voices"),
    ("rain_car_roof_metal.wav", 8, True,
     "steady raindrops drumming rapidly on a thin painted sheet-steel car roof panel heard from inside a closed upholstered cabin, damped metallic patter, dry interior recording"),
    ("hail_impacts_dry.wav", 6, False,
     "hard marble-sized solid ice pellets bouncing, striking, and clattering sharply against wet concrete slabs and tempered glass panes, crisp brittle high-frequency impacts, dry close recording"),
    ("wind_air_rush.wav", 8, True,
     "strong turbulent outdoor airflow rushing smoothly through open air with gentle low-frequency pressure fluctuations, airy broadband pink-like rush, no whistling, no rain, no voices"),
    ("wind_frame_whistle.wav", 8, True,
     "fast air stream squeezing and whistling softly past narrow aluminum window frames and sharp concrete building edges, subtle breathy resonant howl, dry recording, no music"),
    ("grit_sand_glass.wav", 8, True,
     "fine dry quartz sand grains and tiny ice crystals blown rapidly against glass window panes and rough concrete walls, continuous crisp granular scraping and hissing friction, dry recording"),
    ("thunder_crack_close.wav", 4, False,
     "sharp high-voltage electrical arc crack followed immediately by a single dry percussive air shockwave snap in open air, crisp transient onset, no rain, no background hiss"),
    ("thunder_rumble_far.wav", 8, False,
     "deep low-frequency sub-bass thunder pressure wave rolling and reverberating slowly between distant concrete buildings, 30 Hz to 140 Hz deep atmospheric rumble, no rain, no wind"),
    ("wiper_rubber_glass.wav", 2, False,
     "soft flexible rubber windshield wiper blade gliding smoothly across wet glass with faint damped rubber-on-water friction and quiet electric servo hum, close car interior recording"),
]


def rms(x):
    return np.sqrt(np.mean(x*x))


def rotate_seam(x):
    # Keep the seam at a low-slope stereo sample without changing duration.
    shift = np.argmin(np.max(abs(np.diff(x[:RATE], axis=0)), axis=1))+1
    return np.roll(x, -shift, axis=0)


def process(raw, seconds, loop, name):
    if raw.shape[0] != 2 or not np.isfinite(raw).all():
        raise ValueError(f"Invalid stereo generation: {name}")
    x = signal.resample_poly(raw.T.astype(np.float64), 160, 147, axis=0)
    x = signal.sosfilt(signal.butter(2, 20, 'highpass', fs=RATE, output='sos'), x, axis=0)
    count = RATE * seconds
    if loop:
        # Wrap the extra second onto the head. Both ends now belong to
        # adjacent samples of the same recording, including filter history.
        x = x[RATE//2:RATE//2+count+RATE]
        angle = np.linspace(0, np.pi/2, RATE)[:, None]
        x[:RATE] = x[count:] * np.cos(angle) + x[:RATE] * np.sin(angle)
        x = x[:count]
        x = rotate_seam(x)
    else:
        if name.startswith("thunder_crack"):
            onset = np.argmax(np.max(abs(x), axis=1) > .18*np.max(abs(x)))
            x = x[max(0, onset-96):]
        x = x[:count]
        x[:48] *= np.linspace(0, 1, 48)[:, None]
        x[-2400:] *= np.linspace(1, 0, 2400)[:, None]
    if x.shape != (count, 2) or rms(x) < 1e-6:
        raise ValueError(f"Short or silent generation: {name}")
    return master(x, loop, name)


# Auditioned T4 take selections (seconds after the initial loop edit).
# Keep speech, music and untriggered thunder out of the continuous layers.
# Each grain is a stereo excerpt of that source; there is no noise generator.
TAKES = {
    "rain_asphalt_bed.wav": (.32, 2.85, .31, 170),
    "rain_puddle_drops.wav": (.03, 3.92, .48, 350),
    "rain_glass_pane.wav": (.15, 4.55, .31, 380),
    "wind_air_rush.wav": (.30, 5.95, .72, 35),
    "wind_frame_whistle.wav": (2.98, 4.26, .42, 180),
    "grit_sand_glass.wav": (3.50, 7.85, .067, 1750),
}


def edit_take(pcm, name, seed):
    x = pcm.astype(float)/32768
    if name in TAKES:
        start, end, hop, cutoff = TAKES[name]
        x = signal.sosfilt(signal.butter(2, cutoff, 'highpass', fs=RATE, output='sos'), x, axis=0)
        rng = np.random.default_rng(seed)
        bed = np.zeros_like(x)
        # Periodic overlap-add. Consecutive half-sine windows sum to unit power.
        count = round(len(x)/(hop*RATE))
        edges = np.rint(np.arange(count+2)*len(x)/count).astype(int)
        for i in range(count):
            a, b, c = edges[i:i+3]
            first = rng.integers(round(start*RATE), round(end*RATE)-(c-a))
            phase = np.r_[np.arange(b-a)/(b-a), 1+np.arange(c-b)/(c-b)]
            bed[np.arange(a,c) % len(x)] += x[first:first+c-a]*np.sin(phase*np.pi/2)[:, None]
        x = rotate_seam(bed)
    elif name == "thunder_crack_close.wav":
        # Retain the leading arc and gate the sustained hiss after its decay.
        t = np.arange(len(x))/RATE
        x *= np.exp(-12*np.maximum(0, t-.09))[:, None]
    elif name == "rain_car_roof_metal.wav":
        x = signal.sosfilt(signal.butter(2, 130, 'highpass', fs=RATE, output='sos'),
                           np.tile(x,(2,1)), axis=0)[len(x):]
        x = rotate_seam(x)
    return master(x, name in TAKES or name == "rain_car_roof_metal.wav", name)


def master(x, loop, name):
    if rms(x) < 1.e-6:
        raise ValueError(f"No signal: {name}")
    x *= min(10**((-22 if loop else -20)/20)/rms(x), .89/np.max(abs(x)))
    pcm = np.rint(x*32768).astype('<i2')
    y = pcm.astype(float)/32768
    if not np.isfinite(x).all() or np.max(abs(x)) >= .999 or min(map(rms, y.T)) < .0003:
        raise ValueError(f"Invalid level: {name}")
    if loop and np.max(abs(y[0]-y[-1])) > .001:
        raise ValueError(f"Loop discontinuity: {name}")
    return pcm, 20*np.log10(rms(y)), 20*np.log10(np.max(abs(y)))


def generate(output):
    import torch
    from huggingface_hub import snapshot_download
    from safetensors.torch import load_file
    from diffusers import AutoencoderOobleck
    from model import TangoFlux  # pinned upstream model.py in the burst working directory

    print(torch.cuda.get_device_name(), torch.__version__)
    root = Path(snapshot_download(MODEL, revision=REVISION, allow_patterns=["*.safetensors", "config.json"]))
    net = TangoFlux(json.loads((root/"config.json").read_text()))
    missing, extra = net.load_state_dict(load_file(root/"tangoflux.safetensors"), strict=False)
    if extra or set(missing) - {"text_encoder.encoder.embed_tokens.weight"}:
        raise ValueError((missing, extra))
    net.eval().cuda()
    vae = AutoencoderOobleck()
    vae.load_state_dict(load_file(root/"vae.safetensors"))
    vae.eval().cuda()
    if vae.config.sampling_rate != 44100:
        raise ValueError("Wrong decoder sample rate")
    manifest = dict(model=MODEL, revision=REVISION, code=CODE, steps=50, guidance=4.5,
                    license="Non-commercial research only; see https://huggingface.co/declare-lab/TangoFlux#license",
                    sample_rate=RATE, stems=[])
    output.mkdir(parents=True, exist_ok=True)
    for i, (name, seconds, loop, prompt) in enumerate(STEMS):
        seed = 74821+i
        with torch.inference_mode():
            latent = net.inference_flow(prompt, duration=seconds+2, seed=seed, num_inference_steps=50,
                                        guidance_scale=4.5, disable_progress=True)
            raw = vae.decode(latent.transpose(2, 1)).sample[0].cpu().numpy()
        pcm, level, peak = process(raw, seconds, loop, name)
        pcm, level, peak = edit_take(pcm, name, seed)
        path = output/name
        with wave.open(str(path), 'wb') as f:
            f.setparams((2, 2, RATE, 0, 'NONE', 'not compressed'))
            f.writeframes(pcm.tobytes())
        manifest["stems"].append(dict(file=name, seed=seed, loop=loop, seconds=seconds, prompt=prompt,
                                      take=TAKES.get(name), rms_dbfs=level, peak_dbfs=peak, crc32=zlib.crc32(path.read_bytes())))
        print(name, seed, level, peak)
    (output/"manifest.json").write_text(json.dumps(manifest, indent=2)+"\n")
    paths = [output/name for name, *_ in STEMS] + [output/"manifest.json"]
    (output/"SHA256SUMS").write_text("".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in paths))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=Path("assets/audio/weather"))
    generate(parser.parse_args().output)
