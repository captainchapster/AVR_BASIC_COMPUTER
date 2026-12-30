# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

AVR_BASIC_COMPUTER is a TinyBasic Plus-derived interpreter (currently v1.12) running on an ATmega 1284p microcontroller. It provides an interactive BASIC REPL with composite video output (TVout) and PS2 keyboard input.

## Build & Deploy

This is an Arduino sketch (`.ino`). The sketch file must match the folder name — build via:

- **Arduino IDE**: Open `AVR_BASIC_COMPUTER.ino`, select ATmega 1284p board, compile and upload.
- **Arduino CLI**:
  ```sh
  arduino-cli compile --fqbn MightyCore:avr:1284 .
  arduino-cli upload -p <PORT> --fqbn MightyCore:avr:1284 .
  ```

`python flash.py` builds with the board options fixed in `emulator/build.py` (`BOARD_OPTIONS`) and flashes through a USBasp on the ISP header; `--check` only reads the chip. Flashing writes to the user's real chip: only run it when they ask.

The board package is MightyCore; on a manual install the FQBN is `MightyCore-master:avr:1284` (check with `arduino-cli board listall 1284`).

Run `python tests/run.py` after every change to the sketch: it runs the interpreter on the PC against simulated hardware (add cases to `tests/cases.py`; `--fuzz 25` runs random programs). Then run `python emulator/build.py` and `python emulator/check.py`: the same scripts on the real firmware on an emulated ATmega1284p, which also covers RAM, stack depth, interrupts and timing. Expected differences are listed in `check.py`. `emulator/build/avremu.exe` opens the emulator in a window. The SD card isn't emulated, and the real keyboard, video and sound still need checking on the physical machine.

## Compile-time Configuration

All features are toggled via `#define` near the top of `AVR_BASIC_COMPUTER.ino`. To enable a feature, uncomment its line:

| Define | Default | Effect |
|---|---|---|
| `ENABLE_EEPROM` | on | Internal/external EEPROM save/load |
| `ENABLE_FILEIO` | off | SD card file I/O (+11KB flash, 1100 bytes less BASIC memory). The tests still cover it: `run.py` builds a second PC rig with it on for the SD cases |
| `ENABLE_TONES` | on | Piezo buzzer support (+1.5KB flash) |

## Memory

On boot the interpreter prints `N bytes free` — this is the BASIC program space.  
Current reading: **~6799 bytes free** on the TV (ATmega 1284p @ 16 MHz, 208×224 framebuffer, font6x8, ENABLE_TONES + 26 string vars on; 5699 with ENABLE_FILEIO), and 12624 with the colour card as the display. The TV's picture (`TV_FB_SIZE`, 5825 bytes) is the bottom of `program[]`, under `program_start`, and is started with TVout's `render_setup()` instead of `TV.begin()`, which would take it from the heap. With the card TVout never runs and `program_start` is `program`; when the card is lost, `tv_takeover()` moves the program up at the prompt. The framebuffer is locked at 26 bytes/row (208px) — 28+ bytes/row causes render_line3c to overrun the 1024-cycle Timer1 period, locking out Timer0 ISR and breaking millis()/delay() timing.  
See the `kRamStaticUsage` comment in the sketch for recalibration instructions.

## Architecture

The sketch is split into `.ino` files. The Arduino tools join them into one file, the main one first and then the others in alphabetical order, so every file can use the interpreter's static functions and variables. The PC rig joins them the same way (`tests/host/join.py`).

| File | What it holds |
|---|---|
| `AVR_BASIC_COMPUTER.ino` | settings (`#define`s), keyword tables, error messages, globals, core helpers, and `loop()`: the interpreter itself |
| `apps.ino` | the built-in `WORDPRO` and `SHEET` |
| `boot.ino` | `setup()`, the boot screen and banner, SETTINGS load/save/apply |
| `clock.ino` | the Rev 2 board's DS1307 clock chip on I2C: `TIME`, `DATE`, `TIME$`, `DATE$`, `HOUR()`...`YEAR()`, with its own polled I2C driver (no RAM) |
| `colour.ino` | the colour video card on the system bus: finding it, `col_byte()`, `col_read()` (POINT), and choosing the display at power-on: `disp_start()` makes the card the display if it answers (`COL_SCREEN` in GPIOR0) and TVout is never started; `tv_start()` starts TVout, with a key held at power-on or when the card is lost |
| `display.ino` | one set of calls for the screen in use, the TV or the card: `disp_cols()`/`disp_rows()`, `disp_at()`, `disp_clear()`, `disp_scroll()`, `disp_flip()` (the cursor), `con_putc()` (the console), the `scr_*` drawing, and the full-screen tools' grid (`disp_tcols()`, `disp_put()`, `disp_block()`, `disp_text()`, `disp_page()`...). `g_cur_x`/`g_cur_y` are the console's column and row on both |
| `editor.ino` | the cursor and the line editor `getln()` |
| `expr.ino` | number and string expressions (`expression()`...`expr4()`, `str_expr()`, `str_term()`) |
| `graphics.ino` | clipped pixel, line and circle drawing |
| `io.ino` | PS/2 keyboard, key queue, `inchar()`/`outchar()` |
| `sound.ino` | the Rev 2 board's sound chip, a second AVR (SPI on BUS_CS2, ready on BUS_GPIO2, reset on PD4): finding it at power-on (`SND_FITTED` in GPIOR0) and programming it with `sound_fw.h` when it's new or out of date (`emulator/build.py` writes that header from its firmware), `SOUND`, `ENVELOPE`, `PLAY`, `QUIET`, `PLAYING()`, and `TONE` routed to it; without the card `SOUND` and `PLAYING(0)` use the buzzer |
| `storage.ino` | EEPROM slots, filenames, SD card |
| `tokens.ino` | `crunch()`, `untoken()`, `tok_name()` |

