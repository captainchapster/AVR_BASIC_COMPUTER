"""Build the colour video card's firmware and run it on the emulated card.

    python hardware/rev2/cards/colour_video/firmware/run.py

It compiles colour_video/ with arduino-cli (MightyCore ATmega1284, 20 MHz external crystal),
builds emulator/cardemu.exe, and runs the firmware on it, with the card's switch at VGA and
then at TV: the pictures go in images/ next to this file (vga_... and tv_...), and the timing
measurements are printed.
"""
import glob, os, shutil, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..', '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'emulator'))
import build   # emulator/build.py: finds arduino-cli and g++

OPTIONS = 'clock=20MHz_external,variant=modelP,pinout=standard,BOD=2v7,eeprom=keep,LTO=Os_flto,bootloader=no_bootloader,JTAG=disabled,baudrate=default'
OUT = os.path.join(ROOT, 'emulator', 'build', 'card')
EXE = os.path.join(ROOT, 'emulator', 'build', 'cardemu.exe')


def firmware():
    cli = build.find_arduino_cli()
    boards = subprocess.run([cli, 'board', 'listall', '1284'], capture_output=True, text=True).stdout
    fqbn = next(w for line in boards.splitlines() for w in line.split() if w.endswith(':avr:1284') and 'MightyCore' in w)
    r = subprocess.run([cli, 'compile', '--fqbn', fqbn + ':' + OPTIONS, '--build-path', OUT, '--warnings', 'default',
                        os.path.join(HERE, 'colour_video')], capture_output=True, text=True)
    if r.returncode:
        print(r.stdout[-4000:], r.stderr[-4000:]); sys.exit('the card firmware did not compile')
    for line in r.stdout.splitlines():
        if line.startswith(('Sketch uses', 'Global variables')):
            print(' ', line.split('. ')[0])
    return glob.glob(os.path.join(OUT, '*.ino.elf'))[0]


def emulator():
    gxx, bindir = build.find_gxx()
    src = [os.path.join(ROOT, 'emulator', f) for f in ('cardemu.cpp', 'colourcard.h', 'avr.h')]
    if os.path.exists(EXE) and os.path.getmtime(EXE) > max(map(os.path.getmtime, src)):
        return
    env = dict(os.environ, PATH=bindir + os.pathsep + os.environ['PATH'])
    if subprocess.run([gxx, '-O2', '-std=c++20', '-static', '-o', EXE, src[0]], env=env).returncode:
        sys.exit('cardemu did not compile')


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    elf = firmware()
    emulator()
    img = os.path.join(HERE, 'images'); os.makedirs(img, exist_ok=True)
    frames = sys.argv[1] if len(sys.argv) > 1 else '12'
    code = 0
    for mode in ('vga', 'tv'):
        code |= subprocess.run([EXE, elf, img, frames, mode]).returncode
        print()
    try:                                 # the pictures as PNG, if Pillow is there
        from PIL import Image
        for bmp in glob.glob(os.path.join(img, '*.bmp')):
            Image.open(bmp).save(bmp[:-4] + '.png'); os.remove(bmp)
    except ImportError:
        pass
    sys.exit(code)
