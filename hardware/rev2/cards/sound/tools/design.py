"""AVR BASIC Computer sound card: every part, its pins' nets, and where it goes.

It is drawn and laid out by rev 2's own generators (hardware/rev2/tools), pointed here:
    DESIGN=cards/sound/tools python tools/gen_sch.py
build.sh in this folder runs every step.

How it works: an ATmega328P at 20 MHz makes four voices (square, triangle, saw or noise, each
with its own envelope and a queue of notes) and mixes them into one 8-bit sample 19531 times
a second. Timer 0 turns each sample into a 78 kHz PWM wave on PD6; R2/C6 and R3/C7 smooth it
(two 16 kHz low-pass stages) onto BUS_AUDIO, which the main board mixes into its LM386 through
R15 (100k). The card also plays tunes from text (PLAY's MML) on its own.

The main computer talks to it over the system bus as an SPI slave on BUS_CS2; BUS_GPIO2 goes
back high while the card has room for more bytes. As on the colour card, the card's own ISP
header programs it and D1 holds the main CPU in reset meanwhile.

It stacks on the colour video card: that card's bus socket is a stacking header whose long
pins come up through it, and this card's socket J1, underneath, plugs onto them. J1 is a 2x9
on the bus's pins 3-20; the bus's pins 1 and 2 (+5 V and GND, which 17-20 carry as well) are
left out, beside the colour card's VGA socket. The back edge is cut away over that socket and
the VGA / TV switch, which stay reachable from above. With the colour card left out, the card
plugs straight onto J10 on 11 mm posts, as the colour card would (see README).

Positions: sch = (x, y, rotation) in mm on an A4 sheet; pcb = (x, y, rotation) in mm from the
card's back left corner seen from above, with the back edge at the top: the same 72 x 42 mm as
the colour card, its holes over the colour card's.
"""

TITLE = 'AVR BASIC Computer sound card'
REV = '1.0 draft'
DATE = '2026-12-30'
PROJECT = 'SOUND_CARD'
UUID_NS = '5a1c0de0-0000-4000-8000-00000c050a0d'
PAPER = 'A4'
COMMENTS = ['Four voices, envelopes and PLAY tunes: an ATmega328P mixing at 19.5 kHz',
            'Expansion card for rev 2: stacks on the colour video card, or plugs onto J10']
COMPANY = 'All through-hole, all AVR'
BOARD_W, BOARD_H = 72.0, 42.0
CORNER = 2.0
CARD_OUTLINE = None             # this is the card: no card outline on it
OWN = None                      # no footprints of its own

# Everything on top is low: the card sits under the case's sloping top. Resistors and the diode
# lie flat; the CPU is soldered in without a socket (its ISP header reprograms it).
R_AX = 'Resistor_THT:R_Axial_DIN0204_L3.6mm_D1.6mm_P5.08mm_Horizontal'
C_SMALL = 'Capacitor_THT:C_Disc_D3.0mm_W1.6mm_P2.50mm'


class Part:
    def __init__(self, ref, lib, value, fp, sch, pcb, pins, desc='', mpn=''):
        self.ref, self.lib, self.value, self.fp = ref, lib, value, fp
        self.sch, self.pcb, self.pins, self.desc, self.mpn = sch, pcb, pins, desc, mpn


def R(ref, value, a, b, sch, desc=''):
    return Part(ref, 'Device:R', value, R_AX, (sch[0], sch[1], 90), None, {'1': a, '2': b}, desc)


def C(ref, value, a, b, sch, desc=''):
    return Part(ref, 'Device:C', value, C_SMALL, (sch[0], sch[1], 90), None, {'1': a, '2': b}, desc)


# J1's pin n is the bus's pin n + 2
BUS = {3: 'MOSI', 4: 'MISO', 5: 'SCK', 6: 'GND', 8: 'BUS_CS2', 10: 'RESET', 13: 'BUS_AUDIO', 14: 'GND',
       16: 'BUS_GPIO2', 17: '+5V', 18: 'GND', 19: '+5V', 20: 'GND'}

