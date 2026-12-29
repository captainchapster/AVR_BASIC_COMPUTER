# Sound card (draft)

An expansion card for the [Rev 2 board](../../README.md) that gives the computer four voices: square, triangle, sawtooth or noise, each with its own envelope and a queue of notes, so a tune plays on its own while BASIC carries on. One ATmega328P makes all of it. There are no sound chips, and nothing but the AVR, a crystal and a few resistors and capacitors.

It stacks on top of the [colour video card](../colour_video/README.md), or goes on the posts by itself when there's no colour card.

![The card, from above](images/card_top.png)

![At an angle](images/card_angle.png)

![Stacked on the colour card, in the case (the case's top off)](../../case/images/case_sound_card.png)

It's a draft, like the rest of Rev 2. It has been laid out and checked in KiCad, and its firmware runs on the emulated chip, but nobody has built one yet. See [Check before ordering](#check-before-ordering).

## From BASIC

```
SOUND 0,440,500         voice 0 plays 440 Hz for half a second (volume 12)
SOUND 1,220,500,8       voice 1 at the same time, quieter (volume 0-15)
ENVELOPE 2,1,10,200,6,300    voice 2: triangle; attack 10 ms, decay 200 ms, sustain 6, release 300 ms
PLAY 0,"T140 O4 L8 CDEFGAB>C"   a tune, which plays while the program goes on
PRINT PLAYING(0)        1 while voice 0 is sounding or has notes queued
QUIET                   every voice stops
```

`SOUND` queues its note after the notes already on that voice, so a loop of `SOUND`s plays as a tune. `TONE`, `TONEW` and `NOTONE` play on voice 0 when the card is in, and on the buzzer when it isn't. `SOUND` works without the card too, on the buzzer, one note at a time. `PLAY` and `ENVELOPE` need the card: without it, `PLAY` says `NO SOUND CARD`. Esc stops the sound with the program. [`programs/TRIO.BAS`](../../../../programs/TRIO.BAS) plays a minuet on all four voices.

The waves are 0 square, 1 triangle, 2 sawtooth and 3 noise. Every voice starts as a square with attack 2, decay 150, sustain 10 and release 25.

`PLAY`'s text is the music macro language of the 80s home computers:

| | |
|---|---|
| `C D E F G A B` | a note; `#` or `+` after it is sharp, `-` flat; a number after it is its length (1 a whole note, 4 a quarter, 8 an eighth...), and a `.` makes it half as long again |
| `R` or `P` | a rest, with a length as for a note |
| `O0`-`O8`, `<`, `>` | the octave (O4 has the A at 440 Hz), or one down or up |
| `L` | the length of notes without one (default 4) |
| `T` | the tempo, 32-255 quarter notes a minute (default 120) |
| `V` | the volume, 0-15 |

A note is held for 7/8 of its length, so repeated notes are heard as separate notes. Each voice keeps its octave, length, tempo and volume from one `PLAY` to the next.

## How it works

- **U1, an ATmega328P at 20 MHz,** adds up the four voices 19531 times a second (every 1024 cycles) into one 8-bit sample. Each voice has a 16-bit phase, its wave, and an envelope level stepped every millisecond. Noise comes from a 16-bit shift register clocked at the note's pitch.
- **The sample goes out as PWM:** timer 0 at 78 kHz on PD6. **R2/C6 and R3/C7** are two 16 kHz low-pass stages that smooth it. It then goes out on the bus's BUS_AUDIO, which the main board mixes into its LM386 through R15 (100 kΩ). C12 there is another low-pass, at 3.2 kHz.
- **The main computer talks to it over SPI.** The card is a slave on BUS_CS2. It sends back BUS_GPIO2 (high while it has room for bytes) and a status byte with every byte. See [Talking to it](#talking-to-it).
- **The card's own ISP header J2** programs it. D1 holds the main CPU in reset while J2 is in use, so the two never drive the SPI lines at once. A reset of the main computer leaves the card alone; BASIC stops it with a command instead.

The sound takes about a quarter of the card's time (24% in the emulator, with all four voices on). The rest is for reading bytes and stepping envelopes and tunes.

## On the system bus

J1 is a 2×9 socket on the bus's pins 3-20. Pins 1 and 2 (+5 V and GND, which pins 17-20 carry too) are left out, because they're next to the colour card's VGA socket.

| Bus pin | J1 pin | Signal | On the card |
|---|---|---|---|
| 3, 4, 5 | 1, 2, 3 | MOSI, MISO, SCK | U1's SPI (PB3, PB4, PB5) and J2 |
| 8 | 6 | BUS_CS2 | U1's SS (PB2). The main board pulls it up (R11) |
| 10 | 8 | RESET | D1's anode: J2 holds the main CPU in reset |
| 13 | 11 | BUS_AUDIO | The sound, out of R3 |
| 16 | 14 | BUS_GPIO2 | U1's PD7: high while the card will take a byte |
| 17, 19 | 15, 17 | +5 V | |
| 6, 14, 18, 20 | 4, 12, 16, 18 | GND | |
| 7, 9, 11, 12, 15 | 5, 7, 9, 10, 13 | BUS_CS1, BUS_IRQ, SDA, SCL, BUS_GPIO1 | Not connected: they belong to the colour card and the clock |

## Talking to it

The main computer sends bytes in SPI mode 0 while BUS_CS2 is low, only while BUS_GPIO2 is high. The card drops BUS_GPIO2 when its 256-byte buffer is three-quarters full, which happens only while a voice's queue of 32 notes is full and the card is waiting for a note to finish. Every byte the card sends back is its status: `0x40`, plus `1 << v` for each voice `v` that is sounding or has notes queued, plus `0x10` while it still has bytes it is waiting to put into a full queue.

| Command | Bytes after it | What it does |
|---|---|---|
| `0x00` | | Nothing: a status poll |
| `0x01` | v, f (2), ms (2), vol | Queue a note on voice v: f Hz (0 is a rest), ms milliseconds, volume 0-15 |
| `0x02` | v, f (2), ms (2), vol | The same, at once: the voice's queue is emptied first (`TONE`) |
| `0x03` | v, wave, a (2), d (2), s, r (2) | The voice's wave and envelope (`ENVELOPE`) |
| `0x04` | v, n, n bytes of text | Play text on voice v (`PLAY`) |
| `0x05` | v | Stop voice v and empty its queue; v of 4 or more stops them all |
| `0x06` | | Everything back as at power-on |

Words are sent low byte first. **Stop:** BUS_CS2 taken low and high again with no byte sent in between. The card empties its buffer, drops the command it was reading, and stops every voice. It does this even while it is waiting for room in a queue. BASIC sends it for `QUIET`, for Esc, on errors and at start-up. At start-up BASIC looks for the card (a status byte with `0x40` set), and then sends stop and `0x06`.

## The firmware

[`firmware/sound_card/sound_card.ino`](firmware/sound_card/sound_card.ino) is built with the Arduino IDE's own AVR core, as an Uno with its clock set to 20 MHz. It's 4.6 KB of flash and 1.3 KB of RAM. `python hardware/rev2/cards/sound/firmware/run.py` builds it and runs it on an emulated ATmega328P. The bench sends four voices and a long tune at the main computer's top speed, checks that no byte is lost and that a stop silences it, and writes what it played to `emulator/build/sound_test.wav`. `emulator/build.py` builds it too, for the emulator's card (F4 or `--sound`; see the [emulator's README](../../../../emulator/README.md)).

**Programming it:** a USBasp on J2. A new ATmega328P runs at 1 MHz from its own oscillator, so set the fuses first, with the USBasp slowed down (`-B 10`):

```
avrdude -c usbasp -p m328p -B 10 -U lfuse:w:0xF7:m -U hfuse:w:0xD9:m -U efuse:w:0xFD:m
avrdude -c usbasp -p m328p -U flash:w:emulator/build/sound/sound_card.ino.hex:i
```

`lfuse F7` is the 20 MHz crystal at full swing, not divided by 8. `hfuse D9` keeps the reset pin and ISP and has no boot loader. `efuse FD` resets the chip below 2.7 V. The main computer is held in reset while the USBasp is plugged in. Unplug it afterwards.

## Fitting it

**On the colour card (stacked):** the colour card's bus socket J1 must be its stacking header, with long pins out of the top (see its [README](../colour_video/README.md#check-before-ordering)).

1. Take off the hatch. Unscrew the colour card's four screws and screw in four **M3 × 12 mm male-female brass standoffs** in their place. Their threads go through the colour card into its posts.
2. Lower the sound card on, so that its socket underneath goes onto the colour card's long pins and its holes onto the standoffs. The cut-out at the back goes round the VGA socket.
3. Screw it down with four M3 × 6 mm screws. The VGA / TV switch is still reachable through the cut-out.

**On its own:** it plugs straight onto J10 on the main board's four 11 mm posts, as the colour card does, with M3 × 6 mm screws. Its socket goes on J10's pins 3-20, and pins 1 and 2 stay free.

**The case:** with two cards stacked, the case's back is 13 mm taller than for one: 40 mm inside instead of 27 (see [`case.scad`](../../case/case.scad)'s `BACK_IN`). The case model checks every part on the card against the sloping top. The closest are the front screw heads, 1.3 mm under it. The sound card has no sockets of its own, so the window cover at the back stays as it is.

**Programming the cards:** J2, the sound card's ISP header, is at the back left, reachable through the hatch. The colour card's ISP header is under the sound card, so take the sound card off (four screws) to reprogram the colour card.

## Check before ordering

1. **Build it on a breadboard first.** The firmware runs in the emulator, but the emulator isn't the chip. Listen for clicks and hum, and check the level on BUS_AUDIO: it swings 0-5 V like the buzzer's pin, before R15.
2. **The stack's heights.** The colour card's stacking header has to put 9-10 mm of pin above that card. This card's socket starts 3.5 mm above it on 12 mm standoffs, and takes up to 6.5 mm of pin. Measure the header and the socket you buy. With a different standoff, the case needs `STACK_POST` changed and rebuilt.
3. **Heights on the card:** U1 is soldered straight to the board with no socket (4.6 mm at most). The 22 pF and 100 nF are 3 mm discs, no more than 5 mm tall. C3 is a 10 µF 16 V radial ceramic, no more than 6 mm tall. J2 is an ordinary 2×3 header. Resistors and the diode lie flat.
4. **The crystal:** 20 MHz in an HC49/4H (low-profile) case. The ATmega328P is rated for 20 MHz at 5 V.
5. **The filter:** R2, R3 1 kΩ and C6, C7 10 nF. They're plain values; change them to taste.

## Checked

- **Schematic:** KiCad's electrical rules check reports nothing. KiCad's netlist matches `tools/design.py` on all 56 connected pins.
- **Board:** two layers, fully routed. The design rules check finds no errors, no warnings and no unconnected pads.
- **The fit:** J1 sits pin for pin over the colour card's J1 pins 3-20 (bus pin n at the colour card's J1 pin n), and so over J10's. Its holes are over the colour card's. The cut-out clears the VGA socket's courtyard and the switch. The case model (`case/case.scad`, with `SOUND_CARD = true`) has both cards stacked and checks the room over this one.
- **The firmware, in the emulator:** `run.py`'s bench, and `emulator/check.py`'s sound tests. Those run BASIC's `SOUND`, `PLAY`, `ENVELOPE`, `QUIET`, `TONE`, Esc and `TRIO.BAS` with the card in, measure the pitch of what comes out, and run the same commands without the card.

Not checked: anything on real parts. Nobody has built one, so the sound's level, its noise and hum, the filter, and the real chip's SPI timing are untested. The emulator follows the datasheet's timers, PWM and SPI, but it's not the chip.

## Files

| File | What it is |
|---|---|
| `SOUND_CARD.kicad_pro`, `.kicad_sch`, `.kicad_pcb` | The KiCad 9 project |
| `SOUND_CARD_schematic.pdf` | The schematic |
| `SOUND_CARD_BOM.csv` | The parts list |
| `images/` | The card, rendered from the top, the bottom and at an angle |
| `firmware/sound_card/` | The card's firmware |
| `firmware/run.py` | Builds the firmware and runs it on the emulated card |
| `tools/design.py` | The design: parts, nets, the schematic and board positions, the outline |
| `tools/build.sh` | Builds everything with the main board's generators (`hardware/rev2/tools`) pointed at this design. Routing needs Java 25 and Freerouting 2.6, as for the main board: `JAVA=... FREEROUTING_JAR=... sh tools/build.sh` |
