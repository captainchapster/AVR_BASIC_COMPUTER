"""AVR BASIC Computer rev 2: every part, its pins' nets, and where it goes.

gen_sch.py draws the schematic from this and gen_pcb.py lays out the board,
so the two always agree. A pin missing from a part's pins is left unconnected
(the schematic marks it). Positions: sch = (x, y, rotation) in mm on the A3
sheet; pcb = (x, y, rotation) in mm from the board's top-left corner, with
the back edge (where the cables plug in) at the top.

Rev 2 keeps every pin the firmware uses where rev 1 had it, so it runs
today's firmware unchanged:
  video PD4 (pixels) + PD5 (sync), sound PD7, keyboard PD0 (data) + PB0
  (clock, USART0 in synchronous mode), storage SPI PB4-PB7 with CS on PB4,
  MEM_SELECT jumper on PD1.
The new parts use pins nothing uses yet: USART1 (PD2/PD3) for the PC serial
link, I2C (PC0/PC1) for the clock chip, PA0-PA6 for the joystick (readable
from BASIC today as pins 24-30), PB1-PB3 for the expansion bus.

The sound chip U5 (an ATmega328P with its own firmware, hardware/rev2/sound) is on the
SPI with BUS_CS2 (PB3) as its select and BUS_GPIO2 (PC3) as its ready line, the same
lines the system bus carries, so a card must leave those two alone.
"""

TITLE = 'AVR BASIC Computer'
REV = '2.0 draft'
DATE = '2026-12-30'
BOARD_W, BOARD_H = 160.0, 100.0
COMMENTS = ['Runs the current firmware unchanged: every rev 1 pin is where it was',
            'New: sound chip, LM386 speaker amp, DS1307 clock, joystick, FTDI serial, system bus']

# Footprints used more than once
R_AX = 'Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal'
C_DISC = 'Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P5.00mm'
C_FILM = 'Capacitor_THT:C_Rect_L7.2mm_W3.5mm_P5.00mm_FKS2_FKP2_MKS2_MKP2'
DIP = 'Package_DIP:DIP-%d_W%smm_Socket'
CP_5 = 'Capacitor_THT:CP_Radial_D5.0mm_P2.00mm'
CP_63 = 'Capacitor_THT:CP_Radial_D6.3mm_P2.50mm'
OWN = 'AVR_BASIC_COMPUTER'        # the project's own footprint library (hardware/rev2/AVR_BASIC_COMPUTER.pretty)


class Part:
    def __init__(self, ref, lib, value, fp, sch, pcb, pins, desc='', mpn=''):
        self.ref, self.lib, self.value, self.fp = ref, lib, value, fp
        self.sch, self.pcb, self.pins, self.desc, self.mpn = sch, pcb, pins, desc, mpn


def R(ref, value, a, b, sch, pcb, desc=''):
    return Part(ref, 'Device:R', value, R_AX, (sch[0], sch[1], 90), pcb, {'1': a, '2': b}, desc)


def C(ref, value, a, b, sch, pcb, fp=C_DISC, desc=''):
    return Part(ref, 'Device:C', value, fp, (sch[0], sch[1], 90), pcb, {'1': a, '2': b}, desc)


def CP(ref, value, plus, minus, sch, pcb, fp=CP_5, desc=''):
    return Part(ref, 'Device:C_Polarized', value, fp, (sch[0], sch[1], 90), pcb, {'1': plus, '2': minus}, desc)


