"""Lay out the rev 2 board (KiCad 9) from design.py, with KiCad's own Python:

    "C:\\Program Files\\KiCad\\9.0\\bin\\python.exe" gen_pcb.py [place|route]

place: footprints, nets, outline, silkscreen; saves the .kicad_pcb unrouted.
route: the same, then Freerouting routes it (through a Specctra .dsn/.ses),
       and ground pours go on both layers.
Each footprint is linked to its schematic symbol, so KiCad's "Update PCB
from Schematic" and the design checks treat the two as one project.
"""
import os, subprocess, sys
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import design_path  # noqa: F401  (DESIGN=folder picks another design.py: an expansion card's)
import design
import gen_sch

OUT = gen_sch.OUT
PCB = os.path.join(OUT, gen_sch.PROJECT + '.kicad_pcb')
FPDIR = r'C:\Program Files\KiCad\9.0\share\kicad\footprints'
OWN_LIB = os.path.join(OUT, (design.OWN or '-') + '.pretty')
import tempfile
SP = tempfile.gettempdir()                                  # the Specctra .dsn/.ses files for Freerouting
NETLIST = os.path.join(OUT, gen_sch.PROJECT + '.net')       # written by sch_all.sh
# Java 25 and Freerouting 2.6: set JAVA and FREEROUTING_JAR to where they are
JAVA = os.environ.get('JAVA', 'java')
FREEROUTING = os.environ.get('FREEROUTING_JAR', 'freerouting.jar')

mm = pcbnew.FromMM
W, H = design.BOARD_W, design.BOARD_H

# Where everything goes: ref -> (x, y, rotation), mm from the top-left corner, back edge at the top.
PLACE = {
    # The back edge, left to right: power in and its switch, keyboard, video; then, under the
    # expansion card (on posts H5-H8, plugged onto the system bus J10), the user port and the
    # ISP header, right-angle so their plugs go in from behind the case.
    'J1': (15, 13, 270), 'SW2': (28, 4, 180), 'D1': (22, 13, 0),
    'J3': (43, 9.31, 0), 'J2': (61, 14.7, 0),
    'J11': (89, 10.1, 90), 'J8': (115, 13.3, 90), 'J10': (136, 8, 0),
    # Power: the 7805 lies flat, its input capacitors to its left, its output ones to its right
    'U2': (19, 38, 0), 'C9': (6.0, 24.5, 0), 'C6': (4.5, 32.5, 0), 'C8': (30.0, 24.5, 0), 'C7': (28.5, 32.5, 0),
    # The keyboard's pull-ups and the video DAC, a pair under each socket
    'R5': (37.5, 19.5, 0), 'R6': (37.5, 23.31, 0), 'R3': (55.5, 19.5, 0), 'R4': (55.5, 23.31, 0),
    # The CPU across the middle, pin 1 top right: PB (SPI, keyboard clock) top right, PD (video,
    # keyboard data, serial) top left, PD7 (sound) and PC (clock chip) bottom left, PA
    # (joystick) bottom right. Its crystal over the XTAL pins, a capacitor each side.
    'U1': (100, 40, 270), 'Y1': (66.9, 33.4, 0), 'C1': (60.5, 36.0, 90), 'C2': (78.0, 36.0, 90),
    'C3': (81.5, 36.5, 90), 'C4': (74.6, 58.6, 0), 'C5': (82.0, 58.6, 0), 'R1': (85.0, 35.3, 0),
    # The sound chip, over the CPU's SPI pins and beside the bus: pin 1 bottom left. Its crystal
    # and load capacitors below it, AVCC's capacitor above, its ISP header and reset to its left.
    'U5': (95.98, 31.0, 90), 'Y3': (116.0, 37.5, 0), 'C19': (110.2, 42.2, 0), 'C20': (118.0, 42.2, 0),
    'C21': (111.22, 34.4, 180), 'C22': (116.3, 19.6, 180),
    'J12': (85.5, 23.5, 0), 'R24': (92.1, 20.0, 270), 'D3': (84.5, 16.5, 0),
    # The bus's pull-ups, standing under J10
    'R10': (132.5, 34.5, 270), 'R11': (136.31, 34.5, 270), 'R12': (140.12, 34.5, 270),
    # The joystick's seven pull-ups in a row beside the CPU's port A, in J4's pin order
    **{'R%d' % (17 + i): (106.0 + 3.81 * i, 45.5, 270) for i in range(7)},
    'J4': (153.2, 80, 90),
    # The left edge: the serial header and its reset capacitor
    'J7': (9.5, 58.0, 180), 'C10': (14.5, 57.0, 90),
    # Sound, front left, in signal order: the mixer (the CPU's PD7, a card's BUS_AUDIO, the sound
    # chip through its filter) and its low-pass, the volume knob through the front edge, the
    # LM386 with its capacitors round it, the speaker plug
    'R14': (37.5, 44.5, 0), 'R15': (37.5, 48.31, 0), 'R26': (37.5, 52.12, 0), 'R25': (37.5, 55.93, 0),
    'C23': (40.0, 59.74, 0), 'C12': (27.0, 45.5, 0), 'C13': (27.0, 50.5, 0),
    'U4': (28.0, 60.0, 270), 'C17': (32.5, 68.5, 90), 'C14': (25.5, 73.5, 0), 'C15': (13.0, 74.0, 0),
    'C18': (35.0, 74.0, 0), 'R16': (13.0, 81.0, 0), 'C16': (25.5, 81.0, 0),
    'RV1': (20, 92, 90), 'J9': (38, 95, 0),
    # The clock chip, under the speaker: its crystal beside it, its pull-ups and capacitor in a
    # column, the coin cell in front
    'U3': (70, 66, 270), 'Y2': (76, 67, 0), 'BT1': (52, 88, 0),
    'R7': (82, 64.0, 0), 'R8': (82, 67.81, 0), 'R9': (82, 71.62, 0), 'C11': (82, 75.43, 0),
    # The front edge, right: the memory card socket (right-angle, through the front) with its
    # CARD / INT switch and pull-up, the reset button, the power light
    'J5': (100, 89.6, 90), 'SW3': (86, 96, 0), 'R13': (100, 82, 0),
    'SW1': (124, 92, 0), 'R2': (128.5, 86.0, 0), 'D2': (141, 95, 0),
    'H1': (4, 4, 0), 'H2': (W - 4, 4, 0), 'H3': (4, H - 4, 0), 'H4': (W - 4, H - 4, 0),
    'H5': (81.5, 4.5, 0), 'H6': (146.5, 4.5, 0), 'H7': (105.5, 39.5, 0), 'H8': (146.5, 39.5, 0),
}

