# Rev 2 board: draft

A KiCad 9 design for the next AVR BASIC Computer board: Stage 1 of [the hardware roadmap](../../docs/HARDWARE_ROADMAP.md). It is a draft to look at and argue with. It has not been built: see the checks to make before ordering boards, at the end.

![Top](images/rev2_angle.png)

There is a case for it too, to 3D print: see [case/](case/README.md).

![The case](case/images/case_front.png)

Open `AVR_BASIC_COMPUTER_REV2.kicad_pro` in KiCad 9. When the board opens, press **B** to fill the ground pours. They are saved unfilled, because KiCad can only fill them from its editor.

## What's on it

**Same as rev 1, on the same pins, so today's firmware runs unchanged:**
- ATmega1284P at 16 MHz, in a socket.
- Composite video through the two TVout resistors on PA7 (pixels) and PD5 (sync), to an RCA jack. TVout's fast output puts the pixels on the top bit of port A, as on rev 1. (An earlier Rev 2 draft had them on PD4, which would have given a picture with sync and no pixels.)
- PS/2 keyboard on PD0 (data) and PB0 (clock), now with 4.7k pull-ups.
- The 6-pin memory card socket, in rev 1's pin order. It's now a right-angle socket at the front edge, so a card plugs in from the front of the case.
- The memory select on PD1, now a slide switch (CARD / INT) beside the card slot instead of a jumper. The firmware checks for the card every time, so it can be flicked at any time.
- The USBasp ISP header, now a right-angle header at the back edge, so the programmer plugs in from behind the case. The reset button, the power LED and a 7805.

**New:**

| | What | Pins | Works today? |
|---|---|---|---|
| Sound | LM386 amplifier, volume knob at the front edge, plug for an 8 Ω speaker. It mixes PD7's square wave, the sound chip and a card's BUS_AUDIO, through a low-pass filter | PD7 | Yes: `TONE` plays through the speaker |
| Sound chip | U5, an ATmega328P in a socket: four voices with envelopes, into the same amplifier. It runs on the CPU's crystal, and the CPU programs it at power-on, so a new chip needs nothing doing. See [sound/](sound/README.md) | SPI, PB3 (BUS_CS2), PC3 (BUS_GPIO2), PD4 (its reset) | Yes: `SOUND`, `PLAY`, `ENVELOPE`, `QUIET`; emulated |
| Joystick | Atari-style DE-9 (male), with a 10k pull-up resistor on each pin (R17-R23). Its flange sits 1.2 mm past the board edge, against the inside of the case wall, with the shell through the wall | PA0-PA6 | Yes: `DREAD(24)` to `DREAD(30)` read up, down, left, right, fire, fire 2 and pin 5 (0 when pressed) |
| Clock | DS1307 with a 32.768 kHz crystal and a CR2032, so it keeps time while off | I2C on PC0/PC1, 1 Hz tick on PC2 | `TIME`, `DATE`, `TIME$`, `DATE$`, `HOUR()`... in BASIC; emulated |
| Serial | 6-pin FTDI header for a 5 V FTDI cable (the USB chip is in the cable). DTR resets the chip for a bootloader | USART1, PD2/PD3 | Needs firmware: a UART1 bootloader, or loading programs from the PC |
| System bus | 2×10 header for expansion cards such as the colour video card: SPI with two chip selects (the second is the sound chip's), an interrupt line, I2C, reset, audio back to the amplifier, two spare pins, power. An expansion card plugs straight onto it and stands on four posts over the board (see below) | PB1-PB3, PB5-PB7, PC0/PC1, PC3, PD6 | Ready for the next boards |
| User port | 6-pin right-angle header at the back edge: +5 V, PC4-PC7 and GND, the pins nothing else uses | PC4-PC7 | Yes, from BASIC |
| Power | Reverse-polarity diode and a power switch on the input. The 7805 lies flat, bolted to a ground pad (see below) | | Yes |

## Expansion cards

A card is a 72 × 42 mm board that sits under the case's hatch, 11 mm above the main board. Four M3 posts (11 mm brass standoffs in H5-H8) hold it, and a 2×10 socket on its underside plugs onto the system bus J10. The outline is drawn on the main board's fab layer, with its front right corner marked on the silkscreen (the front left one is over the CPU). Anything a card needs to connect to goes at its back edge and comes out through a window in the back of the case, behind a printed cover with holes for it.

The first card is the [colour video card](cards/colour_video/README.md): 256 × 192 pixels with two of 16 colours in each 8 × 8 cell, out to a VGA monitor or a TV's RGB input.

The sound chip used to be a card too; it's now on the main board (below), so a card has the bus to itself apart from BUS_CS2 and BUS_GPIO2, which are the sound chip's.

Measured from the card's back left corner, seen from above, with y towards the front (the card's corner is at (78, 1) on the main board):

| What | Where (mm) |
|---|---|
| Outline | 72 × 42, corners rounded 2 mm |
| Post holes, 3.2 mm | (3.5, 3.5), (68.5, 3.5), (27.5, 38.5), (68.5, 38.5). The front left post is further in because the CPU is under that corner |
| Bus socket, pin 1 | (58, 7). Pin 2 is at (60.54, 7), and pins 19/20 are 22.86 mm towards the front. Use a 2×10 female header 8.5 mm tall, fitted on the underside. In KiCad, put the stock `PinSocket_2x10_P2.54mm_Vertical` on the back layer, pin 1 at (58, 7): flipped, its pins land on J10's with the same numbers |
| Parts on top | Up to 9.6 mm tall at the front edge, 13.9 mm at the back |
| Parts underneath | None but the socket, leads trimmed to 1.5 mm: under the card's back edge from x 31.4 to 52.8 is the ISP header, 9.1 mm tall. Elsewhere under the back edge there's more room: the user port (x 9-31) is 2.5 mm tall, so the board locks of a connector (up to 5.4 mm) can go over it |
| Sockets at the back edge | Up to 12.5 mm above the card, the flange at y = -2.2 (against the inside of the cover) |

