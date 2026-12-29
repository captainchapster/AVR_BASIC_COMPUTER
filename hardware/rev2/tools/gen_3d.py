"""Make the 3D models (STEP, in colour) of the parts KiCad's library has none for, into ../3d:

    the RCA video jack and the PS/2 socket (the project's own footprints, gen_fp.py),
    the Alps RK09K volume knob (KiCad has its footprint but not its model),
    the M3 screws in the mounting holes, the expansion card's 11 mm posts, the 7805's
    screw and nut, the colour video card's VGA / TV switch (a Wurth WS-SLTV, whose
    footprint KiCad has without a model) and its stacking header's long pins, and the 12 mm
    posts the sound card stands on above it.

Needs CadQuery (pip install cadquery, Python 3.10-3.12): python gen_3d.py

Each model is drawn as KiCad places it: mm, x to the right, y up the board (KiCad's 3D view
turns a footprint's y over), z up from the top of the board, origin at the footprint's.
The sizes not on rev 1's footprints (heights, the barrels) are typical of the parts: check
them against the ones bought.
"""
import os
import cadquery as cq

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '3d')
BLACK = cq.Color(0.08, 0.08, 0.08)
NICKEL = cq.Color(0.78, 0.78, 0.76)
BRASS = cq.Color(0.80, 0.66, 0.30)
TIN = cq.Color(0.85, 0.85, 0.85)
YELLOW = cq.Color(0.95, 0.80, 0.10)     # composite video
PURPLE = cq.Color(0.45, 0.25, 0.60)     # the PC99 colour for a keyboard
ZINC = cq.Color(0.70, 0.72, 0.75)


def box(x0, x1, y0, y1, z0, z1):
    return cq.Workplane('XY').box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))


def cyl_y(x, y0, y1, z, d):
    """A cylinder along +y from y0 to y1, its axis at (x, z)."""
    return cq.Workplane('XZ', origin=(x, y0, z)).circle(d / 2).extrude(-(y1 - y0))


def cyl_x(x0, x1, y, z, d):
    return cq.Workplane('YZ', origin=(x0, y, z)).circle(d / 2).extrude(x1 - x0)


def cyl_z(x, y, z0, z1, d):
    return cq.Workplane('XY', origin=(x, y, z0)).circle(d / 2).extrude(z1 - z0)


def hex_z(x, y, z0, z1, af):
    """A hexagonal prism, af across the flats."""
    return cq.Workplane('XY', origin=(x, y, z0)).polygon(6, af / 0.8660254).extrude(z1 - z0)


def save(name, parts):
    a = cq.Assembly(name=name)
    for i, (shape, colour) in enumerate(parts):
        a.add(shape, name='%s_%d' % (name, i), color=colour)
    path = os.path.join(OUT, name + '.step')
    a.export(path)
    print('wrote', os.path.relpath(path))


def rca():
    """XD-RCA-103R right-angle RCA jack. Origin: the centre pin; the barrel points +y, out of the
    board's back edge, its axis 6.5 mm up (the case's RCA_Z)."""
    z = 6.5
    body = box(-5.5, 5.5, -1.97, 5.2, 0, 11.0).union(box(-4.15, 4.15, 5.2, 13.9, 0, 11.0))
    body = body.cut(cyl_y(0, 12.0, 14.0, z, 8.4))                  # the sleeve sits in a counterbore
    sleeve = cyl_y(0, 12.0, 22.0, z, 8.0).cut(cyl_y(0, 12.0, 22.1, z, 6.6))
    insul = cyl_y(0, 12.5, 21.2, z, 6.6).cut(cyl_y(0, 15.0, 21.3, z, 3.3))
    contact = cyl_y(0, 15.0, 21.0, z, 3.3).cut(cyl_y(0, 15.0, 21.1, z, 2.2))
    legs = (cyl_z(0, 0, -3.5, 0.1, 1.0)
            .union(box(-5.55, -4.95, -1.3, 1.3, -3.5, 0.1)).union(box(4.95, 5.55, -1.3, 1.3, -3.5, 0.1))
            .union(box(-1.3, 1.3, 4.9, 5.5, -3.5, 0.1)))
    save('RCA_Jack_RightAngle', [(body, BLACK), (sleeve, NICKEL), (insul, YELLOW), (contact, BRASS), (legs, TIN)])


