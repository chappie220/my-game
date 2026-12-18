"""Validate the three 48 kHz Phase 3 demo captures with NumPy."""
import argparse
from pathlib import Path
import wave

import numpy as np


def read(path, seconds):
    with wave.open(str(path), 'rb') as stream:
        assert stream.getparams()[:4] == (2, 2, 48000, seconds*48000), path
        x = np.frombuffer(stream.readframes(seconds*48000), dtype='<i2').reshape(-1, 2)/32768
    peak = abs(x).max()
    rms = np.sqrt((x*x).mean(axis=0))
    assert len(x) == seconds*48000 and peak < .999 and rms.min() > .001, path
    assert abs(x[:, 0]-x[:, 1]).max() > .001, path
    print(path.name, "peak", peak, "RMS", rms)
    return x


def bands(x, second):
    # Average the stereo power of non-overlapping 100 ms Hann windows.
    chunks = x[second*48000:(second+2)*48000].reshape(-1, 4800, 2)
    spectrum = np.fft.rfft(chunks*np.hanning(4800)[None, :, None], axis=1)
    power = np.mean(abs(spectrum)**2, axis=(0, 2))
    return 10*np.log10([power[5:40].sum(), power[400:1200].sum()])


def verify(folder):
    cafe = read(folder/'01_outdoor_rainstorm_to_cafe_door_occlusion.wav', 22)
    read(folder/'02_cockpit_rain_wipers_and_hail.wav', 14)
    read(folder/'03_gale_wind_and_sand_grit.wav', 12)
    low, high = bands(cafe, 9) - bands(cafe, 6)
    print("Open minus closed (dB), 50-400 Hz:", low, "4-12 kHz:", high)
    assert high > 6 and high > low + 3
    # A right-panned 686 m flash at 12.5 s must be heard at 14.5 s.
    before = cafe[14*48000:14*48000+24000]
    after = cafe[14*48000+24000:15*48000]
    ratio = (after**2).mean(axis=0)/(before**2).mean(axis=0)
    print("Power change at thunder arrival (dB):", 10*np.log10(ratio))
    assert ratio[1] > 1.5 and ratio[1] > ratio[0]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path, default=Path('build/weather-audio'), nargs='?')
    verify(parser.parse_args().folder)
