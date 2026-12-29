"""AVR BASIC Computer colour video card: every part, its pins' nets, and where it goes.

It is drawn and laid out by rev 2's own generators (hardware/rev2/tools), pointed here:
    DESIGN=cards/colour_video/tools python tools/gen_sch.py
build.sh in this folder runs every step.

How it works: a second ATmega1284P, at 20 MHz, keeps a 256 x 192 picture in its RAM, one bit
per pixel (6144 bytes) and one colour byte per 8 x 8 cell (768 bytes), laid out like a ZX
Spectrum's screen. For each cell of a line, the firmware
  - writes the 8 pixels to USART0, which shifts them out of TXD0 (PD1) in master SPI mode:
    at 10 MHz for a VGA monitor (640 x 480 at 60 Hz, 31.25 kHz lines: 256 pixels in 25.6 us,
    each line drawn twice), or at 5 MHz for a TV with an RGB input (15.6 kHz PAL lines:
    256 pixels in 51.2 us); the switch SW1 picks one, and the card changes over when it moves;
  - puts the cell's colour byte on port A and clocks it into U2 (74HC574) with PC2.
U2 holds the colours: ink (foreground) in bits 0-3 and paper (background) in bits 4-7, as
blue, green, red, intensity. U3 (74HC157) passes the ink colour while the pixel bit is 1 and
the paper colour while it is 0, so each 8 x 8 cell has two of 16 colours. PD6 turns U3's
outputs off (black) outside the picture. PD5 (timer 1's OC1A) makes the horizontal sync, and
PD4 the vertical sync, as a VGA monitor takes them; for a TV, PD5 makes composite sync and PD4
stays high.
The resistors mix each colour bit with the intensity bit into 0-0.7 V for a 75 ohm input:
0, 0.25, 0.47 and 0.72 V, the same four levels as an IBM CGA card's 16 colours.

The main computer talks to it over the system bus as an SPI slave on BUS_CS1; BUS_IRQ (open
drain) and BUS_GPIO1 (busy) go back. The card's own ISP header programs it; the diode D1 holds
the main CPU in reset meanwhile, so the two never drive the SPI lines at once.

Positions: sch = (x, y, rotation) in mm on an A4 sheet; pcb = (x, y, rotation) in mm from the
card's back left corner seen from above, with the back edge (the VGA socket) at the top.
"""

TITLE = 'AVR BASIC Computer colour video card'
REV = '1.0 draft'
DATE = '2026-12-29'
PROJECT = 'COLOUR_VIDEO_CARD'
UUID_NS = '5a1c0de0-0000-4000-8000-00000c010a01'
PAPER = 'A4'
COMMENTS = ['256 x 192, two of 16 colours per 8 x 8 cell, VGA or 15 kHz RGB (SCART)',
            'Expansion card for rev 2: plugs onto the system bus J10, on posts H5-H8']
COMPANY = 'All through-hole, all AVR'
BOARD_W, BOARD_H = 72.0, 42.0
CORNER = 2.0
CARD_OUTLINE = None             # this is the card: no card outline on it
OWN = None                      # no footprints of its own

R_AX = 'Resistor_THT:R_Axial_DIN0204_L3.6mm_D1.6mm_P2.54mm_Vertical'   # standing, 1/4 W mini (3.6 mm body)
C_SMALL = 'Capacitor_THT:C_Disc_D3.0mm_W1.6mm_P2.50mm'
DIP = 'Package_DIP:DIP-%d_W%smm_Socket'


class Part:
    def __init__(self, ref, lib, value, fp, sch, pcb, pins, desc='', mpn=''):
        self.ref, self.lib, self.value, self.fp = ref, lib, value, fp
        self.sch, self.pcb, self.pins, self.desc, self.mpn = sch, pcb, pins, desc, mpn


def R(ref, value, a, b, sch, desc=''):
    return Part(ref, 'Device:R', value, R_AX, (sch[0], sch[1], 90), None, {'1': a, '2': b}, desc)


def C(ref, value, a, b, sch, desc=''):
    return Part(ref, 'Device:C', value, C_SMALL, (sch[0], sch[1], 90), None, {'1': a, '2': b}, desc)


ATTR = ['ATTR%d' % i for i in range(8)]
INK = ['INK_B', 'INK_G', 'INK_R', 'INK_I']          # U2 Q0-Q3
PAPER_ = ['PAPER_B', 'PAPER_G', 'PAPER_R', 'PAPER_I']  # U2 Q4-Q7

