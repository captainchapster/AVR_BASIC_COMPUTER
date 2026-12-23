"""Run the test scripts on the emulated chip and compare with the PC test rig.

    python emulator/check.py            all cases
    python emulator/check.py WORDS      only cases whose name contains WORDS
    python emulator/check.py -v WORDS   also print both screens for differences

tests/run.py compiles the interpreter for the PC. This runs the same scripts
through the real firmware on the emulated ATmega1284p and compares the final
screens, so it also covers what the PC build can't: the real 16 KB of RAM and
the chip's stack, the AVR compiler, interrupts and timing. Build first with
python emulator/build.py.
"""
import os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, 'tests'))
import cases, run

EMU = os.environ.get('AVREMU', os.path.join(HERE, 'build', 'avremu.exe'))   # AVREMU: use another build

# Cases whose screens are expected to differ, and why.
EXPECTED = {
    'the SD card is not emulated': ['SAVE LOAD', 'LOAD missing keeps prog', 'SAVE in program', 'error files'],
    'graphics cover the text (the PC rig draws no pixels)': ['sprite survives run', 'circle edge', 'plot', 'prog CIRCLES.BAS',
                                                             'prog CALC.BAS', 'prog GRAPH.BAS', 'prog ORBIT.BAS', 'prog SHEET.BAS'],
    'depends on timing or random numbers': ['prog INVADERS.BAS', 'prog LANDER.BAS', 'prog LANDER_S.BAS', 'prog MAZE.BAS',
                                            'prog ODE_TO_JOY.BAS', 'prog WORDPRO.BAS'],
    'the PC build has a different amount of memory': ['fill memory'],
    'the real chip runs out of stack first and says NESTED TOO DEEP': ['deep parens'],
}
WHY = {name: why for why, names in EXPECTED.items() for name in names}


def norm(s):
    s = re.sub(r'\d+ BYTES FREE', 'N BYTES FREE', s.replace('\r', ''))
    lines = [l.rstrip() for l in s.split('\n')]
    while lines and not lines[-1]:
        lines.pop()
    if lines:
        lines[-1] = lines[-1].rstrip('?_').rstrip()   # the cursor
    while lines and not lines[-1]:
        lines.pop()
    return lines


def compare(case):
    name, script, must, no, env = case
    if '@sd' in script or env or (not cases.FILEIO and cases.needs_sd(case)):
        return name, 'skip', [], []
    h = subprocess.run([run.EXE], input=script.encode(), capture_output=True, timeout=30,
                       env=dict(os.environ, SCREEN='1')).stdout.decode('latin1').replace('\r', '')
    h = h.split('<SCREEN>\n', 1)[-1].split('\n<T=', 1)[0]
    try:
        e = subprocess.run([EMU, '--headless'], input=script.encode(), capture_output=True,
                           timeout=180).stdout.decode('latin1')
    except subprocess.TimeoutExpired:
        e = '<emulator did not finish>'
    hn, en = norm(h), norm(e)
    # The demos draw over their text and depend on timing, so their screens can't
    # match the PC rig's: on the chip they only have to run without an error
    if name.startswith('demo '):
        bad = [n for n in no if n in e or (n == '<TIMEOUT>' and e == '<emulator did not finish>')]
        # the program's first line must be listed: on the chip's screen a long one wraps
        flat = ''.join(e.split())   # without spaces, as a wrap at a space loses the space
        bad += [m for m in must if ''.join(m.split()) not in flat]
        return name, 'different' if bad else 'same', hn, en
    return name, 'same' if hn == en else 'different', hn, en


def main():
    args = [a for a in sys.argv[1:] if a != '-v']
    verbose = '-v' in sys.argv
    if not os.path.exists(EMU):
        sys.exit('Build the emulator first: python emulator/build.py')
    run.build()
    todo = [c for c in cases.T if not args or args[0] in c[0]]
    with ThreadPoolExecutor(min(6, os.cpu_count() or 2)) as p:
        res = list(p.map(compare, todo))
    same = sum(r[1] == 'same' for r in res)
    expected = [r for r in res if r[1] == 'different' and r[0] in WHY]
    bad = [r for r in res if r[1] == 'different' and r[0] not in WHY]
    for name, _, h, e in bad:
        print(f'DIFFERENT {name}')
        for i in range(max(len(h), len(e))):
            a = h[i] if i < len(h) else ''
            b = e[i] if i < len(e) else ''
            if a != b or verbose:
                print(f'  PC rig:   {a}\n  emulator: {b}')
                if not verbose:
                    break
    print(f'{same} the same, {len(expected)} different as expected, {len(bad)} unexpected differences, '
          f'{sum(r[1] == "skip" for r in res)} skipped (SD card files or settings the emulator lacks)')
    if verbose:
        for name, _, h, e in expected:
            print(f'expected: {name} ({WHY[name]})')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