# Reference text moved off pads: ref -> offset from the footprint origin (before rotation), mm
REF_AT = {'U1': (7.62, 24.13), 'U5': (3.81, 16.51), 'U3': (3.81, 3.81), 'U4': (3.81, 3.81),
          'U2': (-3.0, 0), 'D1': (5.08, 2.4), 'D2': (-2.7, 0), 'D3': (3.81, 0), 'J2': (0, -9.0), 'J9': (-4.6, 0), 'SW3': (2.0, -3.6)}
# Every resistor's and capacitor's reference on its own body
REF_AT.update({p.ref: (5.08, 0) for p in design.PARTS if p.fp == design.R_AX})
REF_AT.update({p.ref: (2.5, 0) for p in design.PARTS if p.fp in (design.C_DISC, design.C_FILM)})
REF_AT['J10'] = (-3.3, 11.43)          # beside the header, leaving the caption over it
# Chips drawn in their sockets in the 3D view: footprint -> (model, height above the board)
CHIP_MODELS = {'Package_DIP:DIP-40_W15.24mm_Socket': ('DIP-40_W15.24mm', 3.2),
               'Package_DIP:DIP-28_W7.62mm_Socket': ('DIP-28_W7.62mm', 3.2),
               'Package_DIP:DIP-8_W7.62mm_Socket': ('DIP-8_W7.62mm', 3.2)}
# More models, from ../3d (tools/gen_3d.py): ref -> [(model, (x, y, z) offset in the model's mm)].
# replace: refs whose own model is dropped (KiCad has none for the volume knob, only its name)
MODEL_DIR = '${KIPRJMOD}/3d/'
EXTRA_MODELS = {'H1': [('M3_Screw_Top', (0, 0, 0))], 'H2': [('M3_Screw_Top', (0, 0, 0))],
                'H3': [('M3_Screw_Top', (0, 0, 0))], 'H4': [('M3_Screw_Top', (0, 0, 0))],
                'H5': [('M3_Standoff_11mm', (0, 0, 0))], 'H6': [('M3_Standoff_11mm', (0, 0, 0))],
                'H7': [('M3_Standoff_11mm', (0, 0, 0))], 'H8': [('M3_Standoff_11mm', (0, 0, 0))],
                'U2': [('M3_Screw_Nut_TO220', (2.54, 16.66, 0))],
                'RV1': [('Potentiometer_Alps_RK09K_Single_Horizontal', (0, 0, 0))]}
