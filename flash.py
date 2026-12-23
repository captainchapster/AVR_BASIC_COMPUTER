"""Build the firmware and flash it onto the board through a USBasp.

    python flash.py              build, check the chip and flash it
    python flash.py --verify     also read it back to check it (about twice as long)
    python flash.py --no-build   flash the last build again
    python flash.py --check      only read the chip and its fuses
    python flash.py --fuses      set the chip's fuses (a new chip needs this once)
    python flash.py --slow       talk to the chip slowly (a new chip runs at 1 MHz)

Plug the USBasp into the board's 10-pin ISP header and power the board.
Nothing needs choosing in the Arduino IDE: the board settings are fixed in
emulator/build.py (BOARD_OPTIONS), the same ones the emulator and tests use.

Your saved programs and SETTINGS live in the chip's EEPROM. Flashing erases the
chip, and the EEPROM survives only if the chip's EESAVE fuse is set, so the
script checks it first and asks before going on without it.
"""
import argparse, glob, os, subprocess, sys

ROOT = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True   # no __pycache__ folder in emulator/
sys.path.insert(0, os.path.join(ROOT, 'emulator'))
import build

MCU = 'atmega1284p'
HEX = os.path.join(build.BUILD, 'firmware', 'AVR_BASIC_COMPUTER.ino.hex')

# The fuses the board needs: an external 16 MHz crystal, JTAG off (its pins are
# in use), the EEPROM kept when the chip is erased, brown-out reset at 2.7 V.
FUSES = {'lfuse': 0xF7, 'hfuse': 0xD7, 'efuse': 0xFD}
EESAVE = 0x08   # in hfuse: 0 = EEPROM kept


def find_avrdude():
    """The avrdude that comes with the Arduino IDE, and its config file."""
    base = os.path.expandvars(r'%LOCALAPPDATA%\Arduino15\packages')
    found = sorted(glob.glob(os.path.join(base, '*', 'tools', 'avrdude', '*', 'bin', 'avrdude.exe')))
    if not found:
        sys.exit('avrdude not found: install the Arduino IDE 2 and the MightyCore board package')
    exe = found[-1]
    conf = os.path.join(os.path.dirname(os.path.dirname(exe)), 'etc', 'avrdude.conf')
    return exe, conf


def avrdude(args, slow, quiet=True):
    exe, conf = find_avrdude()
    cmd = [exe, '-C' + conf, '-p', MCU, '-c', 'usbasp'] + (['-B', '32'] if slow else []) + args
    if quiet:
        cmd[1:1] = ['-q', '-q']
    r = subprocess.run(cmd, capture_output=True, text=True)
    return r.returncode, r.stdout, r.stderr


def avrdude_live(args, slow):
    """Run avrdude, showing its progress bars as they fill; returns (code, its output)."""
    exe, conf = find_avrdude()
    cmd = [exe, '-C' + conf, '-p', MCU, '-c', 'usbasp'] + (['-B', '32'] if slow else []) + args
    p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    labels = {'Writing |': '  Writing  |', 'Reading |': '  Checking |'}   # avrdude verifies by reading
    everything, line, shown = bytearray(), '', False
    while True:
        b = p.stderr.read(1)
        if not b:
            break
        everything += b
        c = b.decode('latin-1')
        if c in '\r\n':
            if shown:
                print(flush=True)
            line, shown = '', False
            continue
        line += c
        if shown:
            print(c, end='', flush=True)
        elif line in labels:
            print(labels[line], end='', flush=True)
            shown = True
    return p.wait(), everything.decode('latin-1')


def explain(err):
    """Turn avrdude's complaint into what to do about it."""
    e = err.lower()
    if 'cannot find usb device' in e or 'could not find usb device' in e:
        return 'The USBasp is not plugged in, or Windows has no driver for it (install one with Zadig: libusbK or WinUSB).'
    if 'target doesn' in e or 'initialization failed' in e or 'program enable' in e:
        return ('The USBasp can\'t talk to the chip. Check the board has power and the ISP cable is the right way round. '
                'A new chip runs at 1 MHz: try again with --slow.')
    if 'signature' in e:
        return 'The chip did not identify itself as an ATmega1284P. Check the cable, or try --slow.'
    if 'verif' in e:
        return 'What was read back did not match. Try again, or with --slow.'
    return ''


