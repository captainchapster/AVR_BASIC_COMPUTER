"""Build the interpreter for the PC and run its tests. See README.md."""
import argparse, os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(HERE, 'build')
EXE = os.path.join(BUILD, 'basic.exe')
EXE_SD = os.path.join(BUILD, 'basic_sd.exe')   # with the SD card, if the sketch has it off


def build():
    os.makedirs(BUILD, exist_ok=True)
    env = dict(os.environ)
    msys = r'C:\msys64\mingw64\bin'
    if os.path.isdir(msys):
        env['PATH'] = msys + os.pathsep + env['PATH']
    gxx = shutil.which('g++', path=env['PATH'])
    if not gxx:
        sys.exit('g++ not found')
    host = os.path.join(HERE, 'host')
    # The sketch's .ino files joined into one, with prototypes, as the Arduino tools do it
    sys.path.insert(0, host)
    import join
    sketch = os.path.join(BUILD, 'sketch.cpp')
    with open(sketch, 'w', encoding='utf-8') as f:
        f.write('#include "Arduino.h"\n' + join.join())
    import cases
    for exe, extra in [(EXE, [])] + ([] if cases.FILEIO else [(EXE_SD, ['-DENABLE_FILEIO'])]):
        r = subprocess.run([gxx, '-O1', '-fpermissive', '-w', '-static', '-I', host, '-I', os.path.dirname(HERE), *extra, '-o', exe,
                            sketch, os.path.join(host, 'main.cpp')], env=env)
        if r.returncode:
            sys.exit('build failed')


def screen(script, env, exe=EXE):
    """Type the script and return what appeared after the first READY."""
    try:
        r = subprocess.run([exe], input=script.encode(), capture_output=True, timeout=5,
                           env=dict(os.environ, **(env or {})))
        o = r.stdout.decode('latin1') + (f'<RC {r.returncode}>' if r.returncode else '')
    except subprocess.TimeoutExpired:
        return '<TIMEOUT>'
    o = re.sub(r'(_ )+', '', o.replace('\r', ''))  # drop the blinking cursor
    return o[max(o.find('READY.'), 0):]


def check(case):
    import cases
    name, script, must, no, env = case
    o = screen(script, env, EXE_SD if not cases.FILEIO and cases.needs_sd(case) else EXE)
    return name, all(m in o for m in must) and not any(m in o for m in no), o


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('filter', nargs='?', default='', help='only tests whose name contains this')
    ap.add_argument('--fuzz', type=int, metavar='SECONDS', default=0)
    a = ap.parse_args()
    build()
    import cases
    todo = [c for c in cases.T if a.filter in c[0]]
    with ThreadPoolExecutor(min(6, os.cpu_count() or 2)) as p:
        res = list(p.map(check, todo))
    bad = [r for r in res if not r[1]]
    for name, _, o in bad:
        print(f'FAIL {name}: ...{o[-300:]!r}')
    print(f'{len(res) - len(bad)} of {len(res)} tests passed')
    fuzz_bad = 0
    if a.fuzz:
        ps = [subprocess.Popen([sys.executable, os.path.join(HERE, 'fuzz.py'), EXE, str(i), str(a.fuzz)])
              for i in (1, 2, 3)]
        fuzz_bad = sum(p.wait() != 0 for p in ps)
    sys.exit(1 if bad or fuzz_bad else 0)


if __name__ == '__main__':
    main()