def mini_din():
    """Right-angle Mini-DIN-6 (PS/2) socket. Origin: the middle of the front row of pins; the
    socket's face is 8.51 mm ahead (+y), its opening's centre 6.5 mm up (the case's DIN_Z)."""
    z, front = 6.5, 8.51
    body = box(-6.7, 6.7, -4.29, front - 0.3, 0, 12.7)
    shell = box(-7.0, 7.0, 0.5, front, 0, 13.0).cut(box(-6.7, 6.7, 0.4, front - 0.3, -0.1, 12.7))
    hole = cyl_y(0, front - 7.0, front + 0.1, z, 9.4)
    body, shell = body.cut(hole), shell.cut(hole)
    insert = cyl_y(0, front - 7.0, front - 0.9, z, 7.0)
    insert = insert.cut(box(-1.0, 1.0, front - 6.0, front, z + 2.6, z + 3.6))      # the key
    for (px, pz) in ((-1.3, -2.3), (1.3, -2.3), (-3.0, 0.0), (3.0, 0.0), (-2.0, 2.4), (2.0, 2.4)):
        insert = insert.cut(cyl_y(px, front - 4.0, front, z + pz, 1.1))
    sleeve = cyl_y(0, front - 6.8, front - 0.3, z, 9.4).cut(cyl_y(0, front - 6.9, front, z, 9.0))
    legs = None
    for (x, y) in ((-1.3, 0), (1.3, 0), (-3.4, 0), (3.4, 0), (-3.4, -2.49), (3.4, -2.49)):
        p = cyl_z(x, y, -3.0, 0.1, 0.6)
        legs = p if legs is None else legs.union(p)
    pegs = None
    for (x, y) in ((-6.8, 3.0), (6.8, 3.0), (0, 3.81)):
        p = box(x - 1.0, x + 1.0, y - 0.25, y + 0.25, -3.0, 0.1)
        pegs = p if pegs is None else pegs.union(p)
    save('MiniDIN-6_Female_RightAngle', [(body, BLACK), (shell, NICKEL), (insert, PURPLE),
                                          (sleeve, NICKEL), (legs, TIN), (pegs, NICKEL)])


def rk09k():
    """Alps RK09K single horizontal pot, on KiCad's footprint: pins 1-3 down y from the origin,
    the shaft out to -x, its axis 6.5 mm up (the case's POT_Z)."""
    z, yc = 6.5, -2.5
    frame = box(-3.4, -2.6, -7.4, 2.4, 0.6, 12.0)
    body = box(-2.6, 3.4, -7.4, 2.4, 0.6, 11.0)
    bush = cyl_x(-4.2, -3.4, yc, z, 6.5)
    shaft = cyl_x(-11.6, -4.2, yc, z, 6.0).cut(box(-11.7, -10.0, yc - 0.5, yc + 0.5, z - 3.1, z + 3.1))
    legs = None
    for y in (0, -2.5, -5.0):
        p = box(-0.4, 0.4, y - 0.15, y + 0.15, -3.0, 0.7)
        legs = p if legs is None else legs.union(p)
    tabs = box(2.8, 3.8, 2.2, 2.8, -3.0, 0.7).union(box(2.8, 3.8, -7.8, -7.2, -3.0, 0.7))
    save('Potentiometer_Alps_RK09K_Single_Horizontal', [(frame, ZINC), (body, BLACK), (bush, NICKEL),
                                                        (shaft, ZINC), (legs, TIN), (tabs, ZINC)])


def screw_head(z0, up=True):
    """An M3 pan head with a cross recess, its underside at z0, facing up (or down)."""
    s = 1 if up else -1
    head = cyl_z(0, 0, min(z0, z0 + s * 2.1), max(z0, z0 + s * 2.1), 5.6).edges('>Z' if up else '<Z').fillet(0.8)
    zt = z0 + s * 2.1
    for (w, l) in ((0.7, 3.2), (3.2, 0.7)):
        head = head.cut(box(-l / 2, l / 2, -w / 2, w / 2, min(zt, zt - s * 1.2), max(zt, zt - s * 1.2) + 0.01))
    return head


