"""Write the project's own footprints, for the parts KiCad's library lacks.

The RCA jack and the Mini-DIN-6 (PS/2) socket are copied from the rev 1 board
(resources/COMPUTER_PCB.svg), whose footprints fit the parts actually used:
an XD-RCA-103R jack and a right-angle MINI-DIN-6 PS/2 socket. Rev 1 has
them opening through its bottom edge; here the opening faces -y, so a
footprint at rotation 0 opens through the top (back) edge of the board.
The pins are numbered from rev 1's copper: its PS/2 pin that goes to the
CPU's PB0 is the clock (pin 5), PD0 the data (pin 1).
Each carries its 3D model, made by gen_3d.py in ../3d.
"""
import os
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'AVR_BASIC_COMPUTER.pretty')


def pad(num, x, y, drill, size, shape='circle'):
    return ('\t(pad "%s" thru_hole %s (at %g %g) (size %g %g) (drill %g) (layers "*.Cu" "*.Mask")\n'
            '\t\t(uuid "%s"))\n' % (num, shape, x, y, size, size, drill, uid(num, x, y)))


def slot(num, x, y, w, h, dw, dh):
    """An oval pad w x h with an oval drill dw x dh (a slot)."""
    return ('\t(pad "%s" thru_hole oval (at %g %g) (size %g %g) (drill oval %g %g) (layers "*.Cu" "*.Mask")\n'
            '\t\t(uuid "%s"))\n' % (num, x, y, w, h, dw, dh, uid(num, x, y)))


def lines(layer, pts, w):
    return ''.join(line(layer, a[0], a[1], b[0], b[1], w) for a, b in zip(pts, pts[1:]))


def model(name):
    return ('\t(model "${KIPRJMOD}/3d/%s.step"\n\t\t(offset (xyz 0 0 0))\n\t\t(scale (xyz 1 1 1))\n'
            '\t\t(rotate (xyz 0 0 0))\n\t)\n' % name)


def line(layer, x1, y1, x2, y2, w):
    return ('\t(fp_line (start %g %g) (end %g %g) (stroke (width %g) (type solid)) (layer "%s") (uuid "%s"))\n'
            % (x1, y1, x2, y2, w, layer, uid(layer, x1, y1, x2, y2)))


def box(layer, x1, y1, x2, y2, w):
    return (line(layer, x1, y1, x2, y1, w) + line(layer, x2, y1, x2, y2, w) +
            line(layer, x2, y2, x1, y2, w) + line(layer, x1, y2, x1, y1, w))


import uuid
NS = uuid.UUID('5a1c0de0-0000-4000-8000-0000000f0072')
def uid(*k): return str(uuid.uuid5(NS, NAME + '/'.join(map(str, k))))


def text(kind, value, x, y, layer, hide=False, size=1.0):
    return ('\t(property "%s" "%s" (at %g %g 0) (layer "%s")%s (uuid "%s")\n\t\t(effects (font (size %g %g) (thickness 0.15))))\n'
            % (kind, value, x, y, layer, ' (hide yes)' if hide else '', uid(kind), size, size))


MODELS = {'RCA_Jack_RightAngle', 'MiniDIN-6_Female_RightAngle'}


def write(name, descr, body, ref_y, val_y):
    global NAME
    s = ('(footprint "%s"\n\t(version 20241229)\n\t(generator "gen_fp.py")\n\t(layer "F.Cu")\n'
         '\t(descr "%s")\n\t(tags "connector THT")\n' % (name, descr))
    s += text('Reference', 'REF**', 0, ref_y, 'F.SilkS')
    s += text('Value', name, 0, val_y, 'F.Fab')
    s += '\t(attr through_hole)\n' + body + '\t(embedded_fonts no)\n' + (model(name) if name in MODELS else '') + ')\n'
    with open(os.path.join(OUT, name + '.kicad_mod'), 'w', encoding='utf-8') as f:
        f.write(s)
    print('wrote', name)


NAME = 'RCA_Jack_RightAngle'
# XD-RCA-103R, as on rev 1. The origin is the centre pin; the front of the barrel is 13.9 mm ahead
# of it. Ground: three slots, two beside the pin and one ahead of it. Rev 1's drawing gives the
# slots' pads (1.6 x 3.6 mm) but not their drills: 1.0 x 3.0 mm here
b = pad(1, 0, 0, 1.5, 2.0)
b += slot(2, -5.25, 0, 1.6, 3.6, 1.0, 3.0) + slot(2, 5.25, 0, 1.6, 3.6, 1.0, 3.0) + slot(2, 0, -5.2, 3.6, 1.6, 3.0, 1.0)
fab = [(-5.5, 1.97), (5.5, 1.97), (5.5, -5.2), (4.15, -5.2), (4.15, -13.9), (-4.15, -13.9), (-4.15, -5.2),
       (-5.5, -5.2), (-5.5, 1.97)]
