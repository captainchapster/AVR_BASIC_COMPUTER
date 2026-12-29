"""Write the project's own footprints, for the two connectors KiCad's library lacks.

Both are DRAFTS drawn to typical dimensions (a right-angle RCA jack and a
CUI MD-60S style Mini-DIN-6). Check the pad positions against the datasheet
of the part you buy before ordering boards. The opening faces -y, so a
footprint at rotation 0 opens through the top (back) edge of the board.
"""
import os
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'AVR_BASIC_COMPUTER.pretty')


def pad(num, x, y, drill, size, shape='circle'):
    return ('\t(pad "%s" thru_hole %s (at %g %g) (size %g %g) (drill %g) (layers "*.Cu" "*.Mask")\n'
            '\t\t(uuid "%s"))\n' % (num, shape, x, y, size, size, drill, uid(num, x, y)))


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


def write(name, descr, body, ref_y, val_y):
    global NAME
    s = ('(footprint "%s"\n\t(version 20241229)\n\t(generator "gen_fp.py")\n\t(layer "F.Cu")\n'
         '\t(descr "%s")\n\t(tags "connector THT draft")\n' % (name, descr))
    s += text('Reference', 'REF**', 0, ref_y, 'F.SilkS')
    s += text('Value', name, 0, val_y, 'F.Fab')
    s += '\t(attr through_hole)\n' + body + '\t(embedded_fonts no)\n)\n'
    with open(os.path.join(OUT, name + '.kicad_mod'), 'w', encoding='utf-8') as f:
        f.write(s)
    print('wrote', name)


NAME = 'RCA_Jack_RightAngle'
b = pad(1, 0, 0, 1.4, 2.4) + pad(2, -5, 5, 2.0, 3.2) + pad(2, 5, 5, 2.0, 3.2)
b += box('F.Fab', -5.5, -3.5, 5.5, 11, 0.1) + box('F.SilkS', -7.0, -3.7, 7.0, 11.2, 0.12)
b += box('F.CrtYd', -7.5, -4.2, 7.5, 11.7, 0.05)
b += ('\t(fp_text user "DRAFT: check pads vs datasheet" (at 0 8.5 0) (layer "F.Fab") (uuid "%s")\n'
      '\t\t(effects (font (size 0.6 0.6) (thickness 0.1))))\n' % uid('note'))
write(NAME, 'Right-angle PCB RCA (phono) jack, DRAFT to typical dimensions: check against the part bought', b, -5, 13)

NAME = 'MiniDIN-6_Female_RightAngle'
# Front view of a PS/2 socket: 6 5 / 4 3 / 2 1. Typical CUI MD-60S style pin field
pins = {'6': (-3.4, 0), '5': (3.4, 0), '4': (-3.4, 2.5), '3': (3.4, 2.5), '2': (-1.3, 5.0), '1': (1.3, 5.0)}
b = ''.join(pad(n, x, y, 1.0, 1.7) for n, (x, y) in pins.items())
b += pad('SH', -6.75, 3.0, 2.3, 3.3) + pad('SH', 6.75, 3.0, 2.3, 3.3) + pad('SH', 0, 9.5, 2.3, 3.3)
b += box('F.Fab', -7, -4, 7, 10.5, 0.1) + box('F.SilkS', -8.8, -4.2, 8.8, 11.6, 0.12)
b += box('F.CrtYd', -9.2, -4.7, 9.2, 12.0, 0.05)
b += ('\t(fp_text user "DRAFT: check pads vs datasheet" (at 0 7.5 0) (layer "F.Fab") (uuid "%s")\n'
      '\t\t(effects (font (size 0.6 0.6) (thickness 0.1))))\n' % uid('note'))
write(NAME, 'Right-angle Mini-DIN-6 (PS/2) socket, DRAFT after the CUI MD-60S: check against the part bought', b, -5.5, 13)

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
