"""Join the sketch's .ino files into one C++ file, as the Arduino tools do.

The main AVR_BASIC_COMPUTER.ino comes first, then the other .ino files in
alphabetical order. A prototype of every function is put in front of the first
function, so any file can call a function from any other. A struct named in a
prototype must therefore be declared before that point, in the main file: a
mistake there fails here just as it does in the Arduino build.

    python join.py OUT.cpp
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MAIN = 'AVR_BASIC_COMPUTER.ino'

# A function definition starts at the left margin: a return type, a name, the
# parameters, then { on the same line or the next one
DEF = re.compile(r'^((?:static\s+|inline\s+)*[A-Za-z_][\w\s]*?[\s*]+)([A-Za-z_]\w*)\s*\(([^;{}()]*)\)\s*(\{.*)?$')
NOT_TYPES = {'if', 'while', 'for', 'switch', 'return', 'else', 'case', 'do', 'goto', 'sizeof'}


def files():
    others = sorted(f for f in os.listdir(ROOT) if f.endswith('.ino') and f != MAIN)
    return [MAIN] + others


def functions(lines):
    """(line index, prototype) for each function defined in lines."""
    out = []
    for i, line in enumerate(lines):
        m = DEF.match(line.rstrip())
        if not m or m.group(1).split()[0] in NOT_TYPES:
            continue
        if not m.group(4):
            nxt = next((l.strip() for l in lines[i + 1:] if l.strip()), '')
            if not nxt.startswith('{'):
                continue
        out.append((i, f'{m.group(1).rstrip()} {m.group(2)}({m.group(3).strip()});'))
    return out


def join():
    parts, protos, first = [], [], None
    for f in files():
        lines = open(os.path.join(ROOT, f), encoding='utf-8').read().split('\n')
        found = functions(lines)
        protos += [p for _, p in found]
        if f == MAIN and found:
            first = found[0][0]
            # Before any #if that the first function sits in
            while first > 0 and lines[first - 1].strip().startswith('#if'):
                first -= 1
        parts.append((f, lines))
    path = lambda f: os.path.join(ROOT, f).replace('\\', '/')
    f, lines = parts[0]
    out = [f'#line 1 "{path(f)}"'] + lines[:first]
    out += ['// Prototypes of every function, as the Arduino tools add them'] + protos
    out += [f'#line {first + 1} "{path(f)}"'] + lines[first:]
    for f, lines in parts[1:]:
        out += [f'#line 1 "{path(f)}"'] + lines
    return '\n'.join(out) + '\n'


if __name__ == '__main__':
    open(sys.argv[1], 'w', encoding='utf-8').write(join())