REPLACE_MODELS = {'RV1'}

# Silkscreen captions: (text, x, y, size, layer)
CAPTIONS = [
    ('AVR BASIC COMPUTER', 126, 65, 2.5, 'F.SilkS'), ('REV 2.0 DRAFT  ' + design.DATE, 126, 69.2, 1.2, 'F.SilkS'),
    # what plugs in, beside each socket
    ('9V DC (7.5-12V)', 13.5, 17.3, 0.9, 'F.SilkS'), ('POWER', 28, 10.0, 1.0, 'F.SilkS'),
    ('KEYBOARD', 43, 27.0, 1.0, 'F.SilkS'), ('VIDEO', 61, 27.0, 1.0, 'F.SilkS'),
    ('USER PORT', 97.9, 13.4, 1.0, 'F.SilkS'), ('ISP', 120.1, 16.4, 1.0, 'F.SilkS'), ('SYSTEM BUS', 137.0, 4.6, 1.0, 'F.SilkS'),
    ('FTDI 5V', 5.5, 41.8, 1.0, 'F.SilkS'), ('VOLUME', 22, 84, 1.0, 'F.SilkS'), ('SPEAKER', 39.25, 91.4, 1.0, 'F.SilkS'),
    ('MEMORY CARD', 106.35, 86.4, 1.0, 'F.SilkS'), ('CARD   INT', 88, 90.6, 0.8, 'F.SilkS'),
    ('RESET', 127.25, 98.6, 1.0, 'F.SilkS'), ('POWER', 142.2, 91.0, 0.8, 'F.SilkS'),
    # what each group of parts is
    ('SOUND CHIP', 104.0, 19.8, 1.0, 'F.SilkS'), ('SOUND ISP', 86.8, 32.0, 0.8, 'F.SilkS'),
    ('AMPLIFIER', 24.2, 56.8, 1.0, 'F.SilkS'), ('CLOCK', 66, 62.5, 1.0, 'F.SilkS'), ('JOYSTICK', 150.4, 86.0, 1.0, 'F.SilkS', 90),
    ('DRAFT: generated from tools/design.py', 126, 74, 0.8, 'B.SilkS'),
    ]


def schematic_nets():
    """(ref, pin) -> net name, from KiCad's netlist of the schematic (written by sch_all.sh)."""
    import kisym
    path = NETLIST
    n = kisym.parse(open(path, encoding='utf-8').read())
    out = {}
    for net in kisym.find(kisym.first(n, 'nets'), 'net'):
        name = kisym.first(net, 'name')[1]
        for node in kisym.find(net, 'node'):
            ref = kisym.first(node, 'ref')[1]
            if not ref.startswith('#'):
                out[(ref, kisym.first(node, 'pin')[1])] = name
    for p in design.PARTS:
        for pin, net in p.pins.items():
            if out.get((p.ref, pin)) != kname(net):
                sys.exit('netlist is out of date or disagrees: %s.%s %s / %s' % (p.ref, pin, net, out.get((p.ref, pin))))
    return out


# Another design (DESIGN=...) brings its own layout; FLIP: parts on the underside
PLACE = getattr(design, 'PLACE', PLACE)
REF_AT = getattr(design, 'REF_AT', REF_AT)
CHIP_MODELS = getattr(design, 'CHIP_MODELS', CHIP_MODELS)
MODEL_DIR = getattr(design, 'MODEL_DIR', MODEL_DIR)
EXTRA_MODELS = getattr(design, 'EXTRA_MODELS', EXTRA_MODELS)
REPLACE_MODELS = getattr(design, 'REPLACE_MODELS', REPLACE_MODELS)
CAPTIONS = getattr(design, 'CAPTIONS', CAPTIONS)
FLIP = getattr(design, 'FLIP', set())
CORNER = getattr(design, 'CORNER', 3.0)
REF_SIZE = getattr(design, 'REF_SIZE', None)       # mm: smaller reference text on a crowded board


def kname(net):
    """The name KiCad gives a net from the schematic."""
    return net if net in design.POWER_NETS else '/' + net