PARTS = [
    # ------------------------------------------------------------- system bus
    # The same pin numbers as the main board's J10. The socket is on the underside, so it is
    # mirrored there and lands pin for pin on J10's header. It is a stacking header: its pins
    # are long enough to come up through the card, and the sound card plugs onto them.
    Part('J1', 'Connector_Generic:Conn_02x10_Odd_Even', 'SYSTEM BUS',
         'Connector_PinSocket_2.54mm:PinSocket_2x10_P2.54mm_Vertical', (45, 60, 0), None, {
             '1': '+5V', '2': 'GND', '3': 'MOSI', '4': 'MISO', '5': 'SCK', '6': 'GND', '7': 'BUS_CS1',
             '9': 'BUS_IRQ', '10': 'RESET', '14': 'GND', '15': 'BUS_GPIO1',
             '17': '+5V', '18': 'GND', '19': '+5V', '20': 'GND'},
         '2x10 stacking header (female, 8.5 mm tall, 10.5-11 mm pins), fitted from the UNDERSIDE: plugs onto J10 of the main board; its pins out of the top take the sound card'),

    # ------------------------------------------------------- reset and ISP
    R('R9', '10k', '+5V', 'CARD_RST', (50, 118), 'Card reset pull-up'),
    Part('D1', 'Diode:1N4148', '1N4148', 'Diode_THT:D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp',
         (50, 132, 0), None, {'1': 'CARD_RST', '2': 'RESET'},
         'Programming the card (CARD_RST low) also holds the main CPU in reset; a main reset leaves the card running'),
    Part('J3', 'Connector:AVR-ISP-6', 'ISP', 'Connector_PinHeader_2.54mm:PinHeader_2x03_P2.54mm_Vertical',
         (35, 155, 0), None, {'1': 'MISO', '2': '+5V', '3': 'SCK', '4': 'MOSI', '5': 'CARD_RST', '6': 'GND'},
         "The card's own ISP header, for a USBasp: flashes the video firmware"),

    # ---------------------------------------------------------------- CPU
    Part('U1', 'MCU_Microchip_ATmega:ATmega1284P-P', 'ATmega1284P-PU', DIP % (40, '15.24'), (140, 92, 0), None, {
        '10': '+5V', '30': '+5V', '11': 'GND', '31': 'GND', '9': 'CARD_RST', '12': 'XTAL2', '13': 'XTAL1',
        '5': 'BUS_CS1', '6': 'MOSI', '7': 'MISO', '8': 'SCK',
        '15': 'PIXELS', '16': 'BUS_IRQ', '18': 'VS', '19': 'SYNC', '20': 'BLANK', '21': 'BUS_GPIO1',
        '24': 'LATCH', '25': 'MODE',
        **{str(40 - i): ATTR[i] for i in range(8)}},
        'Video CPU, in a socket: 20 MHz, 16 KB RAM holds the 6912-byte picture'),
    Part('Y1', 'Device:Crystal', '20MHz', 'Crystal:Crystal_HC49-4H_Vertical', (100, 120, 90), None,
         {'1': 'XTAL1', '2': 'XTAL2'}, '20 MHz, low-profile HC49/4H: 10 MHz pixels on VGA, 5 on a TV'),
    # The VGA / TV switch: the middle pin to PC3, pulled up inside the chip. To the TV side it
    # joins the middle pin to GND.
    Part('SW1', 'Switch:SW_SPDT_312', 'VGA / TV', 'Button_Switch_THT:SW_Slide-03_Wuerth-WS-SLTV_10x2.5x6.4_P2.54mm',
         (118, 160, 0), None, {'1': 'MODE', '2': 'GND'},
         'Slide switch, vertical, 10 x 2.5 mm (Wurth 450301014042): VGA monitor or a TV\'s RGB input',
         '450301014042'),
    C('C1', '22p', 'XTAL1', 'GND', (100, 98)),
    C('C2', '22p', 'XTAL2', 'GND', (100, 145)),
    C('C3', '100n', '+5V', 'GND', (100, 55), 'Decoupling at VCC'),
    C('C4', '100n', '+5V', 'GND', (100, 68), 'Decoupling at AVCC'),
    Part('C7', 'Device:C', '10u', 'Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P2.50mm', (100, 40, 90), None,
         {'1': '+5V', '2': 'GND'}, '10 uF 16 V radial ceramic, at most 6 mm tall (a TDK FG series part, or any 10 uF 16 V X5R or X7R radial MLCC): fits under the sound card',
         ),

    # ------------------------------------------------------- colour latch and mux
    Part('U2', '74xx:74LS574', '74HC574', DIP % (20, '7.62'), (205, 57, 0), None, {
        '1': 'GND', '10': 'GND', '20': '+5V', '11': 'LATCH',
        **{str(2 + i): ATTR[i] for i in range(8)},
        **{str(19 - i): (INK + PAPER_)[i] for i in range(8)}},
        "Holds the cell's colours: ink in Q0-Q3, paper in Q4-Q7 (blue, green, red, intensity)"),
    Part('U3', '74xx:74LS157', '74HC157', DIP % (16, '7.62'), (262, 57, 0), None, {
        '8': 'GND', '16': '+5V', '1': 'PIXELS', '15': 'BLANK',
        '3': 'INK_B', '2': 'PAPER_B', '4': 'B_OUT',
        '6': 'INK_G', '5': 'PAPER_G', '7': 'G_OUT',
        '10': 'INK_R', '11': 'PAPER_R', '9': 'R_OUT',
        '13': 'INK_I', '14': 'PAPER_I', '12': 'I_OUT'},
        'Ink colour while the pixel is 1, paper while 0; all off (black) while BLANK is high'),
    C('C5', '100n', '+5V', 'GND', (262, 96), 'Decoupling at U3'),
    C('C6', '100n', '+5V', 'GND', (205, 96), 'Decoupling at U2'),

    # ---------------------------------------------------------- colour DAC and output
    # Into a 75 ohm input: colour bit alone 0.47 V, with intensity 0.72 V, intensity alone 0.25 V
    R('R1', '680', 'R_OUT', 'RED', (200, 124), 'Red, 1%'),
    R('R2', '680', 'G_OUT', 'GREEN', (200, 132), 'Green, 1%'),
    R('R3', '680', 'B_OUT', 'BLUE', (200, 140), 'Blue, 1%'),
    R('R4', '1k3', 'I_OUT', 'RED', (230, 124), 'Intensity into red, 1%'),
    R('R5', '1k3', 'I_OUT', 'GREEN', (230, 132), 'Intensity into green, 1%'),
    R('R6', '1k3', 'I_OUT', 'BLUE', (230, 140), 'Intensity into blue, 1%'),
    # The syncs at 5 V, as a VGA card's: a monitor's sync inputs take TTL levels. A SCART lead
    # adds its own 470 ohms in the sync wire (see README).
    R('R7', '100', 'SYNC', 'HSYNC', (200, 148), 'Horizontal sync (VGA) or composite sync (TV)'),
    R('R10', '100', 'VS', 'VSYNC', (230, 148), 'Vertical sync (VGA only)'),
    R('R8', '220', '+5V', 'RGB_SEL', (200, 156), 'Pin 9: for a SCART lead\'s pin 16 (RGB select), about 1.3 V into 75 ohms'),
    Part('J2', 'Connector:DE15_Socket_HighDensity_MountingHoles', 'VGA',
         'Connector_Dsub:DSUB-15-HD_Socket_Horizontal_P2.29x1.90mm_EdgePinOffset3.03mm_Housed_MountingHolesOffset4.94mm',
         (268, 134, 0), None, {'1': 'RED', '2': 'GREEN', '3': 'BLUE', '5': 'GND', '6': 'GND', '7': 'GND', '8': 'GND',
                               '9': 'RGB_SEL', '10': 'GND', '13': 'HSYNC', '14': 'VSYNC', '0': 'GND'},
         'DE-15 HD female (VGA), right angle, through-hole, 4-40 posts: a VGA monitor, or a SCART lead (see README)'),

    # ---------------------------------------------------------------- posts
    *[Part('H%d' % i, 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (118 + 12 * i, 163, 0),
           None, {}, 'To an 11 mm post on the main board') for i in range(1, 5)],
]

