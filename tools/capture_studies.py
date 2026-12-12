"""Capture the 14 fixed worlds through the real CLI and Vulkan renderer."""
import argparse
import csv
import math
from pathlib import Path
import statistics
import subprocess
import sys
from tempfile import TemporaryDirectory

KEYS = ('gx-valley gx-mixed gx-hills delta manufacturing fringe north xiangzhou '
        'pass crossing oasis tropical polar world').split()


def run(args, log):
    with log.open('w') as target:
        result = subprocess.run(args, stdout=target, stderr=subprocess.STDOUT, timeout=180)
    if result.returncode:
        raise RuntimeError(f'{args} failed, see {log}')


def export(build, root, key):
    site = root / key
    site.mkdir(exist_ok=True)
    run([build / 'omg_civilization', 'study', key, site], site / 'planner.log')
    args = [build / 'omg_runtime', '--headless', '--settlement', 'study-' + key]
    with TemporaryDirectory() as tmp:
        ppm = Path(tmp) / 'capture.ppm'
        run(args + ['--validation', '--frames', '4', '--capture', ppm],
            site / 'runtime.log')
        subprocess.run(['ffmpeg', '-loglevel', 'error', '-y', '-i', ppm,
                        '-frames:v', '1', site / 'frame.png'], check=True)
    with (site / 'study.csv').open() as src:
        plan = next(csv.DictReader(src))
    log = (site / 'runtime.log').read_text()
    if not (f"study={key} plan={plan['plan']} region={plan['region']} " in log
            and f"Settlement {plan['layout']} center=" in log
            and 'Rendered=4 ' in log and 'synchronization validation requested' in log):
        raise RuntimeError(f'{key} runtime did not reproduce the survey')
    print(key, 'verified plan', plan['plan'], 'layout', plan['layout'], flush=True)


def measure(build, root, key):
    site = root / key
    frames = site / 'frames.csv'
    run([build / 'omg_runtime', '--headless', '--settlement', 'study-' + key,
         '--frames', '64', '--profile', frames], site / 'profile.log')
    with frames.open() as f:
        data = list(csv.DictReader(f))
    if len(data) != 64:
        raise RuntimeError(f'{key} incomplete frame profile')
    result = {'key': key}
    with (site / 'study.csv').open() as f:
        result.update(next(csv.DictReader(f)))
    for column in ('update_ms', 'frame_ms', 'previous_gpu_ms'):
        samples = sorted(float(row[column]) for row in data[8:])
        if not all(0 < n < 1.e6 for n in samples):
            raise RuntimeError(f'{key} invalid measurement for {column}')
        result[column + '_p50'] = statistics.median(samples)
        result[column + '_p95'] = samples[math.ceil(.95 * len(samples)) - 1]
    print(key, 'frame median', result['frame_ms_p50'], flush=True)
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--only', choices=['capture', 'profile'])
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    build = args.build.resolve()
    if args.only != 'profile':
        for key in KEYS:
            export(build, root, key)
        with (root / 'inspector.html').open('w') as out:
            subprocess.run([build / 'omg_civilization', 'inspect'],
                           check=True, stdout=out, timeout=180)
    if args.only != 'capture':
        rows = [measure(build, root, key) for key in KEYS]
        with (root / 'timings.csv').open('w', newline='') as f:
            table = csv.DictWriter(f, fieldnames=list(rows[0]))
            table.writeheader()
            table.writerows(rows)
    subprocess.run([sys.executable, Path(__file__).with_name('study_index.py'), root],
                   check=True)
