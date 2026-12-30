# Emulator

A Windows emulator of the AVR BASIC Computer. It runs the real firmware, the same `.elf` file that gets flashed to the board, on an emulated ATmega1284p at 16 MHz. Programs run at the speed they run on the real machine, because every instruction, timer and interrupt is counted in clock cycles, including the time TVout spends drawing the screen.

## Building and running

You need the same tools as for the board and the PC tests: the Arduino IDE 2 (or arduino-cli) with MightyCore, and MSYS2's mingw-w64 g++.

```
python emulator/build.py --run
```

This compiles `AVR_BASIC_COMPUTER.ino` exactly as for the real board, builds the emulator, and opens it. Run it again after changing the sketch. Without `--run` it only builds. Afterwards you can start `emulator\build\avremu.exe` directly.

To type a program in when the computer has started, give its file name: `avremu.exe programs\INVADERS.BAS`. You can also drop a file onto the window.

## Keys

| Key | Does |
|---|---|
| Your keyboard | Acts as the PS/2 keyboard, US layout |
| **F12** | Speed limit on or off. Off runs as fast as your PC can, about 8× real speed |
| **F11** | Reset, like the reset button |
| **F9** | Insert or remove the 25LC640 memory card in the STORAGE socket. With the jumper off, pin 9 goes high and low with it, as if the card itself selected it |
| **F8** | The MEM_SELECT jumper on or off. On, pin 9 stays high with the card out, as on the board: the card commands then say `NO MEMORY CARD`. Off, a pulled-out card means the internal EEPROM is used |
| **F7** | Put the Rev 2 board's clock chip in or take it out. Out, as on the Rev 1 board, `TIME` and `DATE` say `NO CLOCK` |
| **F6** | Put the colour video card in or take it out. In, its screen shows beside the main one; out, the main TV takes over as the display, and `INK`, `PAPER` and `BORDER` say `NO COLOUR CARD`. Putting it back in restarts it, as power to a card would; the computer uses it again from its next power-on |
| **F4** | Put the sound chip in or take it out. In, `SOUND`, `PLAY` and `ENVELOPE` play its four voices, and `TONE` goes to it; out, they play on the buzzer, and `PLAY` says `NO SOUND CHIP`. As with the colour card, the computer uses it again from its next power-on |
| **F5** | Flick the colour card's VGA / TV switch. The card changes over within a few frames, and its screen beside the main one shows what a VGA monitor or a TV would. The title bar says which |
| **Ctrl+V** | Type the clipboard in, waiting for BASIC to be ready before each line |

The title bar shows the speed. 100% means the emulated chip runs exactly as fast as the real one.

## What is emulated

- **Screen:** TVout's 208×224 picture, drawn with the pixel shape of a PAL TV (wider than tall, so circles look oval as they do on the real screen).
- **Keyboard:** PS/2 scan codes, sent one byte per millisecond, including the start-up handshake.
- **Sound:** the speaker pin, through your PC's sound card.
- **Storage:** the internal 4 KB EEPROM and the 8 KB memory card, including their write times. Both are kept in `emulator/saves/` between runs.
- **The clock chip:** the Rev 2 board's DS1307 on the chip's I2C unit (TWI), with its 1 Hz output on PC2. In the window it is in, and starts at the PC's time; a time BASIC sets is kept in `emulator/saves/clock.bin`, against the PC's clock, as its coin cell would keep it. In headless runs it is out unless `--rtc now` or `--rtc 2026-12-29T10:00:00` is given. The TWI unit is polled only: its interrupt isn't modelled.
- **The colour video card** (`hardware/rev2/cards/colour_video`), on the system bus: a second ATmega1284P at 20 MHz running the card's own firmware (`emulator/build/card.elf`, which `build.py` builds), five of its cycles to four of the main chip's. Its SPI, BUS_GPIO1 and BUS_IRQ are wired to the main chip, and each byte reaches it when its eighth bit would. Its picture is what its pins put out, cycle by cycle, through the colour latch, the ink/paper switch and the resistor DAC: a VGA monitor's 640 × 480 with its switch at VGA (the default), or a TV's 4:3 with it at TV (`--card-tv` in headless runs). A saved VGA picture is 256 × 480, a pixel a column and a line a row; a TV one 520 × 576. It is in from the start if `card.elf` is there; F6 takes it out. In headless runs it is out unless `--colour` (or `--colour-shot file.bmp`, which saves its picture) is given. Headless runs print its screen as text after the TV's, under `<COLOUR SCREEN>`. A byte the card has no time to read before the next one comes is reported as `<COLOUR CARD LOST n BYTES>` (with `EMU_DEBUG` set, the card's timer count and PC when it happened). With the card in, the headless typist types a key every 25 ms, not every 2: on the colour screen a key can wait 12 ms for the card's picture, so keys typed faster than any person types would fill the keyboard's buffer. With both chips, the emulator needs about twice the PC it did.
- **The sound chip** (`hardware/rev2/sound`), on the Rev 2 board: an ATmega328P on the main chip's 16 MHz running its firmware (`emulator/build/sound.elf`, which `build.py` builds), cycle for cycle with the main chip, with BUS_CS2 on its SS (and its pin-change interrupt, for the stop pulse) and BUS_GPIO2 from its PD7. Its PWM pin is averaged over each sample, smoothed by a low-pass filter standing in for its RC stage and the main board's C12, and mixed with the buzzer's pin into the PC's sound. It is in from the start in the window, if `sound.elf` is there; in headless runs only with `--sound`. `EMU_WAV=file.wav` saves what a headless run played. The chip runs as an ATmega328P: its 2 KB of RAM and its interrupt vectors, with pin-change interrupts on port B. Its reset is the main chip's PD4: held low, it is in the AVR's serial programming mode (chip erase, the page buffer, the fuses, the signature, the busy poll), its clock comes from its fuses as on the chip, and SPI bytes faster than a quarter of that clock are garbled. `--sound-blank` starts it new, with nothing in its flash and its factory fuses, and `--sound-old` with another build in it, so the main firmware programs it at power-on; a headless run then prints `<SOUND CHIP PROGRAMMED: N PAGES, FUSES ...>`.
- **Not emulated:** the SD card. `SAVE`, `LOAD` and `FILES` report `SD CARD NOT READY`.