BLOCKS = [
    (12, 15, 80, 95, 'SYSTEM BUS', 'From the main board, socket underneath'),
    (12, 100, 80, 172, 'RESET AND ISP', "The card's own programming header"),
    (85, 15, 175, 172, 'VIDEO CPU', 'ATmega1284P at 20 MHz: picture in RAM, pixels out of USART0'),
    (185, 15, 287, 103, 'COLOUR', 'Cell colours latched in U2, picked by the pixel in U3'),
    (185, 108, 287, 162, 'VGA OUT', 'Resistor DAC, syncs and RGB select to the VGA socket'),
]
STUBS = {}
GLOBAL_POWER = {'J2'}          # the socket's pins are too close together for power symbols
POWER_NETS = {'+5V': 'power:+5V', 'GND': 'power:GND'}
WIDE_NETS = {'+5V', 'GND'}
# The VGA socket's pins are 2.29 mm apart in rows 1.9 mm apart: to get tracks out of its back
# row (HSYNC, VSYNC), its pads are 1.4 mm (a 0.2 mm ring round the 1 mm hole) and the tracks
# into it 0.2 mm, 0.15 mm from other copper. 'J2' here: its unused pins too.
FINE_NETS = {'RED', 'GREEN', 'BLUE', 'HSYNC', 'VSYNC', 'RGB_SEL', 'J2'}
PAD_SIZE = {'J2': 1.4}

