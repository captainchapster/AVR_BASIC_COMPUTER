# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

AVR_BASIC_COMPUTER is a TinyBasic Plus v0.18 interpreter running on an ATmega 1284p microcontroller. It provides an interactive BASIC REPL with composite video output (TVout) and PS2 keyboard input.

## Build & Deploy

This is an Arduino sketch (`.ino`). The sketch file must match the folder name — build via:

- **Arduino IDE**: Open `AVR_BASIC_COMPUTER.ino`, select ATmega 1284p board, compile and upload.
- **Arduino CLI**:
  ```sh
  arduino-cli compile --fqbn arduino:avr:mega AVR_BASIC_COMPUTER.ino
  arduino-cli upload -p <PORT> --fqbn arduino:avr:mega AVR_BASIC_COMPUTER.ino
  ```

No automated tests exist. All testing is manual via physical hardware (PS2 keyboard + composite video monitor).

## Compile-time Configuration

All features are toggled via `#define` near the top of `AVR_BASIC_COMPUTER.ino`. To enable a feature, uncomment its line:

| Define | Default | Effect |
|---|---|---|
| `ENABLE_EEPROM` | on | Internal/external EEPROM save/load |
| `ENABLE_EAUTORUN` | on | Auto-run EEPROM program on boot |
| `ENABLE_FILEIO` | off | SD card file I/O (+9KB flash) |
| `ENABLE_AUTORUN` | off | Auto-run `autorun.bas` from SD |
| `ENABLE_TONES` | off | Piezo buzzer support (+1.5KB flash) |

## Memory

On boot the interpreter prints `N bytes free` — this is the BASIC program space.  
Previous reading was **7732 bytes free** at 208px wide. The framebuffer was widened to 240px (+896 bytes heap), so the new expected reading is **~6836 bytes free** — but this needs field-calibration after the next flash (boot, note N, then follow the `kRamStaticUsage` recalibration comment in the sketch).  
See the `kRamStaticUsage` comment in the sketch for recalibration instructions.

## Architecture

The entire interpreter is a single file: **`AVR_BASIC_COMPUTER.ino`**.

### Memory Layout (flat byte array `program[]`)
```
[ Program lines ] [ Stack (FOR/GOSUB frames) ] [ Variables A–Z (26×2 bytes) ]
```
- `program_start`, `program_end`: bounds of stored BASIC program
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

The main interpreter loop (`loop()`, ~lines 971–1940) is implemented with C `goto` labels rather than a while/switch loop. This is intentional for the AVR's constrained execution model.

### Key Subsystems

**Lexer/Keyword dispatch** — `scantable()` matches against PROGMEM keyword tables (`keywords[]`, `func_tab[]`, `relop_tab[]`). Keywords use a terminator-bit encoding (MSB set on last byte).

**Expression evaluator** — Recursive descent with four precedence levels:
- `expr4()`: literals, variables, functions, parentheses
- `expr3()`: `*` `/`
- `expr2()`: `+` `-`, unary minus
- `expression()`: relational operators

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
