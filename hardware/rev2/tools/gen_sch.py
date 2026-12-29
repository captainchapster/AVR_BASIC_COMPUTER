"""Write the rev 2 schematic (KiCad 9) from design.py.

Every pin gets a short wire ending in a net label, or a power symbol for +5V
and GND; pins with no net get a no-connect flag. Parts are grouped in boxed,
titled blocks. Run: python gen_sch.py OUT_DIR
"""
import math, os, sys, uuid
import kisym
from kisym import Sym, dump, find, first, fmt
import design_path  # noqa: F401  (DESIGN=folder picks another design.py)
import design

PROJECT = getattr(design, 'PROJECT', 'AVR_BASIC_COMPUTER_REV2')
NS = uuid.UUID(getattr(design, 'UUID_NS', '5a1c0de0-0000-4000-8000-000000002026'))
OUT = os.path.join(os.path.dirname(os.path.abspath(design.__file__)), '..')
STUB = 2.54


def uid(*key):
    return str(uuid.uuid5(NS, '/'.join(map(str, key))))


ROOT = uid('root-sheet')


def rot(x, y, deg):
    """Rotate a sheet vector (y down) by deg counter-clockwise as seen on screen."""
    a = math.radians(deg)
    c, s = round(math.cos(a)), round(math.sin(a))
    return x * c + y * s, -x * s + y * c


def pin_point(part_at, px, py, pangle):
    """Sheet position of a pin's end and the direction (deg, CCW, 0 = right) pointing away from the part."""
    x0, y0, r = part_at
    dx, dy = rot(px, -py, r)
    out = (pangle + 180 + r) % 360
    return round(x0 + dx, 4), round(y0 + dy, 4), out


def snap(v, g=2.54):
    return round(round(v / g) * g, 4)


def step(x, y, d, n):
    return {0: (x + n, y), 90: (x, y - n), 180: (x - n, y), 270: (x, y + n)}[d]


def effects(size=1.27, hide=False, justify=None, bold=False):
    e = [Sym('effects'), [Sym('font'), [Sym('size'), size, size]] + ([[Sym('bold'), Sym('yes')]] if bold else [])]
    if justify:
        e.append([Sym('justify')] + [Sym(j) for j in justify.split()])
    if hide:
        e.append([Sym('hide'), Sym('yes')])
    return e


def prop(name, value, x, y, ang=0, hide=False, justify=None):
    return [Sym('property'), name, value, [Sym('at'), x, y, ang], effects(hide=hide, justify=justify)]


def wire(x1, y1, x2, y2):
    return [Sym('wire'), [Sym('pts'), [Sym('xy'), x1, y1], [Sym('xy'), x2, y2]],
            [Sym('stroke'), [Sym('width'), 0], [Sym('type'), Sym('default')]], [Sym('uuid'), uid('w', x1, y1, x2, y2)]]


def label(net, x, y, d):
    just = {0: 'left bottom', 90: 'left bottom', 180: 'right bottom', 270: 'right bottom'}[d]
    return [Sym('label'), net, [Sym('at'), x, y, d], [Sym('fields_autoplaced'), Sym('yes')],
            effects(justify=just), [Sym('uuid'), uid('l', net, x, y)]]


CHAR_W = 1.05          # width of a 1.27 mm character, roughly, for the overlap check
PASSIVES = ('Device:R', 'Device:C', 'Device:C_Polarized')


def text_box(s, cx, cy, vertical=False):
    """Box (x1, y1, x2, y2) of centred text."""
    w, h = len(s) * CHAR_W / 2 + 0.2, 0.8
    return (cx - h, cy - w, cx + h, cy + w) if vertical else (cx - w, cy - h, cx + w, cy + h)


