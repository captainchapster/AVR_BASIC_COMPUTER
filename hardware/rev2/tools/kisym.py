"""Read KiCad symbol libraries: an S-expression parser, and symbols with
their parents ('extends') merged, plus where each pin's end is."""
import os, re

KICAD = r'C:\Program Files\KiCad\9.0\share\kicad'
SYMDIR = os.path.join(KICAD, 'symbols')


class Sym(str):
    """An unquoted atom (a keyword or a number), as opposed to a quoted string."""


def parse(text):
    tok = re.compile(r'\s*(?:(\()|(\))|"((?:[^"\\]|\\.)*)"|([^\s()"]+))')
    pos, stack, cur = 0, [], []
    while True:
        m = tok.match(text, pos)
        if not m or m.end() == pos:
            break
        pos = m.end()
        if m.group(1):
            stack.append(cur); cur = []
        elif m.group(2):
            done = cur; cur = stack.pop(); cur.append(done)
        elif m.group(3) is not None:
            cur.append(m.group(3).replace('\\"', '"').replace('\\\\', '\\'))
        else:
            cur.append(Sym(m.group(4)))
    return cur[0] if len(cur) == 1 else cur


def dump(e, ind=0):
    """Write an S-expression back as text."""
    if isinstance(e, list):
        if not e:
            return '()'
        simple = all(not isinstance(x, list) for x in e)
        if simple or ind > 30:
            return '(' + ' '.join(dump(x, ind) for x in e) + ')'
        head = [dump(x, ind) for x in e if not isinstance(x, list)]
        out = '(' + ' '.join(head)
        for x in e:
            if isinstance(x, list):
                out += '\n' + '\t' * (ind + 1) + dump(x, ind + 1)
        return out + '\n' + '\t' * ind + ')'
    if isinstance(e, Sym):
        return str(e)
    if isinstance(e, bool):
        return 'yes' if e else 'no'
    if isinstance(e, (int, float)):
        return fmt(e)
    return '"' + str(e).replace('\\', '\\\\').replace('"', '\\"') + '"'


def fmt(v):
    s = ('%.4f' % v).rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s


def find(e, key):
    return [x for x in e if isinstance(x, list) and x and x[0] == key]


def first(e, key):
    f = find(e, key)
    return f[0] if f else None


_libs = {}


def lib(name):
    if name not in _libs:
        with open(os.path.join(SYMDIR, name + '.kicad_sym'), encoding='utf-8') as f:
            _libs[name] = {s[1]: s for s in find(parse(f.read()), 'symbol')}
    return _libs[name]


def symbol(lib_id):
    """The symbol 'Lib:Name' as one self-contained S-expression named lib_id."""
    lname, name = lib_id.split(':')
    syms = lib(lname)
    s = syms[name]
    ext = first(s, 'extends')
    if ext:
        parent = symbol(lname + ':' + ext[1])
        props = {p[1]: p for p in find(s, 'property')}
        out = [Sym('symbol'), lib_id]
        for x in parent[2:]:
            if isinstance(x, list) and x[0] == 'property' and x[1] in props:
                out.append(props.pop(x[1]))
            elif isinstance(x, list) and x[0] == 'symbol':
                out.append([Sym('symbol'), x[1].replace(ext[1], name, 1)] + x[2:])
            else:
                out.append(x)
        for p in props.values():
            out.insert(len(out) - 1, p)
        # copy the child's own flags (pin_names etc.) over the parent's
        return out
    out = [Sym('symbol'), lib_id] + [x for x in s[2:]]
    return out


def pins(sym_expr, unit=1):
    """{number: (name, x, y, angle, type)} for the pins of unit (and the shared unit 0), library coordinates."""
    res = {}
    name = sym_expr[1].split(':')[-1]
    for u in find(sym_expr, 'symbol'):
        m = re.match(r'.*_(\d+)_(\d+)$', u[1])
        if not m or int(m.group(1)) not in (0, unit):
            continue
        for p in find(u, 'pin'):
            at = first(p, 'at'); nm = first(p, 'name'); nu = first(p, 'number')
            res[nu[1]] = (nm[1], float(at[1]), float(at[2]), float(at[3]) if len(at) > 3 else 0.0, str(p[1]))
    return res


if __name__ == '__main__':
    import sys
    for lid in sys.argv[1:]:
        s = symbol(lid)
        fp = [p[2] for p in find(s, 'property') if p[1] == 'Footprint']
        print('==', lid, 'fp:', fp)
        for n, (nm, x, y, a, t) in sorted(pins(s).items(), key=lambda kv: (len(kv[0]), kv[0])):
            print('  %3s %-14s %7.2f %7.2f %3d %s' % (n, nm, x, y, a, t))
