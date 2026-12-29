# Colour video card (draft)

An expansion card for the Rev 2 board: colour graphics for a VGA monitor, or for a TV's RGB SCART input, made the 80s way, from a second AVR, two 74HC logic chips and a handful of resistors. A switch on the card picks the monitor or the TV. It is Stage 4 of the [hardware roadmap](../../../../docs/HARDWARE_ROADMAP.md).

**Status: a design to check, not a tested board.** Nothing here has been built. The card's video firmware ([`firmware/`](firmware)) is written and runs on the project's emulator, which draws the picture below from the card's output pins, cycle by cycle. The main computer's BASIC has commands for it (`SCREEN`, `INK`, `PAPER`, `BORDER`), and the emulator runs both chips together on the system bus. The real chip's USART timing may differ from the emulator's by a cycle or two, so the first board needs a breadboard check (see [The firmware](#the-firmware)) before anyone orders boards.

![What the card puts on a VGA monitor when it starts, from the emulator](firmware/images/vga_card_start.png)

![The card from above, at an angle](images/card_angle.png)

| | |
|---|---|
| Picture | 256 × 192 pixels with a border above and below: VGA 640 × 480 at 60 Hz, each pixel 2 × 2 of the monitor's (SW1 at VGA), or 15 kHz RGB at PAL's 50 Hz, inside a border all round (SW1 at TV) |
| Colours | 16, from IBM CGA's palette. Each 8 × 8 cell has its own ink and paper colour, as on a ZX Spectrum |
| Memory | 6912 bytes: 6144 of pixels and 768 of colours, in the card's own 16 KB of RAM. That leaves the main computer's RAM to BASIC |
| Output | A DE-15 HD (VGA) socket: RGB, horizontal and vertical sync for a monitor; at TV, RGB and composite sync, for a SCART lead |
| Size | 72 × 42 mm, on four 11 mm posts over the main board, plugged onto the system bus |
| Parts | ATmega1284P (20 MHz), 74HC574, 74HC157, 10 resistors, 1 diode, 7 capacitors, crystal, slide switch, 3 connectors. All through-hole, all chips in sockets |

## How it works

The card's ATmega1284P runs at 20 MHz and keeps the picture in its RAM. Each line of the picture is 32 cells of 8 pixels. On a TV each cell has 32 clock cycles (1.6 µs), and on a VGA monitor 16 (0.8 µs). In that time the firmware does three things:

1. It writes the cell's 8 pixels to USART0. In master SPI mode, the USART shifts them out of TXD0 (PD1). For a TV, that's at 20 MHz / 4 = 5 MHz, so 256 pixels take 51.2 µs, a PAL line's picture width. For VGA it's at 10 MHz, the USART's fastest, so 256 pixels take 25.6 µs, the whole visible width of a VGA line. The USART has a transmit buffer, so the next byte can wait while the last one shifts out, and the pixels keep coming without a gap.
2. It puts the cell's colour byte on port A and clocks it into U2, the 74HC574 latch, with a pulse on PC2. PA0-PA7 sit right next to U2's D0-D7 on the board.
3. It loads the next cell's two bytes.

U2 holds the colour byte while the cell's pixels go out. Its low four bits are the ink colour and its high four are the paper colour, each as blue, green, red and intensity. U3, a 74HC157, is four two-way switches, all flipped by the pixel bit: a 1 passes the ink colour through, and a 0 passes the paper colour. So each pixel shows one of the cell's two colours without the CPU choosing it pixel by pixel.

Outside the picture, PD6 (BLANK) turns U3's outputs off, which is black. Timer 1 makes the sync pulses on PD5 (OC1A) by itself, as TVout does on the main board. For VGA, PD5 is the horizontal sync and PD4 the vertical sync, and timer 2 makes the blanking on PD6 by itself.

### VGA or TV

| | SW1 at VGA | SW1 at TV |
|---|---|---|
| Lines | 31.25 kHz, 525 a frame, 59.5 Hz | 15.6 kHz, 312 a frame, 50 Hz |
| Picture | 256 × 192, each line drawn twice: 512 × 384 of the monitor's 640 × 480, with 48 lines of border above and below | 256 × 192 inside a border all round |
| Sync | Separate: horizontal on pin 13, vertical on pin 14, both 5 V, negative | Composite, on pin 13 |
| Pixel clock | 10 MHz | 5 MHz |
| Sending to the card | about 72% of the TV's speed | the speed in [Talking to it](#talking-to-it) |

A VGA monitor has no side border: the picture fills the visible width, and the monitor's own size and position controls (or its auto-adjust) set where it sits. A monitor calls the mode 640 × 480 at 60 Hz. Its lines are 32 µs, the standard's 31.78, and its frames 59.5 Hz, so a few monitors may give a 'mode not supported' message. LCDs with VGA inputs take it, and CRTs do too.

SW1 can be flicked at any time: the card starts the other picture within three frames, and keeps what is on the screen. The main computer doesn't need to know. SW1 sits behind the VGA socket, under the expansion hatch.

The resistors turn the four colour bits into voltages for the TV's 75 Ω inputs. Each colour bit drives its channel through 680 Ω, and the intensity bit drives all three channels through 1.3 kΩ each:

| Colour bit | Intensity | Into 75 Ω |
|---|---|---|
| off | off | 0 V |
| off | on | 0.25 V |
| on | off | 0.47 V |
| on | on | 0.72 V |

These are the four levels of a CGA card (00, 55, AA, FF out of a 0.7 V full scale), so the 16 colours are CGA's:

| Value | Colour | Value | Colour |
|---|---|---|---|
| 0 | black | 8 | dark grey |
| 1 | blue | 9 | light blue |
| 2 | green | 10 | light green |
| 3 | cyan | 11 | light cyan |
| 4 | red | 12 | light red |
| 5 | magenta | 13 | light magenta |
| 6 | dark yellow | 14 | yellow |
| 7 | light grey | 15 | white |

A colour byte is `paper × 16 + ink`, the same layout as a CGA text attribute. For example, white on blue is `&H1F`. (A real CGA monitor turns colour 6 into brown. This card doesn't, so 6 stays a dark yellow.)

## On the system bus

The card uses the bus pins the main board's README sets aside for a video chip:

| Bus pin | Signal | Card's CPU | What for |
|---|---|---|---|
| 3, 4, 5 | MOSI, MISO, SCK | PB5, PB6, PB7 | SPI: the card is a slave. Its firmware must drive MISO only while BUS_CS1 is low, as the memory card shares the lines |
| 7 | BUS_CS1 | PB4 (SS) | Selects the card |
| 9 | BUS_IRQ | PD2 | Interrupt to the main CPU, open drain (R12 on the main board pulls it up) |
| 15 | BUS_GPIO1 | PD7 | Busy / ready |
| 10 | RESET | through D1 | See below |
| 1, 17, 19 / 2, 6, 14, 18, 20 | +5 V / GND | | Power: under 70 mA, most of it into the TV |

I2C, BUS_CS2, BUS_GPIO2 and the audio line are left free for a sound card.

**Reset.** The card has its own reset pull-up (R9), so pressing the main computer's reset button doesn't blank the picture. The diode D1 runs from the bus RESET to the card's: when the card's own ISP header pulls the card into reset to program it, D1 pulls the main CPU into reset too. With the main CPU held off, the two programmers' SPI signals never collide. Programming the main CPU through its ISP header doesn't reset the card. The card ignores the SPI traffic because BUS_CS1 stays high (R10 on the main board).

## Talking to it

The CPU is busy every cycle of the 192 picture lines, so the main computer can only send while the card draws the border or the vertical blank: on a TV, the 120 lines outside the picture, about 7.7 ms of each 20 ms frame. On VGA, the 384 picture lines and the two either side of them are 12.4 ms of each 16.8 ms frame, so it can send during the other 4.4 ms.

- **BUS_GPIO1 high means ready.** The main computer checks it, and while it is high it sends one byte over SPI with BUS_CS1 low. Then it checks again before the next byte. The card drops BUS_GPIO1 168 cycles (8.4 µs) before each line ends (112 cycles on VGA), so a byte started in time always arrives before the card's next line needs the CPU. It also drops it during the picture lines, and when its 256-byte buffer holds 240 bytes. So the 16 bytes left over are room for a byte already on its way.
- **BUS_IRQ** goes low for the first two lines of every frame (the vertical sync), so the main computer can time animation to the frame: 50 a second on a TV, 59.5 on VGA.
- The card drives MISO only while BUS_CS1 is low (its SPI does that by itself), so the bus's other SPI devices are left alone. It has something to say only after a READ: see below.

The bytes work like a terminal's. A character from 32 to 127 is drawn at the card's text cursor, in the current ink and paper, and moves the cursor on: to the next row at the right edge, scrolling everything up at the bottom. A few control codes move the cursor, and the commands are 14 and 16 to 31, each followed by its arguments:

| Byte | Command | Arguments | What it does |
|---|---|---|---|
| 8 | BS | | Cursor back one column |
| 10 | LF | | Cursor to the start of the next row, scrolling at the bottom |
| 12 | FF | | Clears the screen to the current colours, cursor to the top left |
| 13 | CR | | Cursor to the start of the row |
| 14 | SCROLL DOWN | | Everything down one row of cells; the new top row gets the current colours |
| 16 | INK | colour | The ink colour, 0-15, for text and drawing |
| 17 | PAPER | colour | The paper colour, 0-15 |
| 18 | BORDER | colour | The border colour, 0-15 |
| 19 | PEN | mode | How PIXEL, LINE and CIRCLE draw: 0 clears, 1 sets, 2 flips |
| 20 | PIXEL | x, y | One pixel. x is 0-255, y 0-191, 0,0 at the top left |
| 21 | LINE | x0, y0, x1, y1 | A line |
| 22 | CIRCLE | x, y, r | A circle |
| 23 | CURSOR | col, row | Moves the text cursor, on the 32 × 24 grid of cells |
| 24 | FILL | col, row, w, h, attr | Colours a block of cells without touching its pixels (attr = paper × 16 + ink) |
| 25 | SCROLL | | Everything up one row of cells; the new bottom row gets the current colours |
| 26 | POKE | lo, hi, n, n bytes | Writes into the screen memory: addresses 0-6143 are the pixels (32 bytes a line, bit 7 on the left), 6144-6911 the colours (32 a row) |
| 27 | TESTCARD | | Draws the start-up picture again |
| 28 | FLIP | col, row, shape | Inverts a cell's pixels, for a cursor: shape 0 its bottom row, 1 all of it, 2 its left column. The same again puts it back |
| 29 | READ | x, y | Asks whether a pixel is set. The answer comes back later, over MISO: see below |
| 30 | SPRITE | x, y, mode, 8 bytes | An 8 × 8 picture, a byte a row with bit 7 on the left, drawn with its set bits in the current ink: mode 0 clears them, 1 sets, 2 flips. Any of it may be off the screen |
| 31 | BLOCK | col, row, w, mode | w cells along a row: mode 0 blanks them in the current colours, 1 inverts their pixels (a bar, or a cursor; the same again puts them back) |

Coordinates and the radius are 16 bits each, low byte first and signed, so a line may run off the screen: what is off it isn't drawn. Every other byte below 32 is ignored, and so is anything from 128 up.

The answer to a READ is 0xA1 if the pixel is set and 0xA0 if it isn't or is off the screen. The card reaches the command in its turn, behind whatever it has still to draw, and puts the answer in its SPI register at the start of the next line (on VGA, a line later), when no byte can be on its way. So after a READ the main computer sends 0 bytes, which the card ignores, about once a line (64 µs), and looks at what comes back with each: the first that is 0xA0 or 0xA1 is the answer. What comes back with any other byte means nothing, and may look like an answer. Only one READ may be waiting at a time.

As on a ZX Spectrum, a cell has only two colours, so a line through a cell recolours everything already drawn in it. Clearing a pixel leaves its cell's colours as they were.

![The commands from the emulator's test, on VGA](firmware/images/vga_card_commands.png)

This picture is what the emulator's test sends: text in 8 colours, 64 lines in 7 colours, a white circle, a FILLed block and a ring SPRITE at the top right, with two READs on the way, one of a pixel that is set and one of a pixel that isn't. The 1017 bytes take 279 ms to arrive on the TV, and 387 ms on VGA, as a READ waits for its answer. (On the TV it is [the same picture inside a border](firmware/images/tv_card_commands.png).)

### From BASIC

The main computer's BASIC has `INK`, `PAPER` and `BORDER` for the card (see the main README). With the card fitted, it is the main computer's display from power-on, and the main computer never starts its own TV output (unless a key is held down at power-on): what is typed, the line editor (drawn with CURSOR, SCROLL and FLIP), `PRINT`, `LIST`, errors and `READY.`, `PIXEL`, `LINE`, `BOX`, `CIRCLE`, `PLOT`, `SPRITE` and `POINT`, and the full-screen tools. The main computer follows the card's text cursor, so it knows where a line wraps and when the screen scrolls. The main computer finds the card by watching BUS_IRQ for 25 ms, and gives up on it if BUS_GPIO1 stays low for 30 ms: then its TV takes over. Its side is in [`colour.ino`](../../../../colour.ino).

![The BASIC console on the emulated card, on VGA](firmware/images/vga_card_console.png)

![programs/RAINBOW.BAS on the emulated card](firmware/images/rainbow.png)

This is [`programs/RAINBOW.BAS`](../../../../programs/RAINBOW.BAS), typed into the emulated main computer and drawn by the emulated card on the system bus (here at TV). The emulator shows the card's screen beside the main one: F6 takes the card out, and F5 flicks its switch.

## The firmware

[`firmware/colour_video`](firmware/colour_video) is an Arduino sketch for MightyCore (ATmega1284, 20 MHz external crystal, no bootloader), flashed through J3. The scan lines are drawn in assembly, in `video.S`. Everything else is C, and it runs between the lines. The card reads SW1 when it starts, and while it waits for bytes.

On a TV:

- **Timer 1** counts 1280 cycles a line (64 µs) and makes the sync on OC1A: 4.7 µs pulses, with three lines of long pulses for the vertical sync, 312 lines to a frame, as TVout does.
- **The line start** (timer 1 overflow) blanks the picture, drops BUS_GPIO1 and sets up the next line from a table: border, picture or nothing.
- **The line interrupt** (timer 1 compare B) first takes out its own entry jitter: it reads the timer and jumps part of the way into a run of NOPs. So every line starts on the same cycle. Then it draws the line: 32 cells of 32 cycles each, every one writing 8 pixels to the USART and latching a colour byte into U2.
- **Timer 0** runs in step with timer 1 and drops BUS_GPIO1 95 cycles before each line ends. On a border line it then waits for the right edge and blanks there, on the same cycle as the picture lines, so no colour reaches the TV during the sync. A byte that arrived while it waited is taken in straight away: otherwise one more byte, sent just as BUS_GPIO1 dropped, could land on top of it before the SPI interrupt had read it.

On VGA, a cell is only 16 cycles, too few for an interrupt per line:

- **Timer 1** counts 640 cycles a line (32 µs) and makes the horizontal sync on OC1A, low for the first 80 cycles (4 µs). PD4 is the vertical sync, low for lines 0 and 1 of the 525.
- **Timer 2** makes the blanking by itself, on PD6 (OC2B): it unblanks at cycle 112 and blanks at 624 of each visible line. Timers 0, 1 and 2 are started together (GTCCR), so they stay in step.
- **The line interrupt** (timer 1 capture, at the end of each line) counts the lines, sets the syncs and BUS_IRQ, and connects the blanking on the 480 visible lines, with the border colour in U2.
- **The picture** is drawn by one routine, called by the line interrupt just before the picture's first line and returning after its last, with interrupts off: 384 lines, 12.3 ms. At each line's start it waits for timer 1's overflow flag, reads the timer and takes out the wait's jitter as the TV's line interrupt does. Then it draws the line, 32 cells of 16 cycles each, and draws each line of the picture twice.
- **Timer 0** drops BUS_GPIO1 112 cycles before each line ends, so that no byte arrives while the line interrupt runs.

Run it on the emulator with:

```
python hardware/rev2/cards/colour_video/firmware/run.py
```

This compiles the sketch and builds `emulator/build/cardemu.exe`, a second emulated ATmega1284P wired the way the card is: U2 takes port A on PC2's rising edge, U3 picks ink or paper from TXD0, BLANK is on PD6, and SW1 on PC3. Its stand-in main computer sends the commands above, obeying BUS_GPIO1. It runs the card twice, with SW1 at VGA and then at TV, writes three pictures of each to `firmware/images` (`vga_card_frame.png` and `tv_card_frame.png` are the whole frame, sync and blanking included) and prints the timing it measured:

| Check | VGA, in the emulator | TV, in the emulator |
|---|---|---|
| Lines a frame | 525, every frame | 312, every frame |
| Where each line starts | cycle 112 of 640, on every visible line (no jitter) | cycle 210 of 1280, on every border and picture line |
| A colour byte reaches U2 | on the same cycle as its cell's first pixel, on all 31 cells | the same |
| Pixel clock idle inside the picture | never: 256 pixels in 512 cycles | never, apart from the edge cycle: 256 pixels in 1024 cycles |
| Blanked again | at cycle 624, the picture's right edge | at cycle 1235, before the sync |
| Bytes lost over SPI | 0 of 1017 | 0 of 1017 |

**On a real chip:** the numbers likely to need changing are `PIXEL_PHASE` at the top of `video.S` (0-3, 2 on the emulated chip) for the TV, and `VGA_PIXEL_PHASE` and `VGA_BLANK_PHASE` for VGA. The pixels come out in steps of 4 cycles, and this sets where those steps fall against the line, and so against the colour latch. If the colours sit a little to the side of the pixels (a thin fringe of the wrong colour down one side of every cell), change it by one and look again. Check it with a scope on TXD0 and PC2 if there is one: PC2's rising edge should come as each byte's first bit leaves. The USART is put into master SPI mode just before timer 1 starts, so the phase is the same at every power-on, whatever the rest of the firmware does.

On a TV the picture is 51.2 µs wide, close to a PAL line's whole visible width, so a CRT may crop a few pixels at each side. That's why the test card's text keeps clear of the edges. On VGA the picture fills the visible width, and an LCD shows all of it.

## The socket, and the lead to a TV

J2 is a VGA socket. A VGA monitor plugs straight in with an ordinary VGA lead, with SW1 at VGA.

| J2 pin | Signal |
|---|---|
| 1, 2, 3 | Red, green, blue: 0-0.7 V into 75 Ω |
| 6, 7, 8 | Red, green and blue grounds |
| 5, 10 | Ground |
| 13 | Horizontal sync (VGA), or composite sync (TV): 5 V through 100 Ω |
| 14 | Vertical sync (VGA only): 5 V through 100 Ω |
| 9 | +5 V through 220 Ω: the TV's RGB select, for a SCART lead |
| 4, 11, 12, 15 | Not connected. A monitor reads its EDID over 12 and 15, which the card doesn't need |
| shell | Ground |

With SW1 at TV, the same socket drives a TV's SCART input. Make a VGA (DE-15 HD male) to SCART lead like this, with a 470 Ω resistor in the sync wire, inside the VGA plug's hood or heat-shrunk into the wire:

| VGA plug pin | Signal | SCART pin |
|---|---|---|
| 1 | Red | 15 |
| 2 | Green | 11 |
| 3 | Blue | 7 |
| 13 | Composite sync, through 470 Ω: about 0.6 V into the TV's 75 Ω | 20 (video in) |
| 9 | RGB select, about 1.3 V | 16 |
| 6, 7, 8 | Grounds | 13, 9, 5 (red, green, blue grounds) |
| 5, 10 | Ground | 17 (video ground), 18 (RGB select ground) |
| shell | Shield | 21 |

SCART pin 8 tells some TVs to switch to that input. It needs 9.5-12 V, which the card doesn't have, so pick the AV input on the TV by hand. A ready-made 'VGA to SCART' lead may be wired differently, and many have no sync resistor: check one against this table before plugging it in. A TV without SCART needs a SCART RGB to HDMI converter, or use VGA and a monitor.

Don't plug a TV lead into the card with SW1 at VGA, or a monitor with SW1 at TV: nothing is harmed, but there is no picture. Some LCDs with a VGA input take the TV's 15 kHz too, most don't.

## Fitting it

![The card's VGA socket coming through its cover](../../case/images/case_video_back.png)

1. Screw the four 11 mm standoffs into H5-H8 from under the main board, if they aren't there already.
   Mind J1's long pins: they stick out of the top of the card (they're for the sound card).
2. Take off the hatch and the cover of the window in the back.
3. Set SW1, behind the socket, to VGA or TV. Lower the card in back edge first, tilted, so the VGA socket goes into the window. Then lower the front, so that the socket underneath goes onto the system bus J10 and the holes onto the posts. Screw it down with four M3 × 6 mm screws. (With the [sound card](../sound/README.md) on top, the screws are four 12 mm male-female standoffs instead.)
4. Push the video card's cover ([`case/stl/video_cover.stl`](../../case/stl/video_cover.stl)) into the window from outside. Its opening fits round the socket's shell and its jack-screw posts. The plug's face stops on the posts, so it mates fully through the cover.

**Programming the card:** a USBasp plugs onto J3 (ISP, front right) through the hatch. With the sound card stacked on top, J3 is under it: take the sound card off first (four screws). SW1 can be flicked through the hatch too. The video firmware is a separate sketch for the same MightyCore board package, set to 20 MHz (see [The firmware](#the-firmware)).

## Check before ordering

1. **Build the timing on a breadboard first.** It runs in the emulator (see [The firmware](#the-firmware)), but the emulator isn't the chip. Most of all, check that the colour byte reaches U2 exactly when its cell's first pixel leaves the USART, with a fixed number of cycles in between, on VGA and on a TV. VGA is the harder: 16 cycles a cell, and 10 MHz pixels through the 74HC157 and the resistors.
2. **The VGA socket:** a right-angle DE-15 HD female, through-hole, with a housed body, 4-40 jack-screw posts and board locks. The footprint is KiCad's `DSUB-15-HD_Socket_Horizontal_P2.29x1.90mm_EdgePinOffset3.03mm_Housed_MountingHolesOffset4.94mm`, with its pads made 1.4 mm (from 1.6) so tracks fit between them: check the socket's datasheet against it, and that the board maker can do 0.2 mm tracks with 0.15 mm gaps (most can). Its board locks may stick out at most 5.4 mm under the card (they sit over the main board's user port and the gap beside the bus), and every other lead must be trimmed to 1.5 mm.
3. **1.3 kΩ resistors (R4-R6)** are an E24 value. Use 1% resistors in all six DAC places: the colours come straight from their ratios.
4. **The crystal:** 20 MHz in an HC49/4H (low-profile) case. The ATmega1284P is rated for 20 MHz at 5 V.
5. **C7:** a 10 µF 16 V radial ceramic, 2.5 mm pitch, no more than 6 mm tall (a TDK FG series part, or any 10 uF 16 V X5R or X7R radial MLCC). It was an electrolytic. The ceramic is low enough to fit under the [sound card](../sound/README.md) when that is stacked on top.
6. **The sync level.** On VGA, R7 and R10 (100 Ω) give 5 V syncs, as a VGA card does. For a TV, the lead's 470 Ω gives about 0.6 V of sync into 75 Ω. Most SCART TVs are happy with 0.3-1 V. If the picture rolls, try 330 Ω or 680 Ω.
7. **SW1:** a Würth WS-SLTV (450301014042), a vertical slide switch 10 × 2.5 mm, or any SPDT slide switch with three pins 2.54 mm apart in a line. Check which way is which with a meter: at TV, the middle pin must join the pin nearer the "TV" mark, which is GND.
8. **J1, the bus socket, is a stacking header:** a 2×10 female header, 2.54 mm, 8.5 mm tall, with pins 10.5-11 mm long (sold as a '2x10 stacking header', as for Arduino shields: check the pin length). It's fitted from the underside like a plain socket, but its pins come 9-10 mm out of the top of the card, for the sound card to plug onto: the sound card's socket starts 3.5 mm above this card and takes up to 6.5 mm of pin. If you'll never fit the sound card, a plain 2×10 socket does too.

## Checked

- **Schematic:** KiCad's electrical rules check reports nothing. KiCad's netlist matches `tools/design.py` on all 136 connected pins.
- **Board:** two layers, fully routed. The design rules check finds no unconnected pads, no clearance errors and no differences from the schematic. Its warnings are the VGA socket's flange, which hangs 2.1 mm past the back edge on purpose, to sit against the case, and its pads, which differ from KiCad's library on purpose (1.4 mm).
- **The fit:** the socket on the underside was checked pin by pin against the main board: each of its 20 pins sits over the J10 pin with the same number. The VGA socket has the DE-9's shell, flange and board locks, in the same place, so the case and its cover are as they were (apart from its label). The case model has the card's socket coming through its cover, and checks the room above the card.

- **The firmware, in the emulator:** the timing in the table under [The firmware](#the-firmware), and the pictures in this README, which come from the card's emulated output pins. `emulator/check.py` runs BASIC's colour tests with the card at VGA, at TV, and with SW1 flicked both ways while it runs.

Not checked: anything on real parts. I can't build or measure it, so the colours, the sync levels, the real chip's timing and whether a given monitor takes the VGA picture are untested. The emulator follows the datasheet's USART, timers and SPI, but a real chip may start shifting a cycle or two differently (`PIXEL_PHASE`, `VGA_PIXEL_PHASE`, `VGA_BLANK_PHASE`).

## Files

| File | What it is |
|---|---|
| `COLOUR_VIDEO_CARD.kicad_pro`, `.kicad_sch`, `.kicad_pcb` | The KiCad 9 project |
| `COLOUR_VIDEO_CARD_schematic.pdf` | The schematic |
| `COLOUR_VIDEO_CARD_BOM.csv` | The parts list |
| `images/` | The card, rendered from the top, the bottom and at an angle |
| `firmware/colour_video/` | The card's firmware: `colour_video.ino` (commands, drawing, start-up), `video.S` (the scan lines), `font.h` (the 8 × 8 font) |
| `firmware/run.py` | Builds the firmware and runs it on the emulated card |
| `firmware/images/` | What the emulated card put out |
| `tools/make_font.py` | Makes `font.h` from the main computer's font (TVout's font6x8, MIT licence) |
| `tools/design.py` | The design: parts, nets, the schematic and board positions |
| `tools/build.sh` | Builds everything with the main board's generators (`hardware/rev2/tools`) pointed at this design. Routing needs Java 25 and Freerouting 2.6, as for the main board: `JAVA=... FREEROUTING_JAR=... sh tools/build.sh` |