PARTS = [
    # ------------------------------------------------------------- system bus
    # On the underside, mirrored, so it lands pin for pin on the colour card's stacking header
    # (or on J10). Bus pins 7 (BUS_CS1), 9 (BUS_IRQ), 11-12 (I2C) and 15 (BUS_GPIO1) pass by.
    Part('J1', 'Connector_Generic:Conn_02x09_Odd_Even', 'SYSTEM BUS 3-20',
         'Connector_PinSocket_2.54mm:PinSocket_2x09_P2.54mm_Vertical', (45, 60, 0), None,
         {str(n - 2): net for n, net in BUS.items()},
         "2x9 female socket, 8.5 mm tall, fitted on the UNDERSIDE: the bus's pins 3-20"),

    # ------------------------------------------------------- reset and ISP
    R('R1', '10k', '+5V', 'CARD_RST', (50, 118), 'Card reset pull-up'),
    Part('D1', 'Diode:1N4148', '1N4148', 'Diode_THT:D_DO-35_SOD27_P7.62mm_Horizontal',
         (50, 132, 0), None, {'1': 'CARD_RST', '2': 'RESET'},
         'Programming the card (CARD_RST low) also holds the main CPU in reset; a main reset leaves the card running'),
    Part('J2', 'Connector:AVR-ISP-6', 'ISP', 'Connector_PinHeader_2.54mm:PinHeader_2x03_P2.54mm_Vertical',
         (35, 155, 0), None, {'1': 'MISO', '2': '+5V', '3': 'SCK', '4': 'MOSI', '5': 'CARD_RST', '6': 'GND'},
         "The card's own ISP header, for a USBasp: flashes the sound firmware and sets the fuses"),

    # ---------------------------------------------------------------- CPU
    Part('U1', 'MCU_Microchip_ATmega:ATmega328P-P', 'ATmega328P-PU', 'Package_DIP:DIP-28_W7.62mm',
         (140, 92, 0), None, {
             '7': '+5V', '20': '+5V', '8': 'GND', '22': 'GND', '1': 'CARD_RST', '9': 'XTAL1', '10': 'XTAL2',
             '16': 'BUS_CS2', '17': 'MOSI', '18': 'MISO', '19': 'SCK', '12': 'PWM', '13': 'BUS_GPIO2'},
         'Sound CPU, soldered in (no socket, to keep the card low): 20 MHz; fuses lfuse F7, hfuse D9, efuse FD'),
    Part('Y1', 'Device:Crystal', '20MHz', 'Crystal:Crystal_HC49-4H_Vertical', (100, 120, 90), None,
         {'1': 'XTAL1', '2': 'XTAL2'}, '20 MHz, low-profile HC49/4H'),
    C('C4', '22p', 'XTAL1', 'GND', (100, 98)),
    C('C5', '22p', 'XTAL2', 'GND', (100, 145)),
    C('C1', '100n', '+5V', 'GND', (100, 55), 'Decoupling at VCC'),
    C('C2', '100n', '+5V', 'GND', (100, 68), 'Decoupling at AVCC'),
    Part('C3', 'Device:C', '10u', 'Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P2.50mm', (100, 40, 90), None,
         {'1': '+5V', '2': 'GND'}, '10 uF 16 V radial ceramic, at most 6 mm tall (a TDK FG series part, or any 10 uF 16 V X5R or X7R radial MLCC)',
         ),

    # ---------------------------------------------------------- the output filter
    R('R2', '1k', 'PWM', 'AUD1', (215, 70), 'First low-pass stage, 16 kHz'),
    C('C6', '10n', 'AUD1', 'GND', (230, 85), 'First low-pass stage'),
    R('R3', '1k', 'AUD1', 'BUS_AUDIO', (245, 70), 'Second low-pass stage, 16 kHz'),
    C('C7', '10n', 'BUS_AUDIO', 'GND', (270, 85), 'Second low-pass stage; then the main board\'s R15 (100k) and C12'),

    # ---------------------------------------------------------------- posts
    *[Part('H%d' % i, 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (205 + 12 * i, 163, 0),
           None, {}, 'To a 12 mm M3 male-female standoff in the colour card\'s hole') for i in range(1, 5)],
]