The board is 160 × 100 mm (Eurocard), on two layers, with every part through-hole and every chip in a socket. The parts list is in `AVR_BASIC_COMPUTER_REV2_BOM.csv`, and the schematic as a PDF is in `AVR_BASIC_COMPUTER_REV2_schematic.pdf`.

## Checked

- **Schematic:** KiCad's electrical rules check passes with nothing to report.
- **Board:** fully routed, with 0.8 mm power tracks and 0.3 mm signal tracks. The design rules check finds no unconnected nets, no clearance errors, and no differences from the schematic. Its only warnings are for silkscreen at the board edge, on the parts that are meant to hang over it: the FTDI pins, the power jack and the volume shaft.
- **Netlist:** KiCad's own netlist of the schematic matches `tools/design.py` on all 249 connected pins.

## Check before ordering

1. **J2 (RCA video) and J3 (Mini-DIN PS/2)** are copied from the rev 1 board, whose footprints fit the sockets it was built with: an XD-RCA-103R jack and a right-angle MINI-DIN-6 PS/2 socket. Their pins are numbered from rev 1's copper (the PS/2 pin wired to PB0 is the clock, PD0 the data). Two things rev 1's drawing doesn't give: the drill size of the RCA jack's three ground slots (1.0 x 3.0 mm here, in 1.6 x 3.6 mm pads), and how high the sockets' openings are (6.5 mm, which the case's holes are cut for). Check both against your sockets. If you use different sockets, check their pads too.
2. **Memory card socket pin order:** 1 +5V, 2 MOSI, 3 GND, 4 MISO, 5 CS, 6 SCK, from left to right seen from the front. I read this off the rev 1 schematic drawing, so check it against a memory card before trusting it. The cards now plug in flat from the front, so a card needs its 6-pin header to point straight out of its edge.
3. **The CARD / INT switch:** I've assumed that sliding it left (towards CARD) joins the middle pin to the left one (+5 V). Check that with a meter on the switch you buy, and swap the silkscreen words if it's the other way.
4. **Battery holder** (Keystone 103): pad 1 is +, as marked on the silkscreen.
5. **Use a 9 V adapter.** 7.5 to 12 V works, but the 7805 turns everything above 5 V into heat, and 9 V nearly halves that compared with 12 V (3.6 V across it instead of 6.6 V).
6. **Bolt the 7805 down** with an M3 screw, nut and washer (not in the parts list), and a dab of heatsink paste under the tab. The tab is the 7805's ground pin, so it bolts straight onto the bare ground pad, with no insulating washer. Nine vias carry the heat to the ground copper on both sides, which handles about 1.5 W. That is about 0.4 W at 9 V with today's parts, and about 0.7 W at 9 V with the speaker loud. If later boards on the bus draw a lot more, a small flat heatsink fits between the tab and the board.

## How it's made

Everything is generated from one file, [tools/design.py](tools/design.py), which holds every part, the net on each of its pins, and where it goes. Edit that file, then rebuild:

```sh
cd hardware/rev2
python tools/gen_fp.py                                          # the project's own footprints
python tools/gen_3d.py                                          # their 3D models (needs CadQuery)
sh tools/sch_all.sh                                             # schematic, ERC, netlist check, PDF
"C:/Program Files/KiCad/9.0/bin/python.exe" tools/gen_pcb.py route   # board, routed with Freerouting
sh tools/pcb_look.sh 40 images                                 # DRC with schematic parity, pictures, parts list
sh tools/case_all.sh                                            # the case (set OPENSCAD to openscad.com)
```

| File | What it does |
|---|---|
| `tools/design.py` | The design: parts, nets, schematic positions, block boxes |
| `tools/gen_sch.py` | Writes the schematic: wires and labels on every pin, power symbols, block boxes, and a check for overlapping text |
| `tools/gen_pcb.py` | Places the footprints (the `PLACE` table), takes each pad's net from KiCad's netlist, draws the outline and silkscreen, routes with Freerouting and adds the ground pours |
| `tools/gen_fp.py` | The project's footprints in `AVR_BASIC_COMPUTER.pretty`: the RCA and PS/2 sockets, and the flat TO-220 with its heat pad |
| `tools/gen_3d.py` | The 3D models KiCad's library lacks, in `3d/`: the RCA and PS/2 sockets, the volume knob, the M3 screws, the expansion card's posts, and the 7805's screw and nut. Needs CadQuery (`pip install cadquery`, Python 3.10-3.12) |
| `tools/gen_case_data.py`, `case_all.sh`, `stl_check.py` | The case: the board's part outlines and heights for it, rebuilding its STL files and pictures, and checking each print is one solid |
| `tools/design_path.py` | Lets the generators build another design: `DESIGN=folder` (one holding a `design.py`) builds that instead, which is how the expansion cards are made |
| `cards/` | The expansion cards, each a KiCad project of its own made by the same tools |
| `tools/kisym.py`, `check_net.py`, `fpinfo.py`, `crop.py` | Helpers: read KiCad libraries, compare netlists, list footprint pads, render PDF crops |

Routing needs [Freerouting](https://github.com/freerouting/freerouting) 2.6 and Java 25. Set the environment variables `FREEROUTING_JAR` to the `.jar` file and `JAVA` to `java.exe` before running `gen_pcb.py route`. `pcb_look.sh` puts its quick checking plots in your temp folder; with `images` it also redraws the pictures in `images/` and the parts list. You can also open the project in KiCad and edit it by hand. The generators would then overwrite your changes, so pick one way of working.