def field_spots(lib_id, ref, value, x, y, r, props):
    """Centre of the Reference and Value text, so that both read horizontally and clear the part."""
    if lib_id in PASSIVES and r in (90, 270):
        return {'Reference': (x, y - 2.8), 'Value': (x, y + 2.8)}
    if lib_id == 'Device:R_Potentiometer':
        return {'Reference': (x - 3.0 - len(ref) * CHAR_W / 2, y - 1.2), 'Value': (x - 3.0 - len(value) * CHAR_W / 2, y + 1.2)}
    if lib_id in ('Device:Crystal',) and r in (90, 270):
        return {'Reference': (x - 3.8 - len(ref) * CHAR_W / 2, y), 'Value': (x + 3.8 + len(value) * CHAR_W / 2, y)}
    spots = {}
    for name in ('Reference', 'Value'):
        p = props.get(name)
        if p and first(p, 'at'):
            at = first(p, 'at'); dx, dy = rot(float(at[1]), -float(at[2]), r)
            eff = [e for e in p if isinstance(e, list) and e[0] == 'effects']
            j = first(eff[0], 'justify') if eff else None
            spots[name] = (round(x + dx, 3), round(y + dy, 3), ' '.join(str(v) for v in j[1:]) if (j and r == 0) else None)
    return spots


def global_label(net, x, y, d):
    just = 'left' if d in (0, 90) else 'right'
    return [Sym('global_label'), net, [Sym('shape'), Sym('passive')], [Sym('at'), x, y, d], [Sym('fields_autoplaced'), Sym('yes')],
            effects(justify=just), [Sym('uuid'), uid('g', net, x, y)],
            [Sym('property'), 'Intersheetrefs', '${INTERSHEET_REFS}', [Sym('at'), x, y, 0], effects(justify=just, hide=True)]]


def instance(lib_id, ref, value, fp, at, pins, key, in_bom=True, extra_props=(), spots=None):
    x, y, r = at
    sym = kisym.symbol(lib_id)
    props = {p[1]: p for p in find(sym, 'property')}
    spots = spots or field_spots(lib_id, ref, value, x, y, r, props)
    out = [Sym('symbol'), [Sym('lib_id'), lib_id], [Sym('at'), x, y, r], [Sym('unit'), 1],
           [Sym('exclude_from_sim'), Sym('no')], [Sym('in_bom'), Sym('yes' if in_bom else 'no')],
           [Sym('on_board'), Sym('yes')], [Sym('dnp'), Sym('no')], [Sym('uuid'), uid('sym', key)]]
    for name, val in [('Reference', ref), ('Value', value), ('Footprint', fp), ('Datasheet', props.get('Datasheet', [0, 0, ''])[2]),
                      ('Description', props.get('Description', [0, 0, ''])[2])] + list(extra_props):
        shown = name == 'Value' if ref.startswith('#') else name in ('Reference', 'Value')
        sx, sy, just = (list(spots[name]) + [None])[:3] if name in spots else (x, y, None)
        # a field's angle turns with the part: the part's own angle (90, 270) makes it read horizontally, 0 does for 180
        out.append(prop(name, val, round(sx, 3), round(sy, 3), r if r in (90, 270) else 0, not shown, just))
    for n in pins:
        out.append([Sym('pin'), n, [Sym('uuid'), uid('pin', key, n)]])
    out.append([Sym('instances'), [Sym('project'), PROJECT,
                [Sym('path'), '/' + ROOT, [Sym('reference'), ref], [Sym('unit'), 1]]]])
    return out