def screws():
    # the corner holes: a screw from above, through the board into the case's post
    save('M3_Screw_Top', [(screw_head(0).union(cyl_z(0, 0, -8.0, 0.1, 3.0)), ZINC)])
    # the expansion card's posts: an 11 mm brass hex post on top, held by a screw from below
    save('M3_Standoff_11mm', [(hex_z(0, 0, 0, 11.0, 5.5).cut(cyl_z(0, 0, -0.1, 11.1, 2.6)), BRASS),
                              (screw_head(-1.6, up=False).union(cyl_z(0, 0, -1.7, 4.0, 3.0)), ZINC)])
    # the expansion card's own holes: a screw from above into the post under it
    save('M3_Screw_Card', [(screw_head(0).union(cyl_z(0, 0, -6.0, 0.1, 3.0)), ZINC)])
    # a second card stacked on the first (the sound card on the colour card): a 12 mm male-female
    # brass post under its hole, its thread down through the first card into the 11 mm post
    save('M3_Standoff_12mm_MF', [(hex_z(0, 0, -1.6 - 12.0, -1.6, 5.5), BRASS),
                                 (cyl_z(0, 0, -1.6 - 12.0 - 1.6 - 4.0, -1.6 - 12.0, 3.0), BRASS)])
    # the 7805's tab: a screw through it and the board, a nut underneath (the tab is 1.3 mm thick)
    nut = hex_z(0, 0, -1.6 - 2.4, -1.6, 5.5).cut(cyl_z(0, 0, -4.1, -1.5, 3.0))
    save('M3_Screw_Nut_TO220', [(screw_head(1.3).union(cyl_z(0, 0, -5.0, 1.4, 3.0)), ZINC), (nut, ZINC)])


def stacking_pins():
    """The colour card's bus socket as a stacking header: a 2x10 socket under the card, its pins
    10.9 mm long, through the card and 9.3 mm out of its top for the sound card's socket. Only
    the pins above the card: KiCad's own socket model draws the rest. The socket is on the
    underside, so this is drawn as KiCad draws a model there: upside down (z down from the
    underside, the card's top at z = -1.6), on the socket's own pin positions."""
    pins = None
    for i in range(20):
        x, y = (0 if i % 2 == 0 else -2.54), -(i // 2) * 2.54
        p = box(x - 0.32, x + 0.32, y - 0.32, y + 0.32, -1.6 - 9.3, -1.6).edges('<Z').chamfer(0.2)
        pins = p if pins is None else pins.union(p)
    save('PinSocket_2x10_Stacking_Pins', [(pins, cq.Color(0.83, 0.69, 0.22))])


def slide_switch():
    """Wurth WS-SLTV vertical slide switch (450301014042): a 10 x 2.5 mm body on KiCad's footprint,
    pins at x -2.54, 0 and 2.54, the knob on top (6.4 mm up), here at the -x end (TV)."""
    shell = box(-5.0, 5.0, -1.25, 1.25, 0.3, 3.8)
    base = box(-4.6, 4.6, -1.0, 1.0, 0.0, 0.3)
    slot = box(-3.0, 3.0, -0.45, 0.45, 3.7, 3.9)
    knob = box(-2.8, -1.0, -0.6, 0.6, 3.0, 6.4)
    legs = None
    for x in (-2.54, 0, 2.54):
        p = box(x - 0.25, x + 0.25, -0.15, 0.15, -3.0, 0.3)
        legs = p if legs is None else legs.union(p)
    save('SW_Slide-03_Wuerth-WS-SLTV_10x2.5x6.4_P2.54mm', [(shell.cut(slot), ZINC), (base, BLACK), (knob, BLACK), (legs, TIN)])


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    rca()
    mini_din()
    rk09k()
    screws()
    stacking_pins()
    slide_switch()