PARTS = [
    # ---------------------------------------------------------------- power
    # 9 V DC in (7.5-12 V works), reverse-polarity diode, power switch, 7805 to +5 V.
    # 9 V rather than 12 V nearly halves the heat in the 7805: 3.6 V across it instead of 6.6 V.
    Part('J1', 'Connector:Barrel_Jack_Switch', '9V DC', 'Connector_BarrelJack:BarrelJack_Horizontal',
         (25, 40, 0), (10, 9, 270), {'1': 'VJACK', '2': 'GND'}, 'DC power in, 2.1 mm centre positive'),
    Part('D1', 'Device:D_Schottky', '1N5819', 'Diode_THT:D_DO-41_SOD81_P10.16mm_Horizontal',
         (60, 37.46, 180), (24, 24, 0), {'1': 'VSW', '2': 'VJACK'}, 'Reverse polarity protection'),
    Part('SW2', 'Switch:SW_SPDT', 'POWER', 'Button_Switch_THT:SW_Slide_SPDT_Angled_CK_OS102011MA1Q',
         (88, 40, 0), (29, 3, 0), {'1': 'VIN', '2': 'VSW'}, 'Power switch'),
    Part('U2', 'Regulator_Linear:L7805', 'L7805', OWN + ':TO-220-3_Horizontal_TabDown_HeatPad',
         (122, 40, 0), (15, 30, 0), {'1': 'VIN', '2': 'GND', '3': '+5V'},
         '5 V 1.5 A regulator, lying flat, its tab bolted (M3) to a ground pad that spreads the heat'),
    C('C6', '330n', 'VIN', 'GND', (85, 58), (10, 38)),
    CP('C9', '100u 25V', 'VIN', 'GND', (85, 68), (10, 46), CP_63),
    C('C7', '100n', '+5V', 'GND', (117, 58), (24, 38)),
    CP('C8', '100u', '+5V', 'GND', (117, 68), (24, 46), CP_63),
    R('R2', '1k', '+5V', 'PWR_LED', (25, 60), (126, 90)),
    Part('D2', 'Device:LED', 'POWER', 'LED_THT:LED_D3.0mm',
         (55, 60, 180), (150, 94, 0), {'1': 'GND', '2': 'PWR_LED'}, 'Power LED, green'),

    # ------------------------------------------------------------------ CPU
    Part('U1', 'MCU_Microchip_ATmega:ATmega1284P-P', 'ATmega1284P-PU', 'Package_DIP:DIP-40_W15.24mm_Socket',
         (215, 95, 0), (100, 47, 270), {
             '10': '+5V', '30': '+5V', '11': 'GND', '31': 'GND', '9': 'RESET', '12': 'XTAL2', '13': 'XTAL1', '32': 'AREF',
             '1': 'KBD_CLK', '2': 'BUS_CS1', '3': 'BUS_IRQ', '4': 'BUS_CS2', '5': 'STORE_CS', '6': 'MOSI', '7': 'MISO', '8': 'SCK',
             '14': 'KBD_DATA', '15': 'MEM_SEL', '16': 'RXD1', '17': 'TXD1', '18': 'VID_PIX', '19': 'VID_SYNC',
             '20': 'BUS_GPIO1', '21': 'SOUND',
             '22': 'SCL', '23': 'SDA', '24': 'RTC_SQW', '25': 'BUS_GPIO2', '26': 'USER_PC4', '27': 'USER_PC5',
             '28': 'USER_PC6', '29': 'USER_PC7',
             '40': 'JOY_UP', '39': 'JOY_DOWN', '38': 'JOY_LEFT', '37': 'JOY_RIGHT', '36': 'JOY_FIRE',
             '35': 'JOY_FIRE2', '34': 'JOY_PIN5', '33': 'USER_PA7'}, 'CPU: runs BASIC, in a socket'),
    Part('Y1', 'Device:Crystal', '16MHz', 'Crystal:Crystal_HC49-U_Vertical',
         (182, 125, 90), (106, 64, 0), {'1': 'XTAL1', '2': 'XTAL2'}, 'CPU clock; 20 MHz once the video timing is reworked'),
    C('C1', '22p', 'XTAL1', 'GND', (165, 118), (102, 71)),
    C('C2', '22p', 'XTAL2', 'GND', (165, 132), (112, 71)),
    C('C3', '100n', '+5V', 'GND', (165, 50), (88, 64), desc='Decoupling at VCC'),
    C('C4', '100n', '+5V', 'GND', (165, 60), (88, 30), desc='Decoupling at AVCC'),
    C('C5', '100n', 'AREF', 'GND', (165, 145), (80, 30)),
    R('R1', '10k', 'RESET', '+5V', (165, 78), (118, 64)),
    Part('SW1', 'Switch:SW_Push', 'RESET', 'Button_Switch_THT:SW_PUSH_6mm',
         (165, 90, 0), (134, 90, 0), {'1': 'RESET', '2': 'GND'}, 'Reset button'),

    # ---------------------------------------------------------------- video
    # TVout's two-resistor composite DAC, as on rev 1
    R('R3', '470', 'VID_PIX', 'VIDEO', (30, 100), (60, 16)),
    R('R4', '1k', 'VID_SYNC', 'VIDEO', (30, 110), (60, 21)),
    Part('J2', 'Connector:Conn_Coaxial', 'VIDEO', OWN + ':RCA_Jack_RightAngle',
         (75, 105, 0), (71, 6, 0), {'1': 'VIDEO', '2': 'GND'}, 'Composite video out (PAL), RCA'),

    # ------------------------------------------------------------- keyboard
    Part('J3', 'Connector:Mini-DIN-6', 'KEYBOARD', OWN + ':MiniDIN-6_Female_RightAngle',
         (80, 147, 0), (46, 8, 0), {'1': 'KBD_DATA', '3': 'GND', '4': '+5V', '5': 'KBD_CLK'}, 'PS/2 keyboard'),
    R('R5', '4k7', '+5V', 'KBD_DATA', (30, 142), (46, 22)),
    R('R6', '4k7', '+5V', 'KBD_CLK', (30, 152), (46, 27)),

    # -------------------------------------------------------------- storage
    # Same 6-pin socket and order as rev 1, so the existing memory cards fit
    Part('J5', 'Connector_Generic:Conn_01x06', 'STORAGE', 'Connector_PinSocket_2.54mm:PinSocket_1x06_P2.54mm_Horizontal',
         (80, 187, 0), (104, 95, 90), {'1': '+5V', '2': 'MOSI', '3': 'GND', '4': 'MISO', '5': 'STORE_CS', '6': 'SCK'},
         'Memory card / SD module socket, pin order as rev 1'),
    Part('SW3', 'Switch:SW_SPDT', 'MEM_SELECT', 'Button_Switch_THT:SW_Slide_SPDT_Angled_CK_OS102011MA1Q',
         (80, 206, 0), (86, 96, 0), {'1': '+5V', '2': 'MEM_SEL', '3': 'GND'},
         'Slide switch at the front edge: CARD (+5 V) or INT (ground), read on PD1 (pin 9)'),
    R('R13', '10k', '+5V', 'STORE_CS', (30, 184), (116, 82), desc='Keeps the card deselected while the CPU starts'),

    # -------------------------------------------------------------- PC link
    Part('J7', 'Connector_Generic:Conn_01x06', 'FTDI SERIAL', 'Connector_PinHeader_2.54mm:PinHeader_1x06_P2.54mm_Horizontal',
         (80, 243, 0), (3, 52, 0), {'1': 'GND', '2': 'GND', '4': 'RXD1', '5': 'TXD1', '6': 'DTR'},
         'Serial to the PC through a 5 V FTDI cable (USB chip in the cable). Pin 3 (VCC) is left open'),
    C('C10', '100n', 'DTR', 'RESET', (30, 258), (12, 70), desc='Auto-reset for a serial bootloader'),
    Part('J8', 'Connector:AVR-ISP-10', 'ISP', 'Connector_IDC:IDC-Header_2x05_P2.54mm_Horizontal',
         (110, 262, 0), (124, 14, 0), {'1': 'MOSI', '2': '+5V', '4': 'GND', '5': 'RESET', '6': 'GND', '7': 'SCK',
                                       '8': 'GND', '9': 'MISO', '10': 'GND'}, 'USBasp programming header, as rev 1'),

    # ---------------------------------------------------------------- sound
    # PD7's square wave, the sound chip and a card's sound from the bus, mixed and
    # softened by a low-pass filter; volume knob, LM386 to a speaker
    R('R14', '100k', 'AUDIO_MIX', 'SOUND', (297, 32), (36, 63)),
    R('R15', '100k', 'AUDIO_MIX', 'BUS_AUDIO', (297, 42), (36, 68)),
    R('R26', '100k', 'AUDIO_MIX', 'SND_AUD', (297, 52), None, 'The sound chip into the mixer'),
    R('R25', '1k', 'SND_AUD', 'SND_PWM', (297, 67), None, "Smooths the sound chip's 78 kHz PWM: 16 kHz low-pass with C23"),
    C('C23', '10n', 'SND_AUD', 'GND', (297, 82), None),
    C('C12', '1n', 'AUDIO_MIX', 'GND', (328, 55), (36, 73), desc='Low-pass filter, takes the edge off the square wave'),
    C('C13', '1u', 'AUDIO_MIX', 'VOL_TOP', (334, 32), (36, 79), C_FILM),
    Part('RV1', 'Device:R_Potentiometer', '10k log', 'Potentiometer_THT:Potentiometer_Alps_RK09K_Single_Horizontal',
         (352, 45, 0), (16, 88, 270), {'1': 'VOL_TOP', '2': 'AMP_IN', '3': 'GND'}, 'Volume knob at the front edge'),
    Part('U4', 'Amplifier_Audio:LM386', 'LM386N-1', 'Package_DIP:DIP-8_W7.62mm_Socket',
         (385, 48, 0), (24, 60, 270), {'2': 'GND', '3': 'AMP_IN', '4': 'GND', '5': 'AMP_OUT', '6': '+5V', '7': 'AMP_BYP'},
         'Audio amplifier, gain 20'),
    CP('C14', '10u', 'AMP_BYP', 'GND', (380, 70), (20, 72)),
    C('C17', '100n', '+5V', 'GND', (330, 72), (28, 72)),
    CP('C18', '100u', '+5V', 'GND', (330, 82), (44, 88), CP_63),
    CP('C15', '220u', 'AMP_OUT', 'SPK', (395, 20), (24, 82), CP_63, 'Output coupling'),
    R('R16', '10', 'AMP_OUT', 'ZOBEL', (395, 65), (50, 63), 'Zobel network, keeps the LM386 stable'),
    C('C16', '47n', 'ZOBEL', 'GND', (395, 75), (50, 72)),
    Part('J9', 'Connector_Generic:Conn_01x02', 'SPEAKER', 'Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical',
         (398, 88, 0), (31, 94, 0), {'1': 'SPK', '2': 'GND'}, '8 ohm speaker, 0.5 W'),

    # ---------------------------------------------------------------- clock
    Part('U3', 'Timer_RTC:DS1307+', 'DS1307', 'Package_DIP:DIP-8_W7.62mm_Socket',
         (360, 128, 0), (64, 66, 270), {'1': 'RTC_X1', '2': 'RTC_X2', '3': 'VBAT', '4': 'GND', '5': 'SDA', '6': 'SCL',
                                        '7': 'RTC_SQW', '8': '+5V'}, 'Real-time clock, keeps time while off'),
    Part('Y2', 'Device:Crystal', '32.768kHz', 'Crystal:Crystal_C26-LF_D2.1mm_L6.5mm_Horizontal',
         (325, 128, 90), (63, 75, 90), {'1': 'RTC_X1', '2': 'RTC_X2'}, '12.5 pF watch crystal'),
    Part('BT1', 'Device:Battery_Cell', 'CR2032', 'Battery:BatteryHolder_Keystone_103_1x20mm',
         (395, 128, 0), (58, 86, 0), {'1': 'VBAT', '2': 'GND'}, 'Coin cell for the clock'),
    R('R7', '4k7', '+5V', 'SDA', (297, 113), (76, 60)),
    R('R8', '4k7', '+5V', 'SCL', (297, 121), (76, 65)),
    R('R9', '10k', '+5V', 'RTC_SQW', (297, 129), (76, 70)),
    C('C11', '100n', '+5V', 'GND', (297, 140), (76, 76)),

    # ------------------------------------------------------------- joystick
    # Atari-style DE-9: the pins pull up to +5 V and the stick pulls them to GND
    Part('J4', 'Connector:DE9_Pins_MountingHoles', 'JOYSTICK', 'Connector_Dsub:DSUB-9_Pins_Horizontal_P2.77x2.84mm_EdgePinOffset4.94mm_Housed_MountingHolesOffset4.94mm',
         (385, 182, 0), (154, 70, 90), {'1': 'JOY_UP', '2': 'JOY_DOWN', '3': 'JOY_LEFT', '4': 'JOY_RIGHT', '5': 'JOY_PIN5',
                                        '6': 'JOY_FIRE', '7': '+5V', '8': 'GND', '9': 'JOY_FIRE2', '0': 'GND'},
         'Atari-style joystick, DE-9 male'),
    # one 10k resistor each (a resistor network would be smaller, but these can't go in backwards)
    R('R17', '10k', '+5V', 'JOY_UP', (297, 172.72), (110, 58.0), 'Joystick pull-up'),
    R('R18', '10k', '+5V', 'JOY_DOWN', (297, 180.34), (110, 61.5), 'Joystick pull-up'),
    R('R19', '10k', '+5V', 'JOY_LEFT', (297, 187.96), (110, 65.0), 'Joystick pull-up'),
    R('R20', '10k', '+5V', 'JOY_RIGHT', (297, 195.58), (110, 68.5), 'Joystick pull-up'),
    R('R21', '10k', '+5V', 'JOY_FIRE', (337, 172.72), (110, 72.0), 'Joystick pull-up'),
    R('R22', '10k', '+5V', 'JOY_FIRE2', (337, 180.34), (110, 75.5), 'Joystick pull-up'),
    R('R23', '10k', '+5V', 'JOY_PIN5', (337, 187.96), (110, 79.0), 'Joystick pull-up'),

    # ------------------------------------------------------------ expansion
    # The system bus for the sound and video chips of the later stages:
    # SPI with two chip selects, an interrupt line, I2C, reset, audio back in
    Part('J10', 'Connector_Generic:Conn_02x10_Odd_Even', 'SYSTEM BUS', 'Connector_PinHeader_2.54mm:PinHeader_2x10_P2.54mm_Vertical',
         (345, 228, 0), (151, 24, 0), {
             '1': '+5V', '2': 'GND', '3': 'MOSI', '4': 'MISO', '5': 'SCK', '6': 'GND', '7': 'BUS_CS1', '8': 'BUS_CS2',
             '9': 'BUS_IRQ', '10': 'RESET', '11': 'SDA', '12': 'SCL', '13': 'BUS_AUDIO', '14': 'GND',
             '15': 'BUS_GPIO1', '16': 'BUS_GPIO2', '17': '+5V', '18': 'GND', '19': '+5V', '20': 'GND'},
         'Expansion bus for cards. BUS_CS2 and BUS_GPIO2 are the sound chip\'s: a card must not use them'),
    R('R10', '10k', '+5V', 'BUS_CS1', (292, 221), (138, 36)),
    R('R11', '10k', '+5V', 'BUS_CS2', (292, 231), (138, 41)),
    R('R12', '10k', '+5V', 'BUS_IRQ', (292, 241), (138, 46)),
    Part('J11', 'Connector_Generic:Conn_01x08', 'USER PORT', 'Connector_PinHeader_2.54mm:PinHeader_1x08_P2.54mm_Horizontal',
         (390, 228, 0), (88, 4, 90), {'1': '+5V', '2': 'USER_PA7', '3': 'USER_PC4', '4': 'USER_PC5', '5': 'USER_PC6',
                                       '6': 'USER_PC7', '7': 'GND', '8': 'GND'}, 'Spare pins for your own projects'),

    # ----------------------------------------------------------- sound chip
    # A second AVR, a slave on the SPI: four voices mixed into PWM on PD6. It has its own
    # ISP header J12; D3 holds the main CPU in reset while J12 is used, so only one chip is
    # ever on the SPI, and a main reset leaves the sound chip running.
    Part('U5', 'MCU_Microchip_ATmega:ATmega328P-P', 'ATmega328P-PU', DIP % (28, '7.62'), (230, 224, 0), None, {
        '7': '+5V', '20': '+5V', '8': 'GND', '22': 'GND', '1': 'SND_RST', '9': 'SND_X1', '10': 'SND_X2',
        '16': 'BUS_CS2', '17': 'MOSI', '18': 'MISO', '19': 'SCK', '12': 'SND_PWM', '13': 'BUS_GPIO2'},
        'Sound chip, in a socket: 20 MHz; fuses lfuse F7, hfuse D9, efuse FD (see hardware/rev2/sound)'),
    Part('Y3', 'Device:Crystal', '20MHz', 'Crystal:Crystal_HC49-4H_Vertical', (192, 218, 90), None,
         {'1': 'SND_X1', '2': 'SND_X2'}, '20 MHz, low-profile HC49/4H: it is under the expansion card'),
    C('C19', '22p', 'GND', 'SND_X1', (160, 224), None),
    C('C20', '22p', 'SND_X2', 'GND', (160, 238), None),
    C('C21', '100n', '+5V', 'GND', (160, 200), None, desc='Decoupling at VCC'),
    C('C22', '100n', '+5V', 'GND', (160, 212), None, desc='Decoupling at AVCC'),
    R('R24', '10k', '+5V', 'SND_RST', (160, 186), None, 'Sound chip reset pull-up'),
    Part('D3', 'Diode:1N4148', '1N4148', 'Diode_THT:D_DO-35_SOD27_P7.62mm_Horizontal',
         (192, 186, 180), None, {'1': 'SND_RST', '2': 'RESET'},
         'Programming the sound chip (SND_RST low) also holds the main CPU in reset'),
    Part('J12', 'Connector:AVR-ISP-6', 'SOUND ISP', 'Connector_PinHeader_2.54mm:PinHeader_2x03_P2.54mm_Vertical',
         (187, 255, 0), None, {'1': 'MISO', '2': '+5V', '3': 'SCK', '4': 'MOSI', '5': 'SND_RST', '6': 'GND'},
         "The sound chip's ISP header, for a USBasp: flashes its firmware once, at build time"),

    # ----------------------------------------------------------- mechanical
    Part('H1', 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (160, 280, 0), (4, 4, 0), {}),
    Part('H2', 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (172, 280, 0), (156, 4, 0), {}),
    Part('H3', 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (184, 280, 0), (4, 96, 0), {}),
    Part('H4', 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (196, 280, 0), (156, 96, 0), {}),
    Part('H5', 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (208, 280, 0), (0, 0, 0), {},
         'Post for the expansion card'),
    Part('H6', 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (220, 280, 0), (0, 0, 0), {},
         'Post for the expansion card'),
    Part('H7', 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (232, 280, 0), (0, 0, 0), {},
         'Post for the expansion card'),
    Part('H8', 'Mechanical:MountingHole', 'M3', 'MountingHole:MountingHole_3.2mm_M3', (244, 280, 0), (0, 0, 0), {},
         'Post for the expansion card'),
]