def fail(what, err):
    print(err.strip()[-1500:])
    hint = explain(err)
    sys.exit(f'\n{what}.' + (f'\n{hint}' if hint else ''))


def read_fuses(slow):
    args = []
    for f in FUSES:
        args += ['-U', f'{f}:r:-:h']
    rc, out, err = avrdude(args, slow)
    if rc:
        fail('Could not read the chip', err)
    values = [int(v, 16) for v in out.split() if v.lower().startswith('0x')]
    if len(values) != len(FUSES):
        fail('Could not read the fuses', out + err)
    return dict(zip(FUSES, values))


def show_fuses(fuses):
    print('  Fuses:', '  '.join(f'{k} {v:#04x}' + ('' if v == FUSES[k] else f' (board wants {FUSES[k]:#04x})')
                               for k, v in fuses.items()))
    print('  EEPROM (saved programs, SETTINGS):', 'kept when flashing' if not fuses['hfuse'] & EESAVE else 'ERASED when flashing')


def ask(question):
    try:
        return input(question + ' [y/N] ').strip().lower() in ('y', 'yes')
    except EOFError:
        return False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--no-build', action='store_true', help='flash the last build without compiling')
    ap.add_argument('--verify', action='store_true', help='read the flash back to check it (about twice as long)')
    ap.add_argument('--check', action='store_true', help='only read the chip and its fuses')
    ap.add_argument('--fuses', action='store_true', help='set the fuses the board needs')
    ap.add_argument('--slow', action='store_true', help='use a slow programming clock (for a chip at 1 MHz)')
    ap.add_argument('--yes', action='store_true', help="don't ask before erasing the EEPROM or writing fuses")
    a = ap.parse_args()

    if a.check or a.fuses:
        hexfile = None
    elif a.no_build:
        hexfile = HEX
        if not os.path.exists(hexfile):
            sys.exit('There is no build yet: run without --no-build')
    else:
        os.makedirs(build.BUILD, exist_ok=True)
        hexfile = build.build_firmware()

    print('Reading the chip...')
    fuses = read_fuses(a.slow)
    show_fuses(fuses)

    if a.fuses:
        if fuses == FUSES:
            print('The fuses are already right.')
            return
        print('\nWrites', ', '.join(f'{k} {v:#04x}' for k, v in FUSES.items()),
              '- an external 16 MHz crystal must be fitted, or the chip will stop responding until one is.')
        if not (a.yes or ask('Write the fuses?')):
            sys.exit('Nothing written.')
        rc, out, err = avrdude([arg for k, v in FUSES.items() for arg in ('-U', f'{k}:w:{v:#04x}:m')], a.slow)
        if rc:
            fail('Writing the fuses failed', err)
        print('Fuses written: the chip now runs from the crystal. Flash the firmware with: python flash.py')
        return
    if a.check:
        return

    if fuses['hfuse'] & EESAVE:
        print('\nFlashing will erase the EEPROM: your saved programs and SETTINGS.'
              '\nRun "python flash.py --fuses" first to keep them from now on.')
        if not (a.yes or ask('Flash anyway and erase them?')):
            sys.exit('Nothing written.')

    size = sum(int(l[1:3], 16) for l in open(hexfile) if l[7:9] == '00')
    print(f'Flashing {os.path.relpath(hexfile, ROOT)} ({size // 1024} KB)...')
    rc, err = avrdude_live(['-U', f'flash:w:{hexfile}:i'] + ([] if a.verify else ['-V']), a.slow)
    if rc:
        fail('Flashing failed', err)
    print('Done: flashed' + (' and verified' if a.verify else '') + '. The board restarts by itself.')


if __name__ == '__main__':
    main()
