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

- **U5, an ATmega328P,** runs on the CPU's clock: the CPU's crystal oscillator runs at full swing, and its XTAL2 drives U5's XTAL1, so the board has one 16 MHz crystal (Y1) for both. U5 adds up the four voices 19536 times a second (every 819 cycles) into one 8-bit sample. Each voice has a 16-bit phase, its wave, and an envelope level stepped every millisecond. Noise comes from a 16-bit shift register clocked at the note's pitch.
- **The sample goes out as PWM:** timer 0 at 62.5 kHz on PD6. **R25 and C23** (1 kΩ, 10 nF) are a 16 kHz low-pass that smooths it. **R26** (100 kΩ) then mixes it into the amplifier's input with the CPU's PD7 (R14) and a card's BUS_AUDIO (R15). C12 there is another low-pass, at about 5 kHz with the three 100 kΩ in parallel, and RV1 is the volume.
- **The main computer talks to it over SPI.** The chip is a slave on the same SPI lines as the system bus and the memory card, selected by BUS_CS2 (the CPU's PB3, pulled up by R11). It sends back BUS_GPIO2 (the CPU's PC3, high while it has room for bytes) and a status byte with every byte. Those two bus pins are the sound chip's, so a card must leave them alone. See [Talking to it](#talking-to-it).
- **The CPU programs it.** Its reset is on the CPU's PD4 (R24 pulls it up). The main firmware carries the sound chip's firmware, and at power-on it writes it in if the chip is new or holds another version: see [Programming it](#programming-it). A reset of the main computer leaves the sound chip alone; BASIC stops it with a command instead.

The sound takes about a third of the chip's time (30% in the emulator, with all four voices on). The rest is for reading bytes and stepping envelopes and tunes.

## Talking to it

The main computer sends bytes in SPI mode 0 while BUS_CS2 is low, only while BUS_GPIO2 is high, with 10 µs between them: the chip spends about 8 µs of its time on each byte, and bytes any closer would hold up its sample interrupt. The chip drops BUS_GPIO2 when its 256-byte buffer is three-quarters full, which happens only while a voice's queue of 32 notes is full and the chip is waiting for a note to finish. Every byte the chip sends back is its status: `0x40`, plus `1 << v` for each voice `v` that is sounding or has notes queued, plus `0x10` while it still has bytes it is waiting to put into a full queue.

| Command | Bytes after it | What it does |
|---|---|---|
| `0x00` | | Nothing: a status poll |
| `0x01` | v, f (2), ms (2), vol | Queue a note on voice v: f Hz (0 is a rest), ms milliseconds, volume 0-15 |
| `0x02` | v, f (2), ms (2), vol | The same, at once: the voice's queue is emptied first (`TONE`) |
| `0x03` | v, wave, a (2), d (2), s, r (2) | The voice's wave and envelope (`ENVELOPE`) |
| `0x04` | v, n, n bytes of text | Play text on voice v (`PLAY`) |
| `0x05` | v | Stop voice v and empty its queue; v of 4 or more stops them all |
| `0x06` | | Everything back as at power-on |
| `0x07` | n (2) | The CRC-16 of the first n bytes of its flash. The next two bytes it sends back are the CRC, low byte first, instead of the status |

Words are sent low byte first. **Stop:** BUS_CS2 taken low and high again with no byte sent in between. The chip empties its buffer, drops the command it was reading, and stops every voice. It does this even while it is waiting for room in a queue. BASIC sends it for `QUIET`, for Esc, on errors and at start-up. At start-up BASIC looks for the chip (a status byte with `0x40` set), and then sends stop and `0x06`.

## The firmware

[`firmware/sound_chip/sound_chip.ino`](firmware/sound_chip/sound_chip.ino) is built with the Arduino IDE's own AVR core, as an Uno with its clock set to 16 MHz. It's 4.7 KB of flash and 1.3 KB of RAM. `python hardware/rev2/sound/firmware/run.py` builds it and runs it on an emulated ATmega328P. The bench sends four voices and a long tune at the main computer's top speed, checks that no byte is lost, that the sample interrupt is never held up past half its time, and that a stop silences it, and writes what it played to `emulator/build/sound_test.wav`. `emulator/build.py` builds it too, for the emulator's sound chip (F4 or `--sound`; see the [emulator's README](../../../emulator/README.md)), and writes it into `sound_fw.h` in the sketch, for the main firmware to carry.

## Programming it

There's nothing to do: put a new ATmega328P in U5's socket and switch on. The CPU programs it through the same SPI lines it talks to it on. It doesn't need a programmer or a second header, and the only ISP header on the board, J8, is the CPU's.

At power-on the main firmware asks the chip for the CRC of its flash (command `0x07`) and compares it with the firmware it carries. If the chip doesn't answer (it's new) or the CRC differs (it holds another version), the firmware puts `WRITING THE SOUND CHIP` at the bottom of the screen and:

1. holds PD4 low, which holds the chip in reset, and sends the AVR's Programming Enable. The chip then listens to the SPI as a programmer would talk to it. Nothing else on the bus listens, as their chip selects are high. The colour card's AVR isn't in reset, so it ignores the SPI.
2. checks the signature is an ATmega328P (1E 95 0F), and does nothing more if it isn't;
3. erases it and writes the firmware a page at a time, polling until each page is written;
4. sets the fuses if they differ: `lfuse E0` (its clock from XTAL1, not divided by 8), `hfuse D9` (reset pin and ISP kept, no boot loader), `efuse FD` (brown-out reset at 2.7 V);
5. lets PD4 go, and looks for the chip again.

A new chip runs at 1 MHz on its own oscillator until its fuses are set, so the first time the SPI runs at 125 kHz and it takes about 1.5 s. An update, with the chip already on the CPU's clock, runs at 1 MHz and takes about a third of a second. Updating the main firmware with `flash.py` updates the sound chip at the next power-on. On a rev 1 board, or with the socket empty, the check takes about 100 ms and nothing is written.

The chip can also be programmed by hand (a USBasp on a breadboard, or an Uno as ISP) with `emulator/build/sound/sound_chip.ino.hex` and the fuses above, before it goes in the socket.

## Check before ordering

1. **Build it on a breadboard first.** The firmware runs in the emulator, but the emulator isn't the chip. Listen for clicks and hum, and check the level at C23: it swings about 0-5 V, like the CPU's PD7 before R14.
2. **The shared clock:** U5's XTAL1 is driven by the CPU's XTAL2, over a short track. That needs the CPU's oscillator in full swing mode (its `lfuse F7`, which `flash.py` sets), the mode the datasheet gives for driving other clock inputs. Check on a scope that the CPU still starts reliably and the TV picture is steady with U5 fitted. If the CPU's crystal is ever changed (to 20 MHz, say), the sound firmware's clock (`build.f_cpu` in `run.py`) has to change with it.
3. **Under the card:** U5 in its socket is about 8 mm tall, under the card's 11 mm posts. The case model checks every part under the card.
4. **The filter:** R25 1 kΩ and C23 10 nF. They're plain values; change them to taste. R26 sets the sound chip's level against the buzzer's and a card's.

## Checked

- **Schematic and board:** part of the main board's checks (see its [README](../README.md#checked)).
- **The firmware, in the emulator:** `run.py`'s bench, and `emulator/check.py`'s sound tests. Those run BASIC's `SOUND`, `PLAY`, `ENVELOPE`, `QUIET`, `TONE`, Esc and `TRIO.BAS` with the chip in, measure the pitch of what comes out, and run the same commands without the chip.
- **The programming, in the emulator:** the emulated chip has the AVR's serial programming mode (chip erase, the page buffer, fuses, signature, the busy poll), its clock from its fuses, and garbles bytes sent faster than a quarter of its clock, as the real chip does. `check.py` starts it blank (`--sound-blank`) and with another build in it (`--sound-old`), and checks it is written, its fuses set, and that it then plays.

Not checked: anything on real parts. Nobody has built one, so the sound's level, its noise and hum, the filter, the shared clock, the real chip's SPI timing and the programming on a real chip are untested. The emulator follows the datasheet's timers, PWM and SPI, but it's not the chip.

## Files

| File | What it is |
|---|---|
| `firmware/sound_chip/` | The chip's firmware |
| `firmware/run.py` | Builds the firmware and runs it on the emulated chip |

The chip's parts (U5, C21-C23, R24-R26) are in the main board's [tools/design.py](../tools/design.py), with everything else. The firmware the CPU carries is `sound_fw.h` in the sketch's folder; `emulator/build.py` writes it.