BLOCKS = [
    (12, 15, 80, 95, 'SYSTEM BUS', "The bus's pins 3-20, socket underneath"),
    (12, 100, 80, 172, 'RESET AND ISP', "The card's own programming header"),
    (85, 15, 192, 172, 'SOUND CPU', 'ATmega328P at 20 MHz: four voices, mixed to PWM on PD6'),
    (197, 15, 287, 110, 'OUTPUT', 'Two RC low-pass stages, PWM to BUS_AUDIO'),
    (197, 115, 287, 172, 'POSTS', 'Over the colour card\'s holes'),
]
STUBS = {}
GLOBAL_POWER = set()
POWER_NETS = {'+5V': 'power:+5V', 'GND': 'power:GND'}
WIDE_NETS = {'+5V', 'GND'}

# ----------------------------------------------------------------- the card's layout
# Card x 0-72, y 0-42 (back edge y = 0), over the colour card, which is on the main board at
# (78, 1). The outline is cut back over the colour card's VGA socket (its shell comes up 12.5 mm,
# higher than this card's underside) and its VGA / TV switch. The case's top slopes down to the
# front, so the taller parts (the CPU, the crystal, the ceramic capacitors) are kept to the back
# 29 mm; the front strip has the resistors, the diode and the screws.
NOTCH = (25.2, 55.6, 12.5)        # x0, x1, depth: over the VGA socket and the switch
OUTLINE = [(0, 0), (NOTCH[0], 0), (NOTCH[0], NOTCH[2]), (NOTCH[1], NOTCH[2]), (NOTCH[1], 0),
           (BOARD_W, 0), (BOARD_W, BOARD_H), (0, BOARD_H)]
PLACE = {
    'J1': (58, 9.54, 0),                   # pin 1 over bus pin 3 (the colour card's J1 pin 1 is at (58, 7)); underside
    'U1': (20, 21.9, 90),                  # pin 1 front left; the SPI pins back right, towards J1
    'Y1': (39.2, 26.6, 0), 'C4': (34.4, 27.9, 90), 'C5': (49.0, 27.9, 90),
    'C1': (29.6, 25.6, 0), 'C2': (13.2, 14.3, 0), 'C3': (64.6, 12.4, 0),   # (the tallest, so at the back)
    'J2': (10, 5.5, 0),                    # back left, beside the notch: a USBasp plugs in from above
    'R1': (4.2, 16.0, 270), 'D1': (7.2, 17.5, 270),
    'R2': (52.6, 24.3, 270), 'C6': (55.2, 24.6, 270),
    'R3': (64.0, 18.0, 0), 'C7': (64.6, 22.4, 0),
    'H1': (3.5, 3.5, 0), 'H2': (68.5, 3.5, 0), 'H3': (27.5, 38.5, 0), 'H4': (68.5, 38.5, 0),
}
FLIP = {'J1'}
REF_AT = {'U1': (3.81, 16.51), 'J2': (6.0, 2.54), 'D1': (3.81, 0),
          'C4': (-1.6, 0), 'C5': (-1.6, 0), 'C6': (4.1, 0), 'C2': (1.25, 1.7)}   # (before rotation)
REF_AT.update({r: (2.54, 0) for r in ('R1', 'R2', 'R3')})                          # resistors: on the body
REF_SIZE = 0.8
# Screws in the card's holes, into 12 mm male-female standoffs, which screw into the colour
# card's posts through its holes (models in ../../3d, from tools/gen_3d.py)
MODEL_DIR = '${KIPRJMOD}/../../3d/'
EXTRA_MODELS = {h: [('M3_Screw_Card', (0, 0, 0)), ('M3_Standoff_12mm_MF', (0, 0, 0))] for h in ('H1', 'H2', 'H3', 'H4')}
REPLACE_MODELS = set()
CHIP_MODELS = {}
CAPTIONS = [
    ('ISP', 11.3, 1.6, 0.8, 'F.SilkS'),
    ('SOUND CARD', 46.0, 36.0, 1.5, 'F.SilkS'), ('REV 1.0  4 VOICES', 46.0, 38.6, 0.9, 'F.SilkS'),
    ('AVR BASIC COMPUTER', 42, 32, 1.5, 'B.SilkS'),
    ('SOUND CARD  REV 1.0', 42, 35, 1.2, 'B.SilkS'),
    ('J1 GOES ON THIS SIDE', 42, 38, 1.0, 'B.SilkS'),
]
# The card's power comes in on the bus socket, a passive pin, so both rails get a PWR_FLAG for ERC
PWR_FLAGS = [('+5V', 22, 84), ('GND', 32, 84)]