# ----------------------------------------------------------------- the card's layout
# Card x 0-72, y 0-42 (back edge y = 0), on the main board at (78, 1). Under it the main board
# has its ISP header (9.1 mm tall) at card x 31.4-52.8, back edge; so the VGA socket's board
# locks (5.4 mm below the card) sit either side of it: over the user port (2.5 mm) and in the
# gap before the bus header. (The DE-15 HD has the DE-9's shell, flange and lock spacing.) The
# CPU's port A lines up with U2's inputs, pin for pin. The switch is in the strip between the
# socket and the CPU, under the expansion hatch.
PLACE = {
    'J1': (58, 7, 0),                      # pin 1 over J10 pin 1 (main board 136, 8); underside
    'J2': (37.285, 5.1, 180),              # centred at x 41.6; flange 2.1 mm past the back edge, at the case wall
    'U1': (52.26, 11.98, 270),             # pin 1 back right
    'SW1': (42.8, 8.9, 0),                 # TV to the left, VGA to the right
    'R10': (28.5, 8.9, 0),
    'Y1': (11, 5.2, 0), 'C1': (20.7, 8.8, 90), 'C2': (20.7, 4.0, 90), 'C3': (23.9, 8.8, 90),
    'U3': (21.5, 30.3, 270), 'U2': (55.6, 30.3, 270),
    'C4': (25.2, 30.0, 0), 'C5': (24.6, 33.2, 0),
    'C7': (66.6, 11.2, 90),
    # the strip right of the bus socket: two columns, rows 3.7 mm apart so each part's label fits above it
    'R1': (62.9, 15.0, 0), 'R4': (67.6, 15.0, 0),
    'R2': (62.9, 18.7, 0), 'R5': (67.6, 18.7, 0),
    'R3': (62.9, 22.4, 0), 'R6': (67.6, 22.4, 0),
    'R7': (62.9, 26.1, 0), 'R8': (67.6, 26.1, 0),
    'C6': (62.9, 29.8, 0), 'R9': (67.6, 29.8, 0),
    'D1': (70.14, 33.5, 180),
    'J3': (59.5, 35.0, 0),                 # front right: a USBasp plugs in from above, through the hatch
    'H1': (3.5, 3.5, 0), 'H2': (68.5, 3.5, 0), 'H3': (27.5, 38.5, 0), 'H4': (68.5, 38.5, 0),
}
FLIP = {'J1'}
REF_AT = {'U1': (7.62, 24.13), 'U2': (3.81, 11.43), 'U3': (3.81, 8.89),
          'C1': (1.25, 1.6), 'C2': (1.25, 1.6), 'C3': (1.25, 1.6),     # (before rotation) to their right
          'C4': (4.8, 0), 'C5': (4.8, 0), 'J3': (6.0, 2.54), 'R10': (5.0, 0),
          'J2': (-17.215, -3.8)}   # (turned with it) right of the switch
REF_SIZE = 0.8
# Screws in the card's holes, into the posts under it (models in ../../3d, from tools/gen_3d.py)
MODEL_DIR = '${KIPRJMOD}/../../3d/'
EXTRA_MODELS = {h: [('M3_Screw_Card', (0, 0, 0))] for h in ('H1', 'H2', 'H3', 'H4')}
EXTRA_MODELS['J1'] = [('PinSocket_2x10_Stacking_Pins', (0, 0, 0))]     # the stacking header's pins out of the top
EXTRA_MODELS['SW1'] = [('SW_Slide-03_Wuerth-WS-SLTV_10x2.5x6.4_P2.54mm', (0, 0, 0))]   # KiCad has none (gen_3d.py)
REPLACE_MODELS = set()
CHIP_MODELS = {DIP % (40, '15.24'): ('DIP-40_W15.24mm', 3.2), DIP % (20, '7.62'): ('DIP-20_W7.62mm', 3.2),
               DIP % (16, '7.62'): ('DIP-16_W7.62mm', 3.2)}
CAPTIONS = [
    ('ISP', 61.0, 32.4, 0.8, 'F.SilkS'),
    ('TV', 36.3, 8.9, 0.8, 'F.SilkS'), ('VGA', 49.6, 8.9, 0.8, 'F.SilkS'),
    ('AVR BASIC COMPUTER', 28, 16, 1.5, 'B.SilkS'),
    ('COLOUR VIDEO CARD  REV 1.0', 28, 19, 1.2, 'B.SilkS'),
    ('J1 GOES ON THIS SIDE', 28, 22, 1.0, 'B.SilkS'),
]
# The card's power comes in on the bus socket, a passive pin, so both rails get a PWR_FLAG for ERC
PWR_FLAGS = [('+5V', 22, 84), ('GND', 32, 84)]
