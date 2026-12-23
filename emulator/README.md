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
| **Ctrl+V** | Type the clipboard in, waiting for BASIC to be ready before each line |

The title bar shows the speed. 100% means the emulated chip runs exactly as fast as the real one.

## What is emulated

- **Screen:** TVout's 208×224 picture, drawn with the pixel shape of a PAL TV (wider than tall, so circles look oval as they do on the real screen).
- **Keyboard:** PS/2 scan codes, sent one byte per millisecond, including the start-up handshake.
- **Sound:** the speaker pin, through your PC's sound card.
- **Storage:** the internal 4 KB EEPROM and the 8 KB memory card, including their write times. Both are kept in `emulator/saves/` between runs.
- **Not emulated:** the SD card. `SAVE`, `LOAD` and `FILES` report `SD CARD NOT READY`.

## Checking the firmware on the emulated chip

```
python emulator/check.py
```

This runs every script in `tests/cases.py` on the emulator and compares the final screen with the PC test rig (`tests/run.py`). The PC rig compiles the interpreter for Windows, so it can't show problems that only happen on the chip: running out of the 16 KB of RAM or the stack, AVR compiler behaviour, interrupts and timing. The check lists the cases that are expected to differ and why, and fails if any other case differs. Set `AVREMU` to the path of another `avremu.exe` to check with that build.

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

Script lines use the vocabulary of `tests/cases.py`. A plain line is typed and followed by Enter. The special lines are `@esc`, `@up`, `@down`, `@enter`, `@left N`, `@right N`, `@bs N`, `@tab`, `@pgup`, `@pgdn`, `@key TEXT` (text without Enter, typed fast, a key every 2 ms) and `@wait N` (let N emulated milliseconds pass). Nothing is typed before the first prompt. Before each line the emulator waits until BASIC is at its prompt, or until a running program checks the keyboard. A run ends when everything is typed and BASIC is back at its prompt, so end a script that runs a program with `@esc`. `@card out` and `@card in` pull the memory card out or put it in at that point of the script; `@card out N` pulls it out N ms after the line before it is typed, while that line is still running. Options: `--card` inserts the memory card, `--jumper` holds MEM_SELECT (pin 9) high with no card in, as the jumper does on the board, `--timeout S` sets the most emulated seconds to run (default 120), and `--shot FILE.bmp` saves the final screen as a picture.

These environment variables help with debugging the firmware:

| Variable | Prints |
|---|---|
| `EMU_STATS=1` | Emulated time and speed |
| `EMU_SOUND=1` | How long the speaker played, and at what frequency |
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
| `avr.h` | The ATmega1284p: the instruction set, ports, timers 0–2, USART0, SPI, EEPROM, ADC and interrupts |
| `machine.h` | The board: loading the firmware, the PS/2 keyboard, the memory card, the speaker, reading the screen, and typing text in |
| `main.cpp` | The Windows program: the window, sound output, the speed limit, and headless mode |
| `build.py` | Builds the firmware and the emulator |
| `check.py` | Compares the emulator with the PC test rig |

The screen is read straight from TVout's framebuffer, found through the `display` symbol in the firmware. The prompt is detected by following calls to `getln()` until it returns.