Rules for the files:
- A prototype of every function goes in front of the first function in the main file, so functions can be called from any file. A struct used in a function's parameters must be declared before that point (`struct wp_t;`...).
- A global variable, `#define` or table used in more than one file goes in the main file: the other files come after it, so what they define is visible only below it in the same file and in files later in the alphabet.
- The demos (in the main file) and the programs in `programs/` run on the TV (208×224, 34×28 with the default font) and the colour card (256×192, 32×24): they take sizes from `SCRW()`, `SCRH()`, `PIXW()` and `PIXH()`, keep text to 32 columns, and `emulator/check.py` runs each on the card.
- Keep text in flash (`PSTR`) and add no global variables: RAM belongs to `program[]`. The apps use the free BASIC memory (`program_end` to `arrays_top`) for their documents.

### Memory Layout (flat byte array `program[]`)
```
[ Program lines ] [ Arrays / Sprites ] [ Strings A$–Z$ (26×33 bytes) ] [ Variables A–Z (26×2 bytes) ] [ Stack (FOR/GOSUB/WHILE frames) ]
```
- `program_start`, `program_end`: bounds of stored BASIC program. On the TV, `program_start` is `program + TV_FB_SIZE`: the TV's picture is below it
- `arrays_top`: high-water mark for array/sprite allocation (starts at `string_begin`, grows downward)
- `string_begin`: 26 string variables A$–Z$, each 33 bytes (32 chars + null)
- `variables_begin`: 26 signed 16-bit integer variables, indexed by letter
- `sp1`: software stack pointer (grows downward from `stack_limit`)

### Execution Flow
```
setup() → loop()
  → warmstart (reset state)
  → prompt (read line via getln())
  → parse line number → insert/replace in program, or execute directly
  → interperateAtTxtpos (keyword dispatch via scantable())
  → execnextline / goto handling
```

The main interpreter loop (`loop()`) is implemented with C `goto` labels rather than a while/switch loop. This is intentional for the AVR's constrained execution model.

### Key Subsystems

**Lexer/Keyword dispatch** — `scantable()` matches against PROGMEM keyword tables (`keywords[]`, `func_tab[]`, `relop_tab[]`). Keywords use a terminator-bit encoding (MSB set on last byte).

**Tokens** — `crunch()` replaces keywords with one-byte tokens (0x80 and up, one run per table in `tok_tables`) when a line is entered; `untoken()` spells them out for LIST, EDIT, error lines and saving, so saved programs are plain text. `scantable()` matches a token first and falls back to text, which INPUT replies and DATA items still are. Code that inspects program text directly must compare tokens (`TOK_ELSE`, `TOK_THEN`, `TOK_DATA`...), never keyword spellings.

**Expression evaluator** — Recursive descent with five precedence levels:
- `expr4()`: literals, variables, functions, parentheses
- `expr3()`: `*` `/`
- `expr2()`: `+` `-`, unary minus
- `expr_relop()`: relational operators, including string comparisons
- `expression()`: bitwise `AND` / `OR`

**String expressions** — `str_expr()` (terms joined with `+`) and `str_term()` (literals, variables, `LEFT$` etc.) write into a caller-supplied `STRING_SIZE` buffer. `expression()` and `str_expr()` check `stack_free()` because nesting recurses on the ~2 KB C stack.

**Errors** — `fail(ERR_x)` records the first error of a statement in `expression_error`; in `loop()` use `FAIL(ERR_x)`, or `goto qwhat` for a syntax error. Messages are in `err_msgs`, in enum order.

**Line editor** — `getln()` with `ln_goto()` / `ln_draw()`: insert-mode editing of a line that may wrap over several rows and scroll. `EDIT` preloads the line into the prompt buffer and passes its length to `getln()`.

**I/O abstraction** — `inStream`/`outStream` select the active channel:
- `kStreamSerial`: PS2 keyboard / serial terminal
- `kStreamEEProm`: internal or external SPI EEPROM (25LC640)
- `kStreamFile`: SD card (when `ENABLE_FILEIO`)

**Stack frames** — Two struct types pushed/popped on the software stack:
- `stack_for_frame`: FOR loop state (variable, terminal value, step, return position)
- `stack_gosub_frame`: GOSUB return address

### Hardware Dependencies
- **TVout** library: composite video output (PAL 720×480)
- **PS2uartKeyboard**: PS2 keyboard via UART
- **spieeprom**: external 25LC640 EEPROM over SPI
- Pin 9: selects internal vs. external EEPROM (HIGH = external)
- Pin 15: piezo buzzer (if `ENABLE_TONES`)
- Pin 4: SD card chip select
