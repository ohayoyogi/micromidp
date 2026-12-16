#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Record real linuxdev offscreen snapshots and logical key presses, not a desktop substitute."""
import argparse
from hashlib import sha256
from pathlib import Path
import subprocess
from zipfile import ZipFile

KEY_SCRIPT = """wait 2200
status
tap STAR 140
wait 450
snap 01-hover.ppm
wait 500
snap 02-hover-still.ppm
tap DIGIT_5 140
tap STAR 140
wait 650
tap STAR 140
wait 500
snap 03-bank.ppm
key LEFT down
wait 650
key LEFT up
wait 500
snap 04-turned.ppm
tap HASH 140
wait 550
snap 05-grid.ppm
tap DIGIT_5 140
wait 450
snap 06-countdown.ppm
key UP down
wait 3600
snap 07-driving.ppm
key RIGHT down
wait 420
key RIGHT up
tap DIGIT_5 140
wait 650
snap 08-boost.ppm
key UP up
key DOWN down
wait 550
key DOWN up
wait 350
snap 09-braked.ppm
status
quit
"""


def ppm(path):
    with path.open('rb') as src:
        if src.readline().strip() != b'P6':
            raise ValueError(f'{path}: expected a binary PPM')
        size = src.readline()
        while size.startswith(b'#'):
            size = src.readline()
        if tuple(map(int, size.split())) != (240,320) or src.readline().strip()!=b'255':
            raise ValueError(f'{path}: expected a 240x320 RGB LCD')
        data = src.read()
        if len(data)!=240*320*3:
            raise ValueError(f'{path}: incomplete frame')
        return data


def middle(data):
    return b''.join(data[(y*240+32)*3:(y*240+208)*3] for y in range(48,217))


def verify(out):
    frames = [ppm(out/ln.split(' ',1)[1]) for ln in KEY_SCRIPT.splitlines()
              if ln.startswith('snap ')]
    ncolors = len({frames[0][i:i+3] for i in range(0,len(frames[0]),3)})
    # Wren intentionally uses a 16-entry palette. Test the central model
    # region, not an arbitrary total color count for the whole LCD.
    body=middle(frames[0])
    bright=sum(max(body[i:i+3]) >= 170 for i in range(0,len(body),3))
    if ncolors < 16 or bright < 600:
        raise ValueError(f'Expected Wren geometry: {ncolors} colors, {bright} bright model pixels')
    if frames[0]!=frames[1]:
        raise ValueError('Wren did not pause')
    for b,c,what in [(1,2,'bank motion'),(2,3,'model rotation'),
        (3,4,'race switch'),(4,5,'race countdown'),(5,6,'race departure'),
        (6,7,'progress through steering/boost'),(7,8,'progress through braking')]:
        if middle(frames[b])==middle(frames[c]):
            raise ValueError(f'LCD geometry did not change: {what}')
    for i, f in enumerate(frames,1):
        print(f'{i:02d} LCD RGB SHA256 {sha256(f).hexdigest()}')
    print('Frame comparison passed. Inspect the snapshots for exact poses and race HUD:')
    print('the image-difference assertions are not OCR or proof of physical input.')


def app_only(path):
    with ZipFile(path) as z:
        classes=[x for x in z.namelist() if x.endswith('.class')]
        if not classes or any(not c.startswith('com/micromidp/m3d/') for c in classes):
            raise ValueError('Expected only original sample classes, no bundled runtime library')
        manifest=z.read('META-INF/MANIFEST.MF')
        if b'MicroEdition-Profile: KDDIP-3.0' not in manifest:
            raise ValueError('Expected the KDDIP-3.0 manifest')
        for n in ['wren.mbac','wren.mtra','META-INF/LICENSE']:
            z.getinfo(n)
    print('MIDlet SHA256',sha256(path.read_bytes()).hexdigest())


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('runtime',type=Path)
    p.add_argument('jar',type=Path)
    p.add_argument('output',type=Path,help='new test-output directory')
    p.add_argument('--verify-only',action='store_true',help='compare an existing capture')
    args=p.parse_args()
    if args.verify_only:
        return verify(args.output)
    runtime=args.runtime.resolve(strict=True)
    jar=args.jar.resolve(strict=True)
    app_only(jar)
    out=args.output.resolve()
    out.mkdir(parents=True)
    (out/'data').mkdir()
    (out/'cache').mkdir()
    (out/'keys.txt').write_text(KEY_SCRIPT)
    cmd=[str(runtime),'--display','sim:240x320','--input','cmd:-','--audio','none',
         '--lib',str(runtime.parent/'lib'),'--appdb',str(runtime.parent/'appdb'),
         '--on-exit','quit','--data',str(out/'data'),'--cache',str(out/'cache'),str(jar)]
    (out/'runtime.sha256').write_text(sha256(runtime.read_bytes()).hexdigest()+'\n')
    with (out/'stdout.txt').open('wb') as stdout, (out/'stderr.txt').open('wb') as stderr:
        subprocess.run(cmd,cwd=out,input=KEY_SCRIPT.encode('ascii'),stdout=stdout,
                       stderr=stderr,check=True,timeout=55)
    verify(out)


if __name__=='__main__': main()