# Boxes and headings on the schematic: (x1, y1, x2, y2, title, note)
BLOCKS = [
    (12, 15, 140, 78, 'POWER', '9 V in (7.5-12 V), 5 V out'),
    (145, 15, 265, 160, 'CPU', 'ATmega1284P at 16 MHz, 16 KB RAM'),
    (12, 85, 140, 120, 'VIDEO', 'Composite PAL, as rev 1 (TVout)'),
    (12, 125, 140, 160, 'KEYBOARD', 'PS/2, USART0 in synchronous mode'),
    (12, 165, 140, 215, 'STORAGE', 'Memory card or SD module, as rev 1'),
    (12, 222, 140, 285, 'PC LINK', 'FTDI serial on USART1, ISP for flashing'),
    (275, 15, 407, 95, 'SOUND', 'PD7, the sound chip and bus audio mixed; volume, LM386'),
    (275, 98, 407, 150, 'CLOCK', 'DS1307 on I2C, coin cell backup'),
    (275, 155, 407, 202, 'JOYSTICK', 'Atari DE-9 on PA0-PA6 (BASIC pins 24-30)'),
    (275, 205, 407, 250, 'EXPANSION', 'System bus for the expansion cards; user port'),
    (145, 166, 265, 272, 'SOUND CHIP', 'ATmega328P at 20 MHz: four voices, PWM on PD6'),
]

# Longer wires for some pins, to clear the text beside them: (part, pin) -> mm
STUBS = {('U4', '7'): 7.62, ('U3', '3'): 7.62}
# Parts whose power pins get global labels instead of power symbols (pins too close together for symbols)
GLOBAL_POWER = {'J4'}

# Nets that are power rails: drawn with power symbols on the schematic, wider tracks on the board
POWER_NETS = {'+5V': 'power:+5V', 'GND': 'power:GND'}
WIDE_NETS = {'+5V', 'GND', 'VIN', 'VSW', 'VJACK', 'AMP_OUT', 'SPK'}
