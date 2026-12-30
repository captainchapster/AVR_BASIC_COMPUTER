"""Build the sound chip's firmware and run it on the emulated chip.

    python hardware/rev2/sound/firmware/run.py

It compiles sound_chip/ with arduino-cli, for an ATmega328P at 16 MHz (Arduino Uno's core,
which comes with the Arduino IDE; the chip runs on the main CPU's 16 MHz clock), into emulator/build/sound,
builds emulator/soundemu.exe and runs the firmware on it: four voices and a long tune sent
at the main computer's top speed. It prints how much of the chip's time the sound takes,
how soon it reads each byte, whether any was lost, and whether a stop silences it, and
writes what it played to emulator/build/sound_test.wav.
emulator/build.py builds the firmware too, into emulator/build/sound.elf, which the
emulator runs as the chip on its system bus (F4, or --sound); emulator/check.py tests it.
"""
import glob, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'emulator'))
import build   # emulator/build.py: finds arduino-cli

FQBN = 'arduino:avr:uno'
OUT = os.path.join(ROOT, 'emulator', 'build', 'sound')


def firmware():
    cli = build.find_arduino_cli()
    os.makedirs(OUT, exist_ok=True)
    r = subprocess.run([cli, 'compile', '--fqbn', FQBN, '--build-property', 'build.f_cpu=16000000L',
                        '--build-path', OUT, '--warnings', 'default', os.path.join(HERE, 'sound_chip')],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stdout[-4000:], r.stderr[-4000:]); sys.exit('the sound chip firmware did not compile')
    for line in r.stdout.splitlines():
        if line.startswith(('Sketch uses', 'Global variables')):
            print(' ', line.split('. ')[0])
    return glob.glob(os.path.join(OUT, '*.ino.elf'))[0]


HEADER = os.path.join(ROOT, 'sound_fw.h')


def crc16(data):
    """avr-libc's _crc16_update over data, from 0xFFFF: what the chip's command 0x07 gives."""
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def write_header(hexfile):
    """sound_fw.h, in the sketch: the firmware as bytes, for the main CPU to program the chip
    with (sound.ino). Written only when it changes."""
    img = bytearray()
    base = 0
    for line in open(hexfile):
        line = line.strip()
        if not line.startswith(':'):
            continue
        raw = bytes.fromhex(line[1:])
        n, addr, typ = raw[0], raw[1] << 8 | raw[2], raw[3]
        if typ == 2:
            base = (raw[4] << 8 | raw[5]) << 4
        elif typ == 0:
            a = base + addr
            if len(img) < a + n:
                img.extend(b'\xff' * (a + n - len(img)))
            img[a:a + n] = raw[4:4 + n]
    if len(img) % 2:
        img.append(0xFF)
    rows = [', '.join('0x%02X' % b for b in img[i:i + 16]) for i in range(0, len(img), 16)]
    text = ('// The sound chip\'s firmware (hardware/rev2/sound/firmware/sound_chip), for the main CPU to\n'
            '// program into the chip (sound.ino). Written by emulator/build.py: don\'t edit it.\n'
            '#define SND_FW_SIZE %d\n#define SND_FW_CRC 0x%04X\n'
            'static const uint8_t snd_fw[SND_FW_SIZE] PROGMEM = {\n  %s\n};\n'
            % (len(img), crc16(img), ',\n  '.join(rows)))
    old = open(HEADER, newline='').read() if os.path.exists(HEADER) else ''
    if old.replace('\r\n', '\n') != text:
        with open(HEADER, 'w', newline='\n') as f:
            f.write(text)
        print('  wrote sound_fw.h:', len(img), 'bytes, CRC %04X' % crc16(img))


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
