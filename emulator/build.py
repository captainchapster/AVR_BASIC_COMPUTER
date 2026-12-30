"""Build the emulator and the firmware it runs, then optionally start it.

    python emulator/build.py          build them all
    python emulator/build.py --run    build them all, then open the emulator

The firmware is compiled from AVR_BASIC_COMPUTER.ino with arduino-cli, exactly
as for the real board, so the emulator always runs the current sketch. So is the
colour video card's (hardware/rev2/cards/colour_video/firmware), into card.elf, and the
sound chip's (hardware/rev2/sound/firmware), into sound.elf.
"""
import argparse, glob, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BUILD = os.path.join(HERE, 'build')
EXE = os.path.join(BUILD, 'avremu.exe')

# The Arduino IDE's Tools menu settings for this board, so nothing has to be
# picked by hand. flash.py builds with the same ones, so the firmware it puts
# on the chip is the one the emulator tests.
BOARD_OPTIONS = ('clock=16MHz_external,variant=modelP,pinout=standard,BOD=2v7,eeprom=keep,'
                 'LTO=Os_flto,bootloader=no_bootloader,JTAG=disabled,baudrate=default')


def find_arduino_cli():
    found = shutil.which('arduino-cli')
    if found:
        return found
    ide = os.path.expandvars(r'%LOCALAPPDATA%\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe')
    if os.path.exists(ide):
        return ide
    sys.exit('arduino-cli not found: install the Arduino IDE 2 or arduino-cli')


def find_gxx():
    for d in (r'C:\msys64\mingw64\bin', r'C:\msys64\ucrt64\bin'):
        if os.path.exists(os.path.join(d, 'g++.exe')):
            return os.path.join(d, 'g++.exe'), d
    found = shutil.which('g++')
    if found:
        return found, os.path.dirname(found)
    sys.exit('g++ not found: install MSYS2 and its mingw-w64 g++ (see emulator/README.md)')


def build_firmware(out=os.path.join(BUILD, 'firmware')):
    """Compile the sketch into the folder out; returns the path of the .hex."""
    cli = find_arduino_cli()
    boards = subprocess.run([cli, 'board', 'listall', '1284'], capture_output=True, text=True).stdout
    fqbns = [w for line in boards.splitlines() for w in line.split() if w.endswith(':avr:1284')]
    fqbn = next((f for f in fqbns if 'MightyCore' in f), None)
    if not fqbn:
        sys.exit('The MightyCore board package is not installed (see the main README)')
    cmd = [cli, 'compile', '--fqbn', fqbn + ':' + BOARD_OPTIONS, '--build-path', out, '--warnings', 'none']
    home = os.path.expanduser('~')
    for docs in ('Documents', os.path.join('OneDrive', 'Documents')):
        libs = os.path.join(home, docs, 'Arduino', 'libraries')
        if os.path.isdir(libs):
            cmd += ['--libraries', libs]
    print('Compiling the firmware...')
    r = subprocess.run(cmd + [ROOT], capture_output=True, text=True)
    if r.returncode:
        print(r.stdout[-3000:], r.stderr[-3000:])
        sys.exit('The firmware did not compile')
    elf = glob.glob(os.path.join(out, '*.ino.elf'))[0]
    shutil.copyfile(elf, os.path.join(BUILD, 'firmware.elf'))
    for line in r.stdout.splitlines():
        if line.startswith('Sketch uses'):
            print(' ', line.split('.')[0])
    return elf[:-4] + '.hex'


CARD_FIRMWARE = os.path.join(ROOT, 'hardware', 'rev2', 'cards', 'colour_video', 'firmware')


def build_card():
    """The colour video card's firmware, for the card on the emulated system bus (F6)."""
    sys.path.insert(0, CARD_FIRMWARE)
    import run as card   # hardware/rev2/cards/colour_video/firmware/run.py
    print('Compiling the colour card firmware...')
    shutil.copyfile(card.firmware(), os.path.join(BUILD, 'card.elf'))


SOUND_FIRMWARE = os.path.join(ROOT, 'hardware', 'rev2', 'sound', 'firmware')


def build_sound():
    """The sound chip's firmware, for the emulated chip (F4), and sound_fw.h for the main firmware."""
    import importlib.util
    spec = importlib.util.spec_from_file_location('sound_run', os.path.join(SOUND_FIRMWARE, 'run.py'))
    snd = importlib.util.module_from_spec(spec); spec.loader.exec_module(snd)
    print('Compiling the sound chip firmware...')
    elf = snd.firmware()
    shutil.copyfile(elf, os.path.join(BUILD, 'sound.elf'))
    snd.write_header(elf[:-4] + '.hex')   # sound_fw.h: the main firmware carries it


def build_emulator():
    gxx, bindir = find_gxx()
    sources = [os.path.join(HERE, f) for f in ('main.cpp', 'machine.h', 'avr.h', 'colourcard.h', 'soundcard.h')]
    if os.path.exists(EXE) and os.path.getmtime(EXE) > max(map(os.path.getmtime, sources)):
        return
    print('Compiling the emulator...')
    env = dict(os.environ, PATH=bindir + os.pathsep + os.environ['PATH'])
    r = subprocess.run([gxx, '-O2', '-std=c++20', '-static', '-mwindows', '-o', EXE,
                        os.path.join(HERE, 'main.cpp'), '-lwinmm', '-lgdi32', '-lshell32'], env=env)
    if r.returncode:
        sys.exit('The emulator did not compile')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--run', action='store_true', help='start the emulator after building')
    a = ap.parse_args()
    os.makedirs(BUILD, exist_ok=True)
    build_sound()            # first: the main firmware includes sound_fw.h
    build_firmware()
    build_card()
    build_emulator()
    print('Built', EXE)
    if a.run:
        subprocess.Popen([EXE])


if __name__ == '__main__':
    main()
