"""Build the sound card's firmware and run it on the emulated card.

    python hardware/rev2/cards/sound/firmware/run.py

It compiles sound_card/ with arduino-cli, for an ATmega328P at 20 MHz (Arduino Uno's core,
which comes with the Arduino IDE, with its clock set to 20 MHz), into emulator/build/sound,
builds emulator/soundemu.exe and runs the firmware on it: four voices and a long tune sent
at the main computer's top speed. It prints how much of the card's time the sound takes,
how soon it reads each byte, whether any was lost, and whether a stop silences it, and
writes what it played to emulator/build/sound_test.wav.
emulator/build.py builds the firmware too, into emulator/build/sound.elf, which the
emulator runs as the card on its system bus (F4, or --sound); emulator/check.py tests it.
"""
import glob, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..', '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'emulator'))
import build   # emulator/build.py: finds arduino-cli

FQBN = 'arduino:avr:uno'
OUT = os.path.join(ROOT, 'emulator', 'build', 'sound')


def firmware():
    cli = build.find_arduino_cli()
    os.makedirs(OUT, exist_ok=True)
    r = subprocess.run([cli, 'compile', '--fqbn', FQBN, '--build-property', 'build.f_cpu=20000000L',
                        '--build-path', OUT, '--warnings', 'default', os.path.join(HERE, 'sound_card')],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stdout[-4000:], r.stderr[-4000:]); sys.exit('the sound card firmware did not compile')
    for line in r.stdout.splitlines():
        if line.startswith(('Sketch uses', 'Global variables')):
            print(' ', line.split('. ')[0])
    return glob.glob(os.path.join(OUT, '*.ino.elf'))[0]


EXE = os.path.join(ROOT, 'emulator', 'build', 'soundemu.exe')


def emulator():
    gxx, bindir = build.find_gxx()
    src = [os.path.join(ROOT, 'emulator', f) for f in ('soundemu.cpp', 'soundcard.h', 'avr.h')]
    if os.path.exists(EXE) and os.path.getmtime(EXE) > max(map(os.path.getmtime, src)):
        return
    env = dict(os.environ, PATH=bindir + os.pathsep + os.environ['PATH'])
    if subprocess.run([gxx, '-O2', '-std=c++20', '-static', '-o', EXE, src[0]], env=env).returncode:
        sys.exit('soundemu did not compile')


if __name__ == '__main__':
    elf = firmware()
    emulator()
    sys.exit(subprocess.run([EXE, elf, os.path.join(ROOT, 'emulator', 'build', 'sound_test.wav')]).returncode)