b += lines('F.Fab', fab, 0.1)
# the silkscreen: the body's outline, with gaps where it would cross the pads
b += lines('F.SilkS', [(-5.6, 2.07), (5.6, 2.07), (5.6, 2.0)], 0.12) + lines('F.SilkS', [(-5.6, 2.07), (-5.6, 2.0)], 0.12)
b += lines('F.SilkS', [(5.6, -2.1), (5.6, -5.3), (2.15, -5.3)], 0.12) + lines('F.SilkS', [(-5.6, -2.1), (-5.6, -5.3), (-2.15, -5.3)], 0.12)
b += lines('F.SilkS', [(4.25, -6.25), (4.25, -14.0), (-4.25, -14.0), (-4.25, -6.25)], 0.12)
b += lines('F.CrtYd', [(-6.3, 2.5), (6.3, 2.5), (6.3, -5.7), (4.65, -5.7), (4.65, -14.4), (-4.65, -14.4),
                       (-4.65, -5.7), (-6.3, -5.7), (-6.3, 2.5)], 0.05)
write(NAME, 'Right-angle RCA (phono) jack XD-RCA-103R, as on rev 1', b, 3.5, 4.8)

NAME = 'MiniDIN-6_Female_RightAngle'
# Rev 1's right-angle MINI-DIN-6 PS/2 socket. The origin is the middle of the front row of four
# pins; the socket's face is 8.51 mm ahead of it. Seen from the front of the socket the pins are
# 6 5 / 4 3 / 2 1; on the board 1-4 are a row, 5 and 6 a row behind.
pins = {'1': (-1.3, 0), '2': (1.3, 0), '3': (-3.4, 0), '4': (3.4, 0), '5': (-3.4, 2.49), '6': (3.4, 2.49)}
b = ''.join(pad(n, x, y, 0.9, 1.3) for n, (x, y) in pins.items())
b += pad('SH', -6.8, -3.0, 2.3, 3.5) + pad('SH', 6.8, -3.0, 2.3, 3.5) + pad('SH', 0, -3.81, 2.3, 3.5)
b += box('F.Fab', -7.0, -8.51, 7.0, 4.29, 0.1)
for sx in (-1, 1):
    b += lines('F.SilkS', [(sx * 7.1, -5.0), (sx * 7.1, -8.61)], 0.12)
    b += lines('F.SilkS', [(sx * 7.1, -1.0), (sx * 7.1, 4.39)], 0.12)
b += lines('F.SilkS', [(-7.1, -8.61), (7.1, -8.61)], 0.12) + lines('F.SilkS', [(-7.1, 4.39), (7.1, 4.39)], 0.12)
b += box('F.CrtYd', -9.0, -9.0, 9.0, 4.8, 0.05)
write(NAME, 'Right-angle Mini-DIN-6 (PS/2) socket, as on rev 1', b, -6.2, 6.0)

NAME = 'TO-220-3_Horizontal_TabDown_HeatPad'
# KiCad's flat TO-220, with the tab bolted (M3) to bare ground copper on both sides, joined by
# 9 vias and solidly (zone_connect 2, no thermal spokes) to the ground pours, which spread the
# heat. For a regulator whose tab is its ground pin, like the 7805; the pads are all pin 2.
import re
STOCK = r'C:\Program Files\KiCad\9.0\share\kicad\footprints\Package_TO_SOT_THT.pretty\TO-220-3_Horizontal_TabDown.kicad_mod'
t = open(STOCK, encoding='utf-8').read()
t, n = re.subn(r'\t\(pad "" np_thru_hole.*?\n\t\)\n', '', t, flags=re.S)   # the bare screw hole
assert n == 1
t = t.replace('(footprint "TO-220-3_Horizontal_TabDown"', '(footprint "%s"' % NAME, 1)
t = re.sub(r'\(descr "[^"]*"\)', '(descr "TO-220-3 lying flat, tab bolted to a ground heat pad on both sides with 9 vias")', t, count=1)
def gpad(kind, x, y, w, h, drill=None, layers='"*.Cu" "*.Mask"'):
    shape = 'circle' if drill else 'rect'
    return ('\t(pad "2" %s %s (at %g %g) (size %g %g)%s (layers %s) (zone_connect 2)\n\t\t(uuid "%s"))\n'
            % (kind, shape, x, y, w, h, ' (drill %g)' % drill if drill else '', layers, uid(kind, x, y, layers)))
b = gpad('thru_hole', 2.54, -16.66, 5.4, 5.4, 3.5)                       # the screw hole, plated
b += gpad('smd', 2.54, -11.85, 9.4, 13.3, layers='"F.Cu" "F.Mask"')      # under the tab, y -18.5 to -5.2
b += gpad('smd', 2.54, -11.85, 9.4, 13.3, layers='"B.Cu" "B.Mask"')
b += ''.join(gpad('thru_hole', x, y, 1.0, 1.0, 0.6) for x in (-0.96, 2.54, 6.04) for y in (-6.5, -9.3, -12.1))
i = t.index('\t(pad "1"')
t = t[:i] + b + t[i:]
with open(os.path.join(OUT, NAME + '.kicad_mod'), 'w', encoding='utf-8') as f:
    f.write(t)
print('wrote', NAME)