def footprint(fpid):
    lib, name = fpid.split(':')
    path = OWN_LIB if lib == design.OWN else os.path.join(FPDIR, lib + '.pretty')
    fp = pcbnew.FootprintLoad(path, name)
    if fp is None:
        sys.exit('footprint not found: ' + fpid)
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    return fp


def text(board, s, x, y, size, layer, angle=0):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(s)
    t.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
    t.SetLayer({'F.SilkS': pcbnew.F_SilkS, 'B.SilkS': pcbnew.B_SilkS}[layer])
    t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
    t.SetTextThickness(mm(max(0.12, size * 0.15)))
    if angle:
        t.SetTextAngle(pcbnew.EDA_ANGLE(angle, pcbnew.DEGREES_T))
    if layer.startswith('B.'):
        t.SetMirrored(True)
    board.Add(t)


# The expansion card: x0, y0, x1, y1 on the board (mm). It stands 11 mm above the board on M3
# posts in H5-H8, its 2x10 socket underneath plugged onto J10. See case/README.md for its drawing.
CARD = (78, 1, 150, 43)
CARD = getattr(design, 'CARD_OUTLINE', CARD)     # None on a card itself


def card_outline(board):
    def seg(layer, x1, y1, x2, y2, w):
        s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1))); s.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
        s.SetLayer(layer); s.SetWidth(mm(w)); board.Add(s)
    if not CARD:
        return
    x0, y0, x1, y1 = CARD
    for a, b in (((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))):
        seg(pcbnew.F_Fab, a[0], a[1], b[0], b[1], 0.1)
    for (cx, cy, dx, dy) in ((x1, y1, -1, -1),):        # the front right corner, on the silkscreen (the left one is over the CPU)
        seg(pcbnew.F_SilkS, cx, cy, cx + 3 * dx, cy, 0.15); seg(pcbnew.F_SilkS, cx, cy, cx, cy + 3 * dy, 0.15)


def outline(board, r=CORNER):
    """The board edge: a rectangle with rounded corners."""
    def seg(x1, y1, x2, y2):
        s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1))); s.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
        s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1)); board.Add(s)

    def arc(cx, cy, sx, sy):
        s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_ARC)
        s.SetCenter(pcbnew.VECTOR2I(mm(cx), mm(cy))); s.SetStart(pcbnew.VECTOR2I(mm(sx), mm(sy)))
        s.SetArcAngleAndEnd(pcbnew.EDA_ANGLE(90, pcbnew.DEGREES_T), True)
        s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1)); board.Add(s)
    seg(r, 0, W - r, 0); seg(W, r, W, H - r); seg(W - r, H, r, H); seg(0, H - r, 0, r)
    arc(W - r, r, W - r, 0); arc(W - r, H - r, W, H - r); arc(r, H - r, r, H); arc(r, r, 0, r)


