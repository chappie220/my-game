"""Capture and verify the six OMG portrait and street readbacks."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from PIL import Image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('runtime', type=Path)
    parser.add_argument('--output', type=Path, default=Path('/tmp'))
    parser.add_argument('--character-asset', type=Path)
    parser.add_argument('--views', nargs='+', default=['front','three-quarter','female','bust','full','street'])
    args = parser.parse_args()
    args.output.mkdir(exist_ok=True, parents=True)
    command = [str(args.runtime.resolve()), '--headless', '--validation', '--frames', '1',
               '--settlement', 'study-xiangzhou', '--play', '--no-hud', '--ai-effort', 'low',
               '--size', '1280x720']
    if args.character_asset:
        command.extend(['--character-asset', str(args.character_asset)])
    with tempfile.TemporaryDirectory(dir=args.output) as folder:
        for view in args.views:
            ppm = Path(folder) / (view+'.ppm')
            result = subprocess.run(command+['--xiangzhou-view',view,'--capture',str(ppm)],
                                    stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=240)
            print(result.stdout, flush=True)
            result.check_returncode()
            if ('core and synchronization validation requested' not in result.stdout or
                    any(s in result.stdout for s in ('Validation Error','VUID-','Validation reported errors'))):
                raise RuntimeError('Vulkan validation failed or unavailable')
            png = args.output / ('real_'+('34' if view=='three-quarter' else view)+'.png')
            with Image.open(ppm) as image:
                if image.size != (1280,720):
                    raise ValueError('Unexpected readback size')
                image.save(png)
            print(png, flush=True)


if __name__ == '__main__':
    main()
