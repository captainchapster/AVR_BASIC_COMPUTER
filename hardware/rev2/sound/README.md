# Sound chip (draft)

The [Rev 2 board](../README.md) has a second AVR for sound: U5, an ATmega328P that gives the computer four voices. Each voice is a square, triangle, sawtooth or noise wave, with its own envelope and a queue of notes, so a tune plays on its own while BASIC carries on. The chip makes all of it. There are no sound chips, only the AVR, a crystal and a few resistors and capacitors.

It sits on the main board beside the system bus, under the expansion card, and feeds the board's LM386 amplifier through the same mixer as the CPU's buzzer pin.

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

`SOUND` queues its note after the notes already on that voice, so a loop of `SOUND`s plays as a tune. `TONE`, `TONEW` and `NOTONE` play on voice 0 when the chip is there, and on the buzzer when it isn't (a rev 1 board, or the socket empty). `SOUND` works without the chip too, on the buzzer, one note at a time. `PLAY` and `ENVELOPE` need the chip: without it, `PLAY` says `NO SOUND CHIP`. Esc stops the sound with the program. [`programs/TRIO.BAS`](../../../programs/TRIO.BAS) plays a minuet on all four voices.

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

- **U5, an ATmega328P at 20 MHz (Y3),** adds up the four voices 19531 times a second (every 1024 cycles) into one 8-bit sample. Each voice has a 16-bit phase, its wave, and an envelope level stepped every millisecond. Noise comes from a 16-bit shift register clocked at the note's pitch.
- **The sample goes out as PWM:** timer 0 at 78 kHz on PD6. **R25 and C23** (1 kΩ, 10 nF) are a 16 kHz low-pass that smooths it. **R26** (100 kΩ) then mixes it into the amplifier's input with the CPU's PD7 (R14) and a card's BUS_AUDIO (R15). C12 there is another low-pass, at about 5 kHz with the three 100 kΩ in parallel, and RV1 is the volume.
- **The main computer talks to it over SPI.** The chip is a slave on the same SPI lines as the system bus and the memory card, selected by BUS_CS2 (the CPU's PB3, pulled up by R11). It sends back BUS_GPIO2 (the CPU's PC3, high while it has room for bytes) and a status byte with every byte. Those two bus pins are the sound chip's, so a card must leave them alone. See [Talking to it](#talking-to-it).
- **Its own ISP header, J12 (SOUND ISP),** programs it. D3 holds the main CPU in reset while J12 is in use, so the two never drive the SPI lines at once. R24 pulls its reset up. A reset of the main computer leaves the sound chip alone; BASIC stops it with a command instead.

The sound takes about a quarter of the chip's time (24% in the emulator, with all four voices on). The rest is for reading bytes and stepping envelopes and tunes.

## Talking to it

The main computer sends bytes in SPI mode 0 while BUS_CS2 is low, only while BUS_GPIO2 is high. The chip drops BUS_GPIO2 when its 256-byte buffer is three-quarters full, which happens only while a voice's queue of 32 notes is full and the chip is waiting for a note to finish. Every byte the chip sends back is its status: `0x40`, plus `1 << v` for each voice `v` that is sounding or has notes queued, plus `0x10` while it still has bytes it is waiting to put into a full queue.

| Command | Bytes after it | What it does |
|---|---|---|
| `0x00` | | Nothing: a status poll |
| `0x01` | v, f (2), ms (2), vol | Queue a note on voice v: f Hz (0 is a rest), ms milliseconds, volume 0-15 |
| `0x02` | v, f (2), ms (2), vol | The same, at once: the voice's queue is emptied first (`TONE`) |
| `0x03` | v, wave, a (2), d (2), s, r (2) | The voice's wave and envelope (`ENVELOPE`) |
| `0x04` | v, n, n bytes of text | Play text on voice v (`PLAY`) |
| `0x05` | v | Stop voice v and empty its queue; v of 4 or more stops them all |
| `0x06` | | Everything back as at power-on |

Words are sent low byte first. **Stop:** BUS_CS2 taken low and high again with no byte sent in between. The chip empties its buffer, drops the command it was reading, and stops every voice. It does this even while it is waiting for room in a queue. BASIC sends it for `QUIET`, for Esc, on errors and at start-up. At start-up BASIC looks for the chip (a status byte with `0x40` set), and then sends stop and `0x06`.

## The firmware

[`firmware/sound_chip/sound_chip.ino`](firmware/sound_chip/sound_chip.ino) is built with the Arduino IDE's own AVR core, as an Uno with its clock set to 20 MHz. It's 4.6 KB of flash and 1.3 KB of RAM. `python hardware/rev2/sound/firmware/run.py` builds it and runs it on an emulated ATmega328P. The bench sends four voices and a long tune at the main computer's top speed, checks that no byte is lost and that a stop silences it, and writes what it played to `emulator/build/sound_test.wav`. `emulator/build.py` builds it too, for the emulator's sound chip (F4 or `--sound`; see the [emulator's README](../../../emulator/README.md)).

**Programming it:** a USBasp on J12, the 2×3 header marked SOUND ISP, beside the chip. It's under the expansion card, so take the hatch and the card off first (four screws). A new ATmega328P runs at 1 MHz from its own oscillator, so set the fuses first, with the USBasp slowed down (`-B 10`):

```
avrdude -c usbasp -p m328p -B 10 -U lfuse:w:0xF7:m -U hfuse:w:0xD9:m -U efuse:w:0xFD:m
avrdude -c usbasp -p m328p -U flash:w:emulator/build/sound/sound_chip.ino.hex:i
```

`lfuse F7` is the 20 MHz crystal at full swing, not divided by 8. `hfuse D9` keeps the reset pin and ISP and has no boot loader. `efuse FD` resets the chip below 2.7 V. The main computer is held in reset while the USBasp is plugged in. Unplug it afterwards. The chip can also be programmed in an Arduino Uno or a programmer's socket and then put in U5's socket.

## Check before ordering

1. **Build it on a breadboard first.** The firmware runs in the emulator, but the emulator isn't the chip. Listen for clicks and hum, and check the level at C23: it swings about 0-5 V, like the CPU's PD7 before R14.
2. **The crystal:** 20 MHz in an HC49/4H (low-profile) case. The ATmega328P is rated for 20 MHz at 5 V.
3. **Under the card:** U5 in its socket is about 8 mm tall, under the card's 11 mm posts. The case model checks every part under the card.
4. **The filter:** R25 1 kΩ and C23 10 nF. They're plain values; change them to taste. R26 sets the sound chip's level against the buzzer's and a card's.

## Checked

- **Schematic and board:** part of the main board's checks (see its [README](../README.md#checked)).
- **The firmware, in the emulator:** `run.py`'s bench, and `emulator/check.py`'s sound tests. Those run BASIC's `SOUND`, `PLAY`, `ENVELOPE`, `QUIET`, `TONE`, Esc and `TRIO.BAS` with the chip in, measure the pitch of what comes out, and run the same commands without the chip.

Not checked: anything on real parts. Nobody has built one, so the sound's level, its noise and hum, the filter, and the real chip's SPI timing are untested. The emulator follows the datasheet's timers, PWM and SPI, but it's not the chip.

## Files

| File | What it is |
|---|---|
| `firmware/sound_chip/` | The chip's firmware |
| `firmware/run.py` | Builds the firmware and runs it on the emulated chip |

The chip's parts (U5, Y3, C19-C23, R24-R26, D3, J12) are in the main board's [tools/design.py](../tools/design.py), with everything else.
