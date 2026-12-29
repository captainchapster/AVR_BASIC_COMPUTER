"""Write case/board.scad from the board: the outline, mounting holes, and every part's footprint
outline and height, for the case to fit around. Run with KiCad's python: gen_case_data.py

With DESIGN set to an expansion card's tools folder (as for gen_pcb.py), it writes that card's
parts instead, in the card's own coordinates, to case/<project>.scad (the sound card's, for the
case to check the room over it): a part on the card's underside gets height 0."""
import os, re, sys, gzip
import pcbnew
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gen_sch
import design
CARD = bool(os.environ.get('DESIGN'))
OUT = os.path.join(HERE, '..', 'case', (gen_sch.PROJECT.lower() + '.scad') if CARD else 'board.scad')
NAME = gen_sch.PROJECT + '_' if CARD else ''         # SOUND_CARD_PARTS, or the board's PARTS
MODELS = r'C:\Program Files\KiCad\9.0\share\kicad\3dmodels'
mm = pcbnew.ToMM

# Heights (mm above the board) of parts whose models are STEP files (../3d, from gen_3d.py), which
# this doesn't read: the same heights as those models
HEIGHT = {'J2': 11.0,     # RCA jack XD-RCA-103R, right angle
          'J3': 13.0,     # Mini-DIN-6 (PS/2), right angle
          'RV1': 12.0,    # Alps RK09K, horizontal (without its shaft)
          }
# KiCad's models of the electrolytic capacitors are shorter than the parts sold: 6.3 x 11 mm and 5 x 11 mm
for ref in ('C8', 'C9', 'C14', 'C15', 'C18'):
    HEIGHT[ref] = 11.5
if CARD:
    # a card: its screws' heads (STEP models), and the ceramic capacitors as tall as the parts sold
    # (KiCad's disc models are lower): 3 mm discs 5 mm, the 10 uF one 6 mm
    HEIGHT = {'H1': 2.1, 'H2': 2.1, 'H3': 2.1, 'H4': 2.1}
    for p in design.PARTS:
        if p.fp.startswith('Capacitor_THT:C_Disc'):
            HEIGHT[p.ref] = 6.0 if 'D5.0' in p.fp else 5.0
        if p.fp.startswith('Package_DIP:') and not p.fp.endswith('_Socket'):
            HEIGHT[p.ref] = 4.6            # a chip soldered in: the datasheet's most, seating plane to top


def model_top(path):
    """Top of a VRML model, mm: KiCad's .wrl files are in units of 0.1 inch."""
    path = re.sub(r'\.(step|stp)$', '.wrl', path.replace('${KICAD9_3DMODEL_DIR}', MODELS))
    if not os.path.exists(path):
        return None
    raw = open(path, 'rb').read()
    if raw[:2] == b'\x1f\x8b':
        raw = gzip.decompress(raw)
    zmax = None
    for block in re.findall(rb'point\s*\[([^\]]*)\]', raw):
        nums = [float(v) for v in re.findall(rb'-?[\d.]+(?:[eE][-+]?\d+)?', block)]
        zs = nums[2::3]
        if zs:
            m = max(zs) * 2.54
            zmax = m if zmax is None else max(zmax, m)
    return zmax


def main():
    # LoadBoard crashes in a standalone script, so build the board again, as gen_pcb.py does: the
    # parts' places and outlines are the same (only the tracks are missing)
    import gen_pcb
    board = gen_pcb.build()
    rows = []
    for fp in board.GetFootprints():
        ref = fp.GetReference()
        cy = fp.GetCourtyard(pcbnew.B_CrtYd if fp.IsFlipped() else pcbnew.F_CrtYd)
        bb = cy.BBox() if cy.OutlineCount() else fp.GetBoundingBox(False)
        h = HEIGHT.get(ref)
        if fp.IsFlipped():
            h = 0
        if h is None:
            tops = []
            for m in fp.Models():
                t = model_top(m.m_Filename)
                if t is not None:
                    tops.append(t * m.m_Scale.z + m.m_Offset.z)
            h = max(tops) if tops else 0
        pads = [p.GetPosition() for p in fp.Pads() if p.GetNumber().isdigit()] or [fp.GetPosition()]
        cx = sum(mm(p.x) for p in pads) / len(pads); cy_ = sum(mm(p.y) for p in pads) / len(pads)
        rows.append((ref, mm(fp.GetPosition().x), mm(fp.GetPosition().y), fp.GetOrientationDegrees(),
                     mm(bb.GetLeft()), mm(bb.GetTop()), mm(bb.GetRight()), mm(bb.GetBottom()), round(h, 2), cx, cy_))
    rows.sort(key=lambda r: (re.sub(r'\d', '', r[0]), int(re.sub(r'\D', '', r[0]) or 0)))
    with open(OUT, 'w', encoding='utf-8') as f:
        f.write('// Written by tools/gen_case_data.py from the board: do not edit.\n')
        f.write('// Board coordinates: mm, x to the right, y from the back edge to the front.\n')
        f.write('// Each part: [ref, x, y, rotation, [x0, y0, x1, y1] courtyard, height above the board,\n')
        f.write('//             [x, y] centre of its pins]\n')
        if CARD:
            f.write('// The card %s, its outline (x, y corners)\n' % gen_sch.PROJECT)
            f.write('%sOUTLINE = [%s];\n' % (NAME, ', '.join('[%g, %g]' % xy for xy in getattr(design, 'OUTLINE', None) or
                    [(0, 0), (design.BOARD_W, 0), (design.BOARD_W, design.BOARD_H), (0, design.BOARD_H)])))
        else:
            f.write('BOARD = [160, 100, 1.6];\n')
        f.write('%sPARTS = [\n' % NAME)
        for r in rows:
            f.write('  ["%s", %.2f, %.2f, %g, [%.2f, %.2f, %.2f, %.2f], %.2f, [%.2f, %.2f]],\n' % r)
        f.write('];\n')
        if not CARD:
            f.write('function part(ref) = PARTS[search([ref], PARTS)[0]];\n')
    for r in rows:
        print('%-4s at %6.1f %6.1f r%-4g box %6.1f..%6.1f x %6.1f..%6.1f  h %4.1f  pins %6.1f %6.1f' % (r[0], r[1], r[2], r[3], r[4], r[6], r[5], r[7], r[8], r[9], r[10]))
    print('wrote', OUT)


main()