## Checking the firmware on the emulated chip

```
python emulator/check.py
```

This runs every script in `tests/cases.py` on the emulator and compares the final screen with the PC test rig (`tests/run.py`). The PC rig compiles the interpreter for Windows, so it can't show problems that only happen on the chip: running out of the 16 KB of RAM or the stack, AVR compiler behaviour, interrupts and timing. The check lists the cases that are expected to differ and why, and fails if any other case differs. It also has tests of its own for the colour card, read off the card's picture: the console and the tools on it, finding it at power-on and losing it, and every demo and every program in `programs/` run on it without an error. Set `AVREMU` to the path of another `avremu.exe` to check with that build.

## Speed check against the real board

Type this on both the real computer and the emulator, and compare the times:

```
10 T=MILLIS()
20 FOR I=1 TO 1000: A=A+I*2: NEXT I
30 PRINT MILLIS()-T;" MS"
RUN
```

The emulator gives **2123 MS** with firmware v1.1. If the real board differs by more than a few percent, the emulator's timing needs looking at.

## Running without a window

For scripts and tests, `--headless` types what it reads from standard input and prints the final screen as text:

```
echo PRINT 2+3 | emulator\build\avremu.exe --headless
```

Script lines use the vocabulary of `tests/cases.py`. A plain line is typed and followed by Enter. The special lines are `@esc`, `@up`, `@down`, `@enter`, `@left N`, `@right N`, `@bs N`, `@tab`, `@pgup`, `@pgdn`, `@key TEXT` (text without Enter, typed fast, a key every 2 ms, or 25 ms with the colour card in) and `@wait N` (let N emulated milliseconds pass). Nothing is typed before the first prompt. Before each line the emulator waits until BASIC is at its prompt, or until a running program checks the keyboard. A run ends when everything is typed and BASIC is back at its prompt, so end a script that runs a program with `@esc`. `@reset` switches the computer off and on again, keeping the EEPROM, the memory card and the clock; nothing is typed until the new prompt, or 3 s on. `@colour out` and `@colour in` take the colour card out or put it in, `@sound out` and `@sound in` the sound chip, and `@card vga` and `@card tv` flick its switch. `@card out` and `@card in` pull the memory card out or put it in at that point of the script; `@card out N` pulls it out N ms after the line before it is typed, while that line is still running. Options: `--card` inserts the memory card, `--jumper` holds MEM_SELECT (pin 9) high with no card in, as the jumper does on the board, `--rtc now` or `--rtc YYYY-MM-DDTHH:MM:SS` fits the clock chip, `--hold-key` holds Space down at power-on (with the colour card in, the TV is then the display), `--card-tv` starts the colour card with its switch at TV, `--sound` fits the sound chip (`--sound-blank` new, `--sound-old` out of date), `--timeout S` sets the most emulated seconds to run (default 120), and `--shot FILE.bmp` saves the final screen as a picture.

These environment variables help with debugging the firmware:

| Variable | Prints |
|---|---|
| `EMU_STATS=1` | Emulated time and speed |
| `EMU_SOUND=1` | How long the speaker played, and at what frequency |
| `EMU_WAV=file.wav` | What a headless run played (the buzzer and the sound chip), as a WAV file |
| `EMU_TONES=1` | Each tone: when it started, how long it lasted, and its frequency |
| `EMU_MUTE=1` | Nothing: the window runs with the sound off |
| `EMU_SNAPS=1` | The screen after each script line |
| `EMU_TRACE=1` | Every keyboard byte sent |
| `EMU_WATCH=40EC` | Every write to that RAM address (hex), with the program counter |
| `EMU_BRK=8CEE` | Registers whenever that flash address (hex) runs |

Addresses come from the firmware's symbol table:
```
avr-nm -S emulator/build/firmware.elf
```

## How it works

| File | Contents |
|---|---|
| `avr.h` | The ATmega1284p: the instruction set, ports, timers 0–2 (with timer 1's buffered compare registers), USART0 (also as an SPI master, cycle by cycle), SPI (master, 8 SPI clocks a byte, and slave, with write collisions), EEPROM, ADC and interrupts |
| `cardemu.cpp` | The colour video card (`hardware/rev2/cards/colour_video`): a second chip, wired to the card's latch and switch, drawn to pictures with timing checks. `python hardware/rev2/cards/colour_video/firmware/run.py` builds and runs it |
| `soundcard.h` | The sound chip: the ATmega328P with its firmware, its ready line and its PWM output |
| `soundemu.cpp` | A bench for the sound chip alone: four voices and a long tune sent at the main computer's top speed, checking the chip's time, lost bytes and the stop. `python hardware/rev2/sound/firmware/run.py` builds and runs it |
| `machine.h` | The board: loading the firmware, the PS/2 keyboard, the memory card, the speaker, reading the screen, and typing text in |
| `main.cpp` | The Windows program: the window, sound output, the speed limit, and headless mode |
| `build.py` | Builds the firmware and the emulator |
| `check.py` | Compares the emulator with the PC test rig |

The screen is read straight from TVout's framebuffer, found through the `display` symbol in the firmware. The prompt is detected by following calls to `getln()` until it returns.