def build():
    board = pcbnew.CreateEmptyBoard()
    board.SetCopperLayerCount(2)
    ds = board.GetDesignSettings()
    tb = board.GetTitleBlock()
    tb.SetTitle(design.TITLE + ' - Rev ' + design.REV); tb.SetDate(design.DATE); tb.SetRevision(design.REV)
    tb.SetCompany(getattr(design, 'COMPANY', 'All through-hole, all AVR'))

    # Net classes: 0.3 mm signals, 0.8 mm for the power rails and the speaker output
    ns = ds.m_NetSettings
    dflt = ns.GetDefaultNetclass()
    dflt.SetTrackWidth(mm(0.3)); dflt.SetClearance(mm(0.25)); dflt.SetViaDiameter(mm(0.8)); dflt.SetViaDrill(mm(0.4))
    power = pcbnew.NETCLASS('Power')
    power.SetTrackWidth(mm(0.8)); power.SetClearance(mm(0.25)); power.SetViaDiameter(mm(1.0)); power.SetViaDrill(mm(0.5))
    ns.SetNetclass('Power', power)
    for n in sorted(design.WIDE_NETS):
        ns.SetNetclassPatternAssignment(kname(n), 'Power')
    # Fine: thin tracks for a connector whose pins are too close for 0.3 mm ones (a VGA socket's
    # back row), only where a design asks for it
    fine_nets = set(getattr(design, 'FINE_NETS', ()))
    fine = None
    if fine_nets:
        fine = pcbnew.NETCLASS('Fine')
        fine.SetTrackWidth(mm(0.2)); fine.SetClearance(mm(0.15)); fine.SetViaDiameter(mm(0.8)); fine.SetViaDrill(mm(0.4))
        ns.SetNetclass('Fine', fine)
        for n in sorted(fine_nets):
            ns.SetNetclassPatternAssignment(kname(n), 'Fine')

    # Every pad's net as KiCad's netlist of the schematic names it (unconnected pins included),
    # after checking that the netlist and design.py agree
    pad_net = schematic_nets()
    nets = {}
    for name in sorted(set(pad_net.values())):
        nets[name] = pcbnew.NETINFO_ITEM(board, name)
        board.Add(nets[name])
        if name in {kname(n) for n in design.WIDE_NETS}:
            nets[name].SetNetClass(power)
        elif fine and (name in {kname(n) for n in fine_nets} or any(name.startswith('unconnected-(%s-' % r) for r in fine_nets)):
            nets[name].SetNetClass(fine)

    for p in design.PARTS:
        fp = footprint(p.fp)
        fp.SetReference(p.ref)
        fp.SetValue(p.value)
        x, y, r = PLACE[p.ref]
        fp.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
        fp.SetOrientationDegrees(r)
        fp.SetPath(pcbnew.KIID_PATH('/' + gen_sch.uid('sym', p.ref)))
        if p.ref.startswith('H'):
            fp.Reference().SetVisible(False)
        if REF_SIZE:
            fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(REF_SIZE), mm(REF_SIZE)))
            fp.Reference().SetTextThickness(mm(0.12))
        if p.ref in REF_AT:
            dx, dy = REF_AT[p.ref]
            fp.Reference().SetFPRelativePosition(pcbnew.VECTOR2I(mm(dx), mm(dy)))
        if p.fp in CHIP_MODELS:
            name, z = CHIP_MODELS[p.fp]
            m = pcbnew.FP_3DMODEL()
            m.m_Filename = '${KICAD9_3DMODEL_DIR}/Package_DIP.3dshapes/' + name + '.wrl'
            m.m_Offset = pcbnew.VECTOR3D(0, 0, z)
            fp.Models().push_back(m)
        if p.ref in REPLACE_MODELS:
            fp.Models().clear()
        for (name, (dx, dy, dz)) in EXTRA_MODELS.get(p.ref, []):
            m = pcbnew.FP_3DMODEL()
            m.m_Filename = MODEL_DIR + name + '.step'
            m.m_Offset = pcbnew.VECTOR3D(dx, dy, dz)
            fp.Models().push_back(m)
        fp.SetSheetname('Root'); fp.SetSheetfile(gen_sch.PROJECT + '.kicad_sch')
        board.Add(fp)
        if p.ref in FLIP:                       # onto the underside, mirrored left to right about its origin
            fp.Flip(fp.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
        numbers = {pad.GetNumber() for pad in fp.Pads()}
        for num, net in p.pins.items():
            if num not in numbers:
                sys.exit('%s has no pad %s' % (p.ref, num))
        small = getattr(design, 'PAD_SIZE', {}).get(p.ref)   # smaller round pads, for more room between them
        for pad in fp.Pads():
            if small and pad.GetNumber() not in ('', '0') and pad.GetDrillSize().x < mm(small):
                pad.SetSize(pcbnew.PADSTACK.ALL_LAYERS, pcbnew.VECTOR2I(mm(small), mm(small)))
            # mounting pegs and shells (MP, SH, unnumbered) have no pin in the schematic and stay without a net
            name = pad_net.get((p.ref, pad.GetNumber()))
            if name:
                pad.SetNet(nets[name])

    outline(board)
    card_outline(board)
    for (s, x, y, size, layer, *angle) in CAPTIONS:
        if layer:
            text(board, s, x, y, size, layer, *angle)
    return board


def save(board):
    board.Save(PCB)
    return board


def gnd_pour(board):
    gnd = board.FindNet('GND')
    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        z = pcbnew.ZONE(board)
        z.SetLayer(layer); z.SetNet(gnd); z.SetZoneName('GND')
        z.SetLocalClearance(mm(0.35)); z.SetMinThickness(mm(0.25))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        z.SetThermalReliefGap(mm(0.4)); z.SetThermalReliefSpokeWidth(mm(0.5))
        o = z.Outline(); o.NewOutline()
        for (x, y) in [(0.6, 0.6), (W - 0.6, 0.6), (W - 0.6, H - 0.6), (0.6, H - 0.6)]:
            o.Append(mm(x), mm(y))
        board.Add(z)
    # Not filled here: the zone filler needs the KiCad application and crashes in a script.
    # KiCad fills them when the board is opened and B is pressed (Edit > Fill All Zones);
    # every connection, ground included, is already routed as tracks without them.


def edge_keepouts(board, w=0.6):
    """Strips along the edges with no tracks or vias, for Freerouting: it doesn't know KiCad's
    0.5 mm board-edge clearance. Taken off again once the tracks are in."""
    zones = []
    for (x0, y0, x1, y1) in ((0, 0, W, w), (0, H - w, W, H), (0, 0, w, H), (W - w, 0, W, H)):
        z = pcbnew.ZONE(board)
        z.SetIsRuleArea(True); z.SetDoNotAllowTracks(True); z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(False); z.SetDoNotAllowCopperPour(False)
        z.SetLayerSet(pcbnew.LSET.AllCuMask())
        o = z.Outline(); o.NewOutline()
        for (x, y) in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            o.Append(mm(x), mm(y))
        board.Add(z); zones.append(z)
    return zones


def route(board):
    keepouts = edge_keepouts(board)
    dsn = os.path.join(SP, gen_sch.PROJECT + '.dsn'); ses = os.path.join(SP, gen_sch.PROJECT + '.ses')
    for f in (ses,):
        if os.path.exists(f):
            os.remove(f)
    if not pcbnew.ExportSpecctraDSN(board, dsn):
        sys.exit('DSN export failed')
    for z in keepouts:
        board.Remove(z)
    print('routing with Freerouting...')
    r = subprocess.run([JAVA, '-jar', FREEROUTING, '-de', dsn, '-do', ses, '-mp', '40', '-mt', '8'],
                       capture_output=True, text=True, timeout=3000)
    tail = (r.stdout + r.stderr).strip().splitlines()[-6:]
    print('\n'.join(tail))
    if not os.path.exists(ses):
        sys.exit('Freerouting wrote no session file')
    import_ses(board, ses)


def import_ses(board, path):
    """Put Freerouting's tracks and vias on the board. (pcbnew.ImportSpecctraSES needs the
    KiCad application around it and crashes in a script, so this reads the session itself.)"""
    import re, kisym
    s = kisym.parse(open(path, encoding='utf-8').read())
    routes = kisym.first(s, 'routes')
    unit = 1e-4                                    # (resolution um 10): 0.1 um, in mm
    res = kisym.first(routes, 'resolution')
    if res and str(res[1]) == 'um':
        unit = 1e-3 / float(res[2])
    layers = {'F.Cu': pcbnew.F_Cu, 'B.Cu': pcbnew.B_Cu}
    pt = lambda x, y: pcbnew.VECTOR2I(mm(float(x) * unit), mm(-float(y) * unit))
    n_seg = n_via = 0
    for net in kisym.find(kisym.first(routes, 'network_out'), 'net'):
        ni = board.FindNet(str(net[1]))
        if ni is None:
            sys.exit('session has an unknown net ' + str(net[1]))
        for w in kisym.find(net, 'wire'):
            pth = kisym.first(w, 'path')
            layer, width, xy = layers[str(pth[1])], float(pth[2]) * unit, pth[3:]
            for i in range(0, len(xy) - 2, 2):
                tr = pcbnew.PCB_TRACK(board)
                tr.SetStart(pt(xy[i], xy[i + 1])); tr.SetEnd(pt(xy[i + 2], xy[i + 3]))
                tr.SetWidth(mm(width)); tr.SetLayer(layer); tr.SetNet(ni)
                board.Add(tr); n_seg += 1
        for v in kisym.find(net, 'via'):
            m = re.search(r'_(\d+):(\d+)_um', str(v[1]))
            dia, drill = (int(m.group(1)) / 1000, int(m.group(2)) / 1000) if m else (0.8, 0.4)
            via = pcbnew.PCB_VIA(board)
            via.SetPosition(pt(v[2], v[3])); via.SetWidth(mm(dia)); via.SetDrill(mm(drill))
            via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); via.SetNet(ni)
            board.Add(via); n_via += 1
    print('imported', n_seg, 'track segments and', n_via, 'vias')


if __name__ == '__main__':
    mode = sys.argv[1] if len(sys.argv) > 1 else 'place'
    board = save(build())
    if mode == 'route':
        route(board)
        gnd_pour(board)
    board.Save(PCB)
    print('wrote', PCB, len(board.GetFootprints()), 'footprints,', len(board.GetTracks()), 'tracks')