def main(outdir):
    items, used, power_n = [], {}, [0]
    ends = {}        # point -> net, to catch two different nets meeting by accident
    boxes = []       # (box, owner, what) for the overlap report
    rails = {}       # (part, net, direction) -> [stub ends that carry a power symbol]

    def claim(pt, net, what):
        old = ends.get(pt)
        if old is not None and old != net:
            sys.exit('%s: %s meets %s at %s' % (what, net, old, pt))
        ends[pt] = net

    def power_symbol(net, x, y, d, owner):
        lib_id = design.POWER_NETS[net]
        used[lib_id] = kisym.symbol(lib_id)
        body = 90 if net != 'GND' else 270           # where the symbol's graphic sits from its pin
        r = (d - body) % 360
        power_n[0] += 1
        ref = '#PWR%03d' % power_n[0]
        reach = 3.4 + (len(net) * CHAR_W / 2 if d in (0, 180) else 0)
        cx, cy = step(x, y, d, reach)
        items.append(instance(lib_id, ref, net, '', (x, y, r), ['1'], ref, in_bom=False, spots={'Value': (cx, cy)}))
        boxes.append((text_box(net, cx, cy), owner, net + ' symbol'))

    def add_label(net, x, y, d, owner, glob=False):
        items.append(global_label(net, x, y, d) if glob else label(net, x, y, d))
        L = len(net) * CHAR_W + 0.6 + (2.5 if glob else 0)
        if d in (0, 180):
            x2 = x + L if d == 0 else x - L
            boxes.append(((min(x, x2), y - 1.6, max(x, x2), y + 0.2), owner, 'label ' + net))
        else:
            y2 = y - L if d == 90 else y + L
            boxes.append(((x - 1.6, min(y, y2), x + 0.2, max(y, y2)), owner, 'label ' + net))

    for p in design.PARTS:
        p.sch = (snap(p.sch[0]), snap(p.sch[1]), p.sch[2])
        sym = kisym.symbol(p.lib)
        used[p.lib] = sym
        pins = kisym.pins(sym)
        props = {q[1]: q for q in find(sym, 'property')}
        items.append(instance(p.lib, p.ref, p.value, p.fp, p.sch, list(pins), p.ref, in_bom=not p.ref.startswith('H'),
                              extra_props=[('Notes', p.desc)] if p.desc else ()))
        for name, spot in field_spots(p.lib, p.ref, p.value, p.sch[0], p.sch[1], p.sch[2], props).items():
            s = p.ref if name == 'Reference' else p.value
            cx, cy = spot[0], spot[1]; just = spot[2] if len(spot) > 2 else None
            if just and 'left' in just: cx += len(s) * CHAR_W / 2
            if just and 'right' in just: cx -= len(s) * CHAR_W / 2
            boxes.append((text_box(s, cx, cy), p.ref, name))
        pts = [pin_point(p.sch, px, py, pa)[:2] for (_, px, py, pa, _) in pins.values()]
        if pts:
            xs = [q[0] for q in pts]; ys = [q[1] for q in pts]
            boxes.append(((min(xs) + 0.3, min(ys) + 0.3, max(xs) - 0.3, max(ys) - 0.3), p.ref, 'body'))
        done = {}
        for num, (name, px, py, pa, ptype) in sorted(pins.items(), key=lambda kv: (len(kv[0]), kv[0])):
            x, y, d = pin_point(p.sch, px, py, pa)
            net = p.pins.get(num)
            if (x, y) in done:                        # stacked pins (several GND on one spot)
                if done[(x, y)] != net:
                    sys.exit('%s pin %s: stacked pins on different nets' % (p.ref, num))
                continue
            done[(x, y)] = net
            if net is None:
                if ptype != 'no_connect':
                    items.append([Sym('no_connect'), [Sym('at'), x, y], [Sym('uuid'), uid('nc', p.ref, num)]])
                claim((x, y), '~nc~' + p.ref + num, p.ref)
                continue
            power = net in design.POWER_NETS and p.ref not in design.GLOBAL_POWER
            n = STUB * 2 if (d in (90, 270) and not power) else STUB   # labels on top/bottom pins clear the power symbols beside them
            n = design.STUBS.get((p.ref, num), n)
            ex, ey = (round(v, 4) for v in step(x, y, d, n))
            claim((x, y), net, p.ref + '.' + num); claim((ex, ey), net, p.ref + '.' + num)
            items.append(wire(x, y, ex, ey))
            if power:
                # a neighbouring pin of the same part on the same rail, facing the same way: join it, one symbol for both
                near = [q for q in rails.get((p.ref, net, d), []) if abs(q[0] - ex) + abs(q[1] - ey) <= STUB + 0.01]
                if near:
                    items.append(wire(ex, ey, near[0][0], near[0][1]))
                else:
                    power_symbol(net, ex, ey, d, p.ref)
                rails.setdefault((p.ref, net, d), []).append((ex, ey))
            elif net in design.POWER_NETS:
                add_label(net, ex, ey, d, p.ref, glob=True)
            else:
                add_label(net, ex, ey, d, p.ref)

    # PWR_FLAGs: the rails are driven by the regulator and the jack, which ERC can't see through passives
    # (+5V needs none: the regulator's output pin drives it)
    flags = [(net, snap(x), snap(y)) for net, x, y in getattr(design, 'PWR_FLAGS', [('GND', 110, 22), ('VIN', 120, 22), ('VBAT', 130, 22)])]
    used['power:PWR_FLAG'] = kisym.symbol('power:PWR_FLAG')
    for i, (net, x, y) in enumerate(flags):
        ref = '#FLG%02d' % (i + 1)
        items.append(instance('power:PWR_FLAG', ref, 'PWR_FLAG', '', (x, y, 0), ['1'], ref, in_bom=False))
        items.append(wire(x, y, x, y + STUB))
        if net in design.POWER_NETS:
            power_symbol(net, x, y + STUB, 270, ref)
        else:
            add_label(net, x, y + STUB, 270, ref)

    # overlap report: text that runs into another part's text, labels or body
    def hit(a, b):
        return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]
    clashes = 0
    for i, (a, oa, wa) in enumerate(boxes):
        for (b, ob, wb) in boxes[i + 1:]:
            if oa != ob and hit(a, b) and not (wa == 'body' and wb == 'body'):
                clashes += 1
                print('  overlap: %s %s / %s %s near (%.0f, %.0f)' % (oa, wa, ob, wb, a[0], a[1]))
    for (x1, y1, x2, y2, title, note) in design.BLOCKS:
        tb = (x1 + 1, y1 + 2, x1 + 2 + max(len(title) * 2.1, len(note) * 1.25), y1 + 10)
        for (b, ob, wb) in boxes:
            if hit(tb, b):
                clashes += 1; print('  overlap: block title %s / %s %s' % (title, ob, wb))
    print('overlaps:', clashes)

    for (x1, y1, x2, y2, title, note) in design.BLOCKS:
        items.append([Sym('rectangle'), [Sym('start'), x1, y1], [Sym('end'), x2, y2],
                      [Sym('stroke'), [Sym('width'), 0.25], [Sym('type'), Sym('dash')]], [Sym('fill'), [Sym('type'), Sym('none')]],
                      [Sym('uuid'), uid('box', title)]])
        items.append([Sym('text'), title, [Sym('exclude_from_sim'), Sym('no')], [Sym('at'), x1 + 2, y1 + 4.5, 0],
                      [Sym('effects'), [Sym('font'), [Sym('size'), 2.5, 2.5], [Sym('thickness'), 0.5], [Sym('bold'), Sym('yes')]],
                       [Sym('justify'), Sym('left')]], [Sym('uuid'), uid('title', title)]])
        items.append([Sym('text'), note, [Sym('exclude_from_sim'), Sym('no')], [Sym('at'), x1 + 2, y1 + 8.5, 0],
                      [Sym('effects'), [Sym('font'), [Sym('size'), 1.5, 1.5], [Sym('italic'), Sym('yes')]], [Sym('justify'), Sym('left')]],
                      [Sym('uuid'), uid('note', title)]])

    sch = [Sym('kicad_sch'), [Sym('version'), 20250114], [Sym('generator'), 'eeschema'], [Sym('generator_version'), '9.0'],
           [Sym('uuid'), ROOT], [Sym('paper'), getattr(design, 'PAPER', 'A3')],
           [Sym('title_block'), [Sym('title'), design.TITLE + ' - Rev ' + design.REV], [Sym('date'), design.DATE],
            [Sym('rev'), design.REV], [Sym('company'), 'All through-hole, all AVR'],
            *[[Sym('comment'), i + 1, c] for i, c in enumerate(getattr(design, 'COMMENTS', [
                'Runs the current firmware unchanged: every rev 1 pin is where it was',
                'New: LM386 speaker amp, DS1307 clock, joystick, FTDI serial, system bus']) +
                ['Generated by hardware/rev2/tools/gen_sch.py from design.py'])]],
           [Sym('lib_symbols')] + list(used.values())] + items + [
           [Sym('sheet_instances'), [Sym('path'), '/', [Sym('page'), '1']]], [Sym('embedded_fonts'), Sym('no')]]
    path = os.path.join(outdir, PROJECT + '.kicad_sch')
    with open(path, 'w', encoding='utf-8') as f:
        f.write(dump(sch) + '\n')
    print('wrote', path, len(design.PARTS), 'parts')


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else OUT)
