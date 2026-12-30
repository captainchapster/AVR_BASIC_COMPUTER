# AVR BASIC Computer

[![Tests](https://github.com/captainchapster/AVR_BASIC_COMPUTER/actions/workflows/tests.yml/badge.svg)](https://github.com/captainchapster/AVR_BASIC_COMPUTER/actions/workflows/tests.yml)

A single-chip BASIC computer built on the ATmega 1284p, running a custom TinyBasic Plus interpreter with composite video output and PS/2 keyboard input.

Based on Dan's [AVR BASIC COMPUTER v0.3](https://hackaday.io/project/2428-single-chip-avr-basic-computer-v03), extended and optimised by Alexander Higgins with the help of Claude Code.

---

## Hardware Required

| Part | Notes |
|---|---|
| ATmega 1284p | Main MCU |
| Composite video monitor | PAL signal output |
| PS/2 keyboard | Connected via UART |
| 9V or 12V power supply | |
| 25LC640 SPI EEPROM *(optional)* | External program storage |
| SD card module *(optional)* | Requires `ENABLE_FILEIO`, which is off by default |
| Piezo buzzer on pin 15 *(optional)* | Requires `ENABLE_TONES` |

Schematics and PCB files are in `resources/`. Plans for the next board revisions are in [docs/HARDWARE_ROADMAP.md](docs/HARDWARE_ROADMAP.md).

---

## Building & Flashing

**One command:** plug a USBasp into the board's 10-pin ISP header, power the board, and run

```sh
python flash.py
```

or double-click `flash.bat`. It compiles the sketch, checks the chip and flashes it, showing a progress bar, with the board settings fixed in the script, so nothing has to be picked in the IDE. It needs the Arduino IDE 2 (or arduino-cli) with MightyCore installed, which supply the compiler and avrdude.

- `python flash.py --check` only reads the chip and its fuses.
- `python flash.py --no-build` flashes the last build again.
- `python flash.py --verify` reads the flash back afterwards to check it. It's off by default, as in the Arduino IDE, because reading back takes as long again.
- A USBasp with old firmware can't change its programming speed (avrdude warns "cannot set sck period"), so it's stuck at about 2 KB/s. One with newer firmware can usually run faster.
- **A new chip** comes set to run at 1 MHz from its internal clock. Run `python flash.py --slow --fuses` once to set its fuses (external 16 MHz crystal, JTAG off, EEPROM kept, brown-out at 2.7 V), then `python flash.py`.
- Flashing erases the chip. Your saved programs and SETTINGS are in its EEPROM, which survives only with the EESAVE fuse set; the script checks this and asks before erasing them.

If Windows can't find the USBasp, install a driver for it with [Zadig](https://zadig.akeo.ie/) (libusbK or WinUSB).

**Arduino IDE:** Open `AVR_BASIC_COMPUTER.ino`, select the ATmega 1284p board, compile, then use Sketch → Upload Using Programmer with USBasp. The settings `flash.py` uses are listed in `BOARD_OPTIONS` in `emulator/build.py`.

**Arduino CLI:**
```sh
arduino-cli compile --fqbn MightyCore:avr:1284 .
arduino-cli upload -p <PORT> --fqbn MightyCore:avr:1284 .
```

The board comes from [MightyCore](https://github.com/MCUdude/MightyCore) (a copy is in `boards/`). Run `arduino-cli board listall 1284` to see the exact board name on your machine; a manually installed copy may show up as `MightyCore-master:avr:1284`.

---

## Compile-time Features

Edit the `#define` block near the top of `AVR_BASIC_COMPUTER.ino`:

| Define | Default | What it adds |
|---|---|---|
| `ENABLE_EEPROM` | **on** | `ESAVE` / `ELOAD` / `ELIST` / `EFORMAT` / `ECHAIN`, and `EWRITE` / `EREAD` for data |
| `ENABLE_FILEIO` | off | `LOAD` / `SAVE` / `FILES` / `CHAIN` via SD card (+11 KB flash, and 1,100 bytes less for BASIC) |
| `ENABLE_TONES` | **on** | `TONE` / `TONEW` / `NOTONE` via piezo (+1.5 KB flash) |

The active font is selected at runtime via the `SETTINGS` command and persisted to EEPROM. Two additional optional defines let you tune the position of the image on your composite monitor — uncomment them in the `#define` block to use:

| Define | Effect |
|---|---|
| `DISPLAY_H_START_US` | Horizontal output start in µs after sync (TVout default ≈ 12.5). Lower → image shifts left, shrinks left border. Safe: 10–14. At 16 MHz / 3c render: 1 µs ≈ 5 pixels of shift. |
| `DISPLAY_V_START_LINE` | First rendered scan line (TVout default ≈ 44 for 224-line display). Lower → image shifts up. Safe: 10–50. |

Note: these controls shift the existing pixel area rather than enlarging it. The 208×224 px render area is a hard limit of the 20 MHz AVR's pixel-clock budget (~230 px max in the 46 µs active window). If your monitor has a Position/Size menu, adjusting it there may be more effective.

| Font | W | H | Columns | Rows |
|---|---|---|---|---|
| `font4x6` | 4 | 6 | ~52 | ~37 |
| `font6x8` *(default)* | 6 | 8 | ~34 | ~28 |
| `font8x8` | 8 | 8 | ~26 | ~28 |

---

## Memory Layout

All BASIC state lives inside a single flat array `program[13586]`. On the TV, its bottom 5825 bytes are the TV's picture, and BASIC starts above them; with the colour card as the display, TVout never runs and BASIC has all of it: 12624 bytes free instead of 6799. Sections at the top are fixed in size; the middle is free space shared between program text (growing up) and arrays/sprites (growing down). `MEM` reports the current size of the free gap.

```
  high address  ┌─────────────────────────────┐
                │  Software stack      50 B    │  up to 5 nested FOR/GOSUB/WHILE frames
                ├─────────────────────────────┤
                │  Integer variables   54 B    │  A–Z  (26 × 2-byte signed ints)
                ├─────────────────────────────┤
                │  String variables   858 B    │  A$–Z$  (26 × 33 bytes each)
                ├╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌┤  ← arrays_top
                │  Arrays & sprites    ↓       │  each DIM/SDEF carves downward
                │                             │
                │  FREE (6799 B; 12624 B with   │  ← what MEM reports
                │       the colour card)       │
                │  Program text        ↑       │  stored BASIC lines, sorted by number
                ├─────────────────────────────┤  ← program_start
                │  The TV's picture  5825 B    │  only on the TV: 26 × 224 bytes, and one TVout's scroll clears
  low address   └─────────────────────────────┘  ← program[0]
```

**Program text** grows upward as you enter numbered lines. Each line costs roughly `4 + len` bytes (2-byte line number, 1-byte length, text, newline).

**Arrays** (`DIM`) and **sprites** (`SDEF`) are carved downward from `arrays_top`. A `DIM A(100)` costs 200 bytes; each `SDEF` costs 8 bytes. Both eat into the same free pool that program text grows into — `MEM` always shows what's left between the two.

**`NEW`** resets the program text and arrays pointer, restoring the full free space. String variables are zeroed; integer variables are **not** — they persist across `NEW` until the board is reset.

**Stack overflow** (`NESTED TOO DEEP`) occurs if you exceed 5 simultaneously active `FOR`, `GOSUB`, or `WHILE` frames.

> `program[13586]` is itself carved from the ATmega 1284p's 16 KB SRAM. The remaining ~3 KB is the C call stack, the SD library's buffers when it is on, and other global state. `PEEK`, `POKE` and `DUMP` count from the program's first byte, on either screen. See `kRamStaticUsage` in the sketch for recalibration instructions after adding libraries.

---

## Testing

`python tests/run.py` runs the interpreter on a PC against simulated hardware and checks its behaviour. See [tests/README.md](tests/README.md).

---

## Emulator

`python emulator/build.py --run` opens a Windows emulator of the whole computer. It runs the real firmware on an emulated ATmega1284p at the real machine's speed, with the screen in a window, your keyboard as the PS/2 keyboard, and the speaker through your sound card. `python emulator/check.py` runs the test scripts on the emulated chip. The colour video card is emulated too, as a second chip on the system bus, and its screen shows beside the main one (F6 takes it out, F5 flicks its VGA / TV switch), and so is the sound card, heard through your PC's sound (F4 takes it out). See [emulator/README.md](emulator/README.md).

---

## BASIC Language Reference

### The Basics

Programs are stored by typing numbered lines. Direct commands (no line number) execute immediately.

```basic
10 PRINT "HELLO"       <- stored as line 10
20 GOTO 10             <- stored as line 20
RUN                    <- direct command, starts the program
```

**Integer variables:** Single letters `A` to `Z`. All are 16-bit signed integers (−32768 to 32767). Results outside that range wrap around, and so do numbers from 32768 to 65535 in a program.

**String variables:** `A$` to `Z$`. Each holds up to 32 characters. Assign with `A$ = "text"`, join with `+`, print with `PRINT A$`, and compare with `IF A$ = "YES" THEN ...`. `INPUT A$` reads a line of text. See [String Functions](#string-functions).

**Line numbers:** 1 to 65534. Lines are stored sorted; entering an existing number replaces it. Entering a number with no statement deletes that line.

**Keywords take one byte.** When a line is entered, each keyword (`PRINT`, `GOTO`, `LEFT$`, `THEN`...) is stored as a single byte, a *token*, as on a C64 or BBC Micro. Programs take about a fifth less memory. `LIST`, `EDIT` and the save commands spell the keywords out again, so you see exactly what you typed, and saved programs stay plain text. Spaces, numbers and strings are stored as typed. Text inside strings, and after `REM` or `DATA`, is never turned into tokens.

**Operators:**

| Type | Symbols |
|---|---|
| Arithmetic | `+`  `-`  `*`  `/`  `%` |
| Relational | `=`  `>`  `<`  `>=`  `<=`  `<>`  `!=` |
| Bitwise / logical | `AND`  `OR` |

Operator precedence (high to low): unary minus → `*` `/` `%` → `+` `-` → relational → `AND` / `OR`.

Comparisons give `1` (true) or `0` (false). `AND` and `OR` work bit by bit, so they combine comparisons as you'd expect and can also mask bits: `6 AND 3` is `2`. To test two plain numbers for non-zero, compare them explicitly: `IF A<>0 AND B<>0`.

---

### System Commands

#### `LIST [start] [, end]`
List the stored program. Optionally specify a start line, an end line, or both.
```basic
LIST              ' entire program
LIST 100          ' line 100 to end
LIST 100, 200     ' lines 100 through 200
LIST 50, 50       ' single line
```

#### `EDIT line`
Put a stored line back at the prompt so you can change it. Press Enter to store it, or ESC to leave it as it was.
```basic
EDIT 100
```
If you change the line number, the line is copied to the new number and the old one stays.

These keys work whenever you type a line, including in `INPUT`:

| Key | Action |
|---|---|
| Left / Right | move the cursor; typing inserts at the cursor |
| Backspace or Delete | remove the character before the cursor |
| Up | bring back the last line entered (up to 80 characters) |
| ESC | clear the line (stops the program in `INPUT`) |

#### `RUN [line]`
Execute the stored program from the first line, or from `line`. Arrays are cleared; variables, strings and sprites keep their values.

#### `NEW`
Erase the stored program from memory.

#### `MEM`
Display free program memory (and EEPROM status if enabled).

#### `BYE`
Restart the computer without switching it off, like `SYS 64738` on a Commodore 64: clears the screen and shows the start-up banner. The program in memory is lost.

#### `HELP`
Open the built-in multi-page help guide and command reference.

#### `SETTINGS`
Open the interactive configuration menu to adjust font selection, cursor blink rate and style, auto-run, the start-up beep, the logo screen, and display alignment (H-start/V-start). With `LOGO` on, the computer shows a picture of the chip at power-on and waits for a key (up to 10 seconds) before the banner; it is off by default. Settings are persisted to internal EEPROM.

#### `DEMOS`
Open the built-in demo library menu to load and run example programs stored in Flash. W/S or the arrows move, Enter runs, and Esc stops a demo.

| Demo | What it does |
|---|---|
| LUNAR LANDER | Land on the pad: keys 0–5 or Space set the thrust and the arrows push sideways. Each level has less fuel |
| BOUNCING BALLS | Five balls under gravity, each ringing its own note on the floor; Space kicks them up |
| RAINDROPS | Drops ripple out over the screen, each with a plink |
| KALEIDOSCOPE | A line bouncing round the screen, mirrored four ways, with a trail |
| FRACTALS | The Sierpinski triangle, a ring of pentagons and a fern, drawn by the chaos game. A key goes to the next |
| ALIEN RAID | Shoot the marching aliens before they land; the arrows move, Space fires. Waves, lives and a score |
| GAME OF LIFE | Conway's cellular automaton on a 30×24 grid, about a generation a second and a half. Space starts a new one |
| WIREFRAME CUBE | A cube turning in 3D, about 6 frames a second; the arrows spin it |
| MANDELBROT | The Mandelbrot set in whole numbers, drawn in about two minutes |
| SPIROGRAPH | A new spirograph figure on every key |
| TEXT ADVENTURE | *The Dark Lighthouse*: six rooms, a storm coming, and a lamp to light. Type HELP for the words it knows |
| ODE TO JOY | Beethoven's theme played from sheet music, with the note playing marked |
| PIANO | Play the keyboard like a piano: A–K are the white keys, W E T Y U the black, 1–3 the octave. R records a tune and P plays it back |
| SOUND EFFECTS | Nine arcade sounds (laser, explosion, siren, coin...) with their pitch drawn as they play; 0 plays them all |
| SIMON | Watch the lights, then repeat the tune with 1–4; it gets longer and faster. It keeps your best score |
| JUKEBOX | Nine tunes with a piano roll: In the Hall of the Mountain King, The Entertainer, Greensleeves, Für Elise, the Turkish March, the Can-can, Morning Mood, Bach's Toccata in D minor and The Blue Danube |
| MUSIC MACHINE | Makes up an endless tune that always sounds right, and draws it |
| CLOCK | An analogue clock that ticks. It reads the time from the Rev 2 board's clock chip; without one, you type in the time to start it |
| HANGMAN | Guess the word one letter at a time, from 50 words |
| HI-LO | Guess a number from 1 to 100; a bar shows where it can still be |
| WORD RAIN | A typing game: type each falling word before it lands. It gets faster |
| BRICK BASH | Knock out the wall of bricks with the ball; the arrows or A and D move the bat |
| WORM | Steer with the arrows or WASD, eat, grow, and don't crash |
| ARTILLERY | Two players, two cannons and a hill: type the angle and the power, and mind the wind |
| MORSE CODE | Type a message and hear it in Morse, or guess the letters it plays |

Without `ENABLE_TONES` only the eleven from LUNAR LANDER to TEXT ADVENTURE are built in, and they run silently.

#### `WORDPRO` and `SHEET`
Two apps built into the firmware, like the word processor and spreadsheet in a Commodore Plus/4's ROM. They are written in C, so they run fast and take no room from your programs. While one runs, its document uses all the free BASIC memory, and the program you had loaded is still there when you quit. Lower case typed into them shows as capitals, as everywhere on this machine.

**WORDPRO** is a word processor. With nothing loaded, a document can be about 6,700 characters long.

| Key | Action |
|---|---|
| Letters, Space | type; words wrap onto the next line by themselves |
| Enter | start a new paragraph |
| Backspace | delete the character before the cursor; at the start of a line, join it to the line above |
| Arrows | move the cursor |
| Page Up / Page Down | move a screen at a time |
| Tab | move to the next column of 4 |
| Esc | the menu: **S** save, **L** load, **N** new, **W** count the words, **Q** quit |

**SHEET** is a spreadsheet with columns A to Z and rows 1 to 99. A cell holds a number such as `12` or `450.50`, a label such as `RENT`, or a formula starting with `=`. A label too long for its column runs on into the empty cells to its right, as far as the next cell that holds something. Numbers keep two decimal places, so money adds up exactly, from −21,474,836.47 to 21,474,836.47.

| Formula | Gives |
|---|---|
| `=B1+B2*2` | arithmetic with `+ - * /` and brackets, on cells and numbers |
| `=SUM(B1:B5)` | the total of a range (`AVG`, `MIN` and `MAX` work the same way) |
| `=B4/3` | 1/3 is 0.33: results are rounded to the nearest hundredth |

A formula that divides by zero, gets too big, or uses a cell that shows `ERROR` shows `ERROR`, and so do formulas that use each other in a circle. A number too wide for its column shows `#######`.

| Key | Action |
|---|---|
| Arrows, Tab, Page Up / Page Down | move between cells; the sheet scrolls |
| Typing | starts a new entry for the cell; Backspace corrects it |
| Enter | store the entry and move down (or, on a cell, change what it holds) |
| Arrows or Tab while typing | store the entry and move that way |
| Esc while typing | leave the cell as it was |
| Backspace on a cell | empty it |
| Esc | the menu: **S** save, **L** load, **N** new, **Q** quit |

Both apps save in the EEPROM, or on the memory card when it is plugged in. If the EEPROM is split into slots (`EPARTITION`), they ask which one. They save in the same way as `EWRITE`, so `ELIST` shows a saved document as `DATA`, and they ask before replacing a saved program or other data. They ask before quitting, starting a new document or loading over one that hasn't been saved. The bigger the program in memory (and its arrays), the smaller the document can be. If less than 256 bytes are free, they stop with `OUT OF MEMORY`: save your program and type `NEW`.

---

### Program Flow

#### `GOTO linenum`
Jump unconditionally to a line number. The line must exist, otherwise the program stops with `LINE NOT FOUND`.
```basic
10 PRINT "LOOP"
20 GOTO 10
```

#### `GOSUB linenum` / `RETURN`
Call a subroutine at `linenum`. `RETURN` resumes after the `GOSUB`.
```basic
10 GOSUB 100
20 PRINT "BACK"
30 END
100 PRINT "IN SUB"
110 RETURN
```

#### `ON expr GOTO line1 [, line2 ...]`
#### `ON expr GOSUB line1 [, line2 ...]`
Computed jump. Evaluates `expr`; jumps to the 1st line if result is 1, 2nd if 2, etc. Falls through if the result is ≤ 0 or greater than the number of entries.
```basic
10 INPUT A
20 ON A GOTO 100, 200, 300
30 PRINT "OUT OF RANGE" : END
100 PRINT "ONE"  : END
200 PRINT "TWO"  : END
300 PRINT "THREE": END
```

#### `IF expr [THEN] statement [ELSE statement]`
Execute `statement` if `expr` is non-zero, otherwise the `ELSE` branch (if present). `THEN` is optional. A bare line number after `IF` or `ELSE` is treated as `GOTO`.
```basic
10 INPUT A
20 IF A > 0 THEN PRINT "POS" ELSE PRINT "NOT POS"
30 IF A = 0 GOTO 99
99 END
```

#### `FOR var = start TO end [STEP n]` / `NEXT [var]`
Count-controlled loop. `NEXT` without a variable closes the innermost loop. `STEP` defaults to 1 if omitted. Negative step counts down.

As on the Commodore 64, the test is made at `NEXT`, so the body always runs at least once: `FOR I = 5 TO 3` runs once with `I = 5`. Guard a loop that may have nothing to do with `IF`.
```basic
10 FOR I = 1 TO 5
20   PRINT I
30 NEXT I

10 FOR I = 10 TO 1 STEP -2
20   PRINT I
30 NEXT I
```

#### `WHILE expr` / `WEND`
Loop while `expr` is non-zero. Checks the condition at the top of each iteration. The whole loop may also sit on one line: `WHILE INKEY()=0: WEND`.
```basic
10 A = 1
20 WHILE A <= 5
30   PRINT A
40   A = A + 1
50 WEND
```

#### `END` / `STOP`
Halt program execution and return to the prompt.

---

### Variables & Assignment

#### `LET var = expr` / `var = expr`
Assign a value to a variable. `LET` is optional.
```basic
10 LET A = 42
20 B = A * 2 + 1
```

#### `DIM name(size)`
Declare a 1-D integer array of `size` elements, indexed `0` to `size-1`. Each element takes 2 bytes, so the size is limited only by free memory; there can be 8 arrays. Array data is carved out of free program memory (shown by `MEM`).

Read an element with `name(index)` anywhere an expression is expected. Write with `name(index) = expr`.

Re-running `DIM` on an already-declared array of the same size zeroes it in place. `RUN` clears all arrays, so you can change a size and run again.

```basic
10 DIM A(10)
20 FOR I = 0 TO 9
30   A(I) = I * I
40 NEXT I
50 FOR I = 0 TO 9
60   PRINT A(I)
70 NEXT I
```

---

### Input & Output

#### `PRINT expr [; expr ...] [;]`  or  `? expr`
Print values to the screen. Items separated by `;` are concatenated with no space. A trailing `;` suppresses the newline. `?` is shorthand for `PRINT`.
```basic
10 PRINT "HELLO"; " "; "WORLD"
20 PRINT "X="; X             ' no space, no newline after X value
30 ? 1+2
```

To print a character by code use `CHR(n)` inside `PRINT`:
```basic
10 PRINT CHR(65)             ' prints A
```

#### `INPUT [prompt] var`
Prompt the user to enter a number and store it in `var`. If the answer isn't a number or doesn't fit, `INPUT` says so and asks again. The prompt can be a quoted string followed by `;` or `,`. ESC stops the program.
```basic
10 INPUT A
20 INPUT "ENTER VALUE: "; B
30 PRINT A + B
```

#### `REM comment`  or  `' comment`
Comment — the rest of the line is ignored.
```basic
10 REM THIS IS A COMMENT
20 ' SO IS THIS
```

---

### Numeric Functions

All functions return a 16-bit signed integer.

#### `ABS(n)`
Absolute value.
```basic
PRINT ABS(-7)     ' 7
```

#### `RND(n)`
Random integer in the range 0 to `n-1` inclusive.
```basic
10 PRINT RND(6)   ' returns 0..5
20 PRINT RND(6)+1 ' simulates a die roll (1..6)
```

#### `SQR(n)`
Integer square root (truncated).
```basic
PRINT SQR(25)     ' 5
```

#### `SGN(n)`
Sign of `n`: returns −1, 0, or 1.
```basic
PRINT SGN(-99)    ' -1
PRINT SGN(0)      ' 0
PRINT SGN(42)     ' 1
```

#### `PEEK(addr)`
Read one byte of BASIC program memory at offset `addr` (0 = first byte of the program).
```basic
PRINT PEEK(0)
```

#### `MILLIS()`
Milliseconds elapsed since boot (wraps at 32767 due to 16-bit integer).
```basic
10 A = MILLIS()
20 DELAY 500
30 PRINT MILLIS() - A    ' ~500
```

#### `INKEY()`
Return the ASCII code of the next key in the keyboard buffer, or 0 if no key is waiting. Does not block. Letters come back in lower case. The arrow keys return 11 (up), 10 (down), 29 (left) and 28 (right); Enter 13, Backspace 8, Tab 9, Page Up 25 and Page Down 26. Esc is never returned: it stops the program.

Keys typed while the program is busy wait in a queue of 8, so fast typing isn't lost.
```basic
10 K = INKEY()
20 IF K = 0 GOTO 10
30 PRINT CHR(K)
```

#### `SCRW()` / `SCRH()`
Return the screen width (columns) and height (rows) in characters, calculated from the current font and display resolution.
```basic
10 PRINT "SCREEN IS"; SCRW(); "x"; SCRH()
20 LOCATE 0, (SCRW() - 5) / 2
30 PRINT "HELLO"
```

#### `PIXW()` / `PIXH()`
The screen's width and height in pixels: 208 and 224 on the TV, 256 and 192 on the colour card. With them a program can draw to fit whichever screen it is on, and `PIXW()/SCRW()` is a character's width in pixels (6 on the TV with the default font, 8 on the card). The built-in demos and the programs in `programs/` all do this.
```basic
10 CLS: LINE 0,0,PIXW()-1,PIXH()-1: LINE PIXW()-1,0,0,PIXH()-1
20 CIRCLE PIXW()/2,PIXH()/2,PIXH()/3
```

---

### String Functions

A string expression can be used anywhere a string is expected: in assignments, `PRINT`, comparisons and as an argument to these functions. Join strings with `+`. Results are cut to 32 characters, except in `PRINT`, where the joined text can be longer.

```basic
10 INPUT "NAME: "; N$
20 A$ = "HELLO " + LEFT$(N$, 10) + "!"
30 PRINT A$
40 IF LEFT$(N$, 1) = "A" AND LEN(N$) > 3 THEN PRINT "NICE NAME"
```

| Function | Result | Example |
|---|---|---|
| `LEFT$(s, n)` | first `n` characters | `LEFT$("HELLO", 2)` → `HE` |
| `RIGHT$(s, n)` | last `n` characters | `RIGHT$("HELLO", 2)` → `LO` |
| `MID$(s, start [, n])` | `n` characters from `start` (1 = first), or the rest | `MID$("HELLO", 2, 3)` → `ELL` |
| `CHR$(n)` | the character with code `n` | `CHR$(65)` → `A` |
| `STR$(n)` | number as text | `STR$(-42)` → `-42` |
| `LEN(s)` | length | `LEN("HELLO")` → `5` |
| `ASC(s)` | code of the first character, 0 if empty | `ASC("A")` → `65` |
| `VAL(s)` | text as a number, 0 if it doesn't start with one | `VAL("12AB")` → `12` |

A negative count, a `MID$` start below 1, or a `CHR$` code outside 0–255 is an error.

---

### Data

#### `DATA value [, value ...]`
Embed a sequence of constant values in the program. DATA lines are skipped during normal execution and only consumed when `READ` is called. Values can be integer expressions or quoted strings.
```basic
100 DATA 10, 20, 30, -5
200 DATA "ALICE", "BOB"
```

#### `READ var [, var ...]`
Read the next value(s) from the DATA stream into variables. Reads in the order DATA lines appear in the program. Arrays and string variables are supported: `READ A(I)`, `READ A$`.
```basic
10 DIM T(4)
20 FOR I = 0 TO 3 : READ T(I) : NEXT I
30 DATA 10, 20, 30, 40
```

#### `RESTORE`
Reset the DATA read pointer to the beginning of the program so `READ` starts again from the first DATA line.
```basic
10 DATA 1, 2, 3
20 READ A : READ B : READ C
30 RESTORE
40 READ A              ' reads 1 again
```

---

### Memory

#### `DUMP addr, count`
Hex dump `count` bytes of program memory starting at byte offset `addr` (same addressing as `PEEK`). Output is 8 bytes per line. ESC aborts.
```basic
DUMP 0, 64     ' first 64 bytes of program memory
```

#### `POKE addr, val`
Write `val` (0–255) to program memory at offset `addr` (same addressing as `PEEK` and `DUMP`). Offsets outside program memory give `VALUE OUT OF RANGE`. This can still overwrite your program, so use with care.
```basic
POKE 5000, 255
```

---

### Hardware I/O  *(AVR only)*

#### `DWRITE pin, HIGH|LOW`
Set a digital output pin high or low. Configures the pin as OUTPUT automatically.
```basic
10 DWRITE 13, HIGH    ' LED on
20 DELAY 500
30 DWRITE 13, LOW     ' LED off
40 GOTO 10
```

#### `AWRITE pin, val`
PWM output on a PWM-capable pin. `val` is 0–255.
```basic
10 FOR B = 0 TO 255
20   AWRITE 3, B
30   DELAY 5
40 NEXT B
```

#### `DREAD(pin)`
Read a digital pin (returns 0 or 1). Configures the pin as INPUT automatically.
```basic
10 IF DREAD(2) = 1 THEN PRINT "HIGH"
```

#### `AREAD(pin)`
Read analogue channel 0–7 (returns 0–1023).
```basic
10 PRINT AREAD(0)
```

#### `DELAY ms`
Pause execution for `ms` milliseconds (up to 32767). ESC interrupts it.
```basic
DELAY 1000    ' wait one second
```

#### `RSEED n`
Seed the random number generator.
```basic
RSEED AREAD(0)    ' seed from floating analogue pin
```

---

### Display  *(AVR only)*

The display size depends on the active font — use `SCRW()` and `SCRH()` to query columns and rows at runtime, and `PIXW()` and `PIXH()` for pixels. With the default 6×8 font: 34 columns × 28 rows. Pixel coordinates run from (0,0) top-left to (207,223) bottom-right; on the colour card (255,191).

**Resolution limit:** 208px wide (26 bytes/row) is the maximum for correct timing at 16 MHz.

Color values: `0` = black (erase), `1` = white (draw), `2` = invert.

#### `CLS`
Clear the screen.

#### `LOCATE row, col`
Move the text cursor to a character position (0-indexed). Positions off the screen are moved to the nearest edge.
```basic
CLS
LOCATE 5, 10
PRINT "HI"
```

#### `PIXEL x, y [, color]`
Draw or erase a single pixel. Color defaults to 1 (white).
```basic
PIXEL 100, 50
PIXEL 100, 50, 0    ' erase it
```

#### `POINT(x, y)`
Returns 1 if the pixel is lit, 0 if not, or off the screen. Games use it to see what is in the way.
```basic
IF POINT(X, Y+1) THEN PRINT "LANDED"
```

#### `LINE x0, y0, x1, y1 [, color]`
Draw a straight line between two pixel coordinates.
```basic
LINE 0, 0, 207, 223          ' diagonal across screen
LINE 0, 112, 207, 112, 2     ' invert middle row
```

#### `BOX x, y, w, h [, color]`
Draw a rectangle outline. `w` and `h` are width and height in pixels.
```basic
BOX 10, 10, 50, 30
BOX 10, 10, 50, 30, 2    ' invert the same area
```

#### `CIRCLE x, y, r [, color]`
Draw a circle with centre `(x, y)` and radius `r`.
```basic
CIRCLE 104, 112, 40
```

#### `PLOT expr [, xmin, xmax [, ymin, ymax]]`
Graph a mathematical function across the full screen width (208 pixels). The expression is evaluated once per pixel column with variable `X` set to the current domain value.

All arithmetic is integer — scale expressions to avoid losing precision.

| Form | X range | Y interpretation |
|---|---|---|
| `PLOT expr` | −104 to 103, origin at screen centre | −112 to 111, 1 unit per pixel |
| `PLOT expr, xmin, xmax` | xmin to xmax | −112 to 111, 1 unit per pixel |
| `PLOT expr, xmin, xmax, ymin, ymax` | xmin to xmax | result mapped: ymax=screen top, ymin=screen bottom |

---

### Sprites  *(AVR only)*

Supports up to 16 user-defined 8×8 pixel sprites. Sprite data is stored in the free program memory.

#### `SDEF id, b0, b1, b2, b3, b4, b5, b6, b7`
Define a sprite with numeric ID (0–255). Eight bytes (0–255) define the rows from top to bottom.
```basic
' Define a ball sprite (ID 1)
10 SDEF 1, $18, $3C, $7E, $FF, $FF, $7E, $3C, $18
```

#### `SPRITE id, x, y [, color]`
Draw sprite `id` at pixel coordinates `(x, y)`. Color defaults to 1.
```basic
20 SPRITE 1, 100, 112
```

#### `SEDIT id`
Open the interactive sprite bitmap editor for sprite `id`. Use WASD to move, Space to toggle pixels, and Enter/Esc to exit and save to RAM.

---

### Colour  *(needs the colour video card)*

The [colour video card](hardware/rev2/cards/colour_video) plugs onto the Rev 2 board's system bus and drives a VGA monitor of its own (640 × 480 at 60 Hz), or, with its switch at TV, a TV's RGB SCART input: 256 × 192 pixels, 16 colours (CGA's), and an ink and a paper colour for each 8 × 8 cell, as on a ZX Spectrum. Without the card `INK`, `PAPER` and `BORDER` stop with `NO COLOUR CARD`. In the emulator, F6 puts the card in or takes it out.

| Colour | | | | | | | |
|---|---|---|---|---|---|---|---|
| 0 black | 1 blue | 2 green | 3 cyan | 4 red | 5 magenta | 6 dark yellow | 7 light grey |
| 8 dark grey | 9 light blue | 10 light green | 11 light cyan | 12 light red | 13 light magenta | 14 yellow | 15 white |

#### The display
With the card fitted, its screen is the computer's display from power-on, white on blue: everything is on it, and the TV output is never started. What you type and the line editor, `PRINT`, `INPUT`, `LIST`, errors and `READY.`, `CLS`, `LOCATE`, `PIXEL`, `LINE`, `BOX`, `CIRCLE`, `PLOT`, `SPRITE` and `POINT`, and `WORDPRO`, `SHEET`, `HELP`, `SETTINGS`, `DEMOS`, the sprite editor and the logo screen. The screen is 32 × 24 characters: `LOCATE` takes a row 0-23 and a column 0-31, `SCRW()` and `SCRH()` are 32 and 24, x is 0-255 and y 0-191, and `CLS` clears to the paper colour. A program can tell which screen it is on from `SCRW()`, and fit its drawing to it with `PIXW()` and `PIXH()`. Every demo in `DEMOS` and every program in `programs/` does, so they fill either screen. Sprites are drawn in the ink colour. `POINT` asks the card and waits for its answer, usually under 20 ms.

To use the TV with the card fitted, hold a key down while switching on: the card's screen says `THE TV IS THE DISPLAY`, and the computer starts on the TV as it would without the card. If the card stops answering (it is pulled out, or loses power), a running program stops, and the TV takes over: it says `COLOUR CARD LOST`, and the program and the line being typed come across. The TV's picture needs 5825 bytes of BASIC's memory back, so arrays are cleared if they are in the way, and a program over the TV's 6799 bytes can't be kept: the TV then says `TOO BIG FOR THE TV: PROGRAM LOST`. In `WORDPRO`, `SHEET` and the other full-screen tools, the TV takes over once you leave the tool, and the document may not survive. With the card as the display BASIC has 12624 bytes free, as TVout's picture memory is not needed.

![The console on the colour screen](hardware/rev2/cards/colour_video/firmware/images/vga_card_console.png)

#### `INK n` / `PAPER n`
The colours (0-15) that the card's text and drawing use from now on. Drawing a pixel gives its whole 8 × 8 cell the current ink and paper, so two lines of different colours crossing in one cell share a colour, just as on a Spectrum.

#### `BORDER n`
The colour of the card's border, 0-15.

```basic
10 BORDER 1:PAPER 1:INK 14:CLS
20 PRINT "HELLO IN COLOUR"
30 FOR I=0 TO 15:INK I:CIRCLE 128,110,10+I*5:NEXT I
40 INK 15
```

See [programs/RAINBOW.BAS](programs/RAINBOW.BAS) for more.

### Clock  *(needs the Rev 2 board's clock chip)*

The [Rev 2 board](hardware/rev2) has a DS1307 clock chip with its own crystal and a coin cell, so it keeps the time and date while the computer is off. Without the chip, as on the Rev 1 board, `TIME$` and `DATE$` are empty and `HOUR()` to `YEAR()` are -1, so a program can tell and ask for the time instead. `TIME` and `DATE` stop with `NO CLOCK`. In the emulator, F7 puts the chip in or takes it out.

#### `TIME h, m [, s]` / `DATE d, m, y`
Set the clock: the hour 0-23, the minute and the seconds (0 if left out), or the day, the month 1-12 and the year 2000-2099. A date that doesn't exist, such as 29 February 2027, is `VALUE OUT OF RANGE`.

#### `TIME$` / `DATE$`
The time as `12:34:56` and the date as `TUE 29 DEC 2026`: the day of the week comes from the date.

#### `HOUR()`, `MINUTE()`, `SECOND()`, `DAY()`, `MONTH()`, `YEAR()`
Each part of the time and date as a number. `YEAR()` is the whole year, such as 2026.

```basic
10 TIME 9,30: DATE 29,12,2026
20 PRINT DATE$; " "; TIME$
30 IF HOUR() < 12 THEN PRINT "GOOD MORNING"
```

The CLOCK demo reads the chip when there is one.

### Sound  *(heard with `ENABLE_TONES`)*

Without `ENABLE_TONES` these commands are still accepted but make no sound; `TONEW` still waits its time, so a program keeps its rhythm.

#### `TONE freq, duration`
Play a tone at `freq` Hz for `duration` ms. Returns immediately (non-blocking): the program carries on, and the tone stops on time, to within a millisecond or two, even if it is only a few milliseconds long.

#### `TONEW freq, duration`
Same as `TONE` but blocks until the tone finishes. A frequency of 0 is a rest.

#### `NOTONE`
Stop any currently playing tone.

```basic
10 TONEW 440, 250     ' A4, quarter second
20 TONEW 494, 250     ' B4
30 TONEW 523, 500     ' C5, half second
40 NOTONE
```

With the Rev 2 board's [sound chip](hardware/rev2/sound/README.md), `TONE`, `TONEW` and `NOTONE` play on its voice 0 instead of the buzzer.

#### `SOUND voice, freq, duration [, volume]`
Queue a note on one of the sound chip's four voices (0-3): `freq` Hz (0-9000, 0 a rest) for `duration` ms, at `volume` 0-15 (default 12). It returns at once, and the note plays after the notes already queued on that voice, so a loop of `SOUND`s plays as a tune while the program carries on. Each voice holds 32 notes; when one is full, `SOUND` waits for room (Esc stops it). Without the card, `SOUND` plays on the buzzer, after the note before it.

#### `ENVELOPE voice, wave, attack, decay, sustain, release`
A voice's sound: `wave` 0 square, 1 triangle, 2 sawtooth, 3 noise; `attack`, `decay` and `release` in ms; `sustain` the level held, 0-15. Each voice starts as `ENVELOPE v,0,2,150,10,25`. Without the card it does nothing.

#### `PLAY voice, text$`
Play a tune written in the music macro language: `C D E F G A B` with `#`, `+` or `-` and a length (`C8`, `F#4.`), `R` a rest, `O0`-`O8`, `<` and `>` the octave, `L` the length of notes without one, `T` the tempo (32-255) and `V` the volume (0-15). The card plays it on its own while the program goes on. Each voice keeps its octave, length, tempo and volume from one `PLAY` to the next. Needs the card: `NO SOUND CARD` without it.

#### `QUIET`
Stop every voice and empty their queues. Esc and errors stop the sound too; a program that ends normally lets its tune finish.

#### `PLAYING(voice)`
1 while the voice is sounding or has notes queued, 0 when it is quiet. Without the card, `PLAYING(0)` is the buzzer, and the other voices are 0.

```basic
10 ENVELOPE 1,1,10,100,8,200
20 PLAY 0,"T120 O4 L8 CDEFGAB>C"
30 PLAY 1,"T120 O3 L2 C G E C"
40 IF PLAYING(0) THEN 40
```

`programs/TRIO.BAS` plays a minuet on all four voices.

---

### EEPROM Storage  *(requires `ENABLE_EEPROM`)*

The EEPROM can be split into equal numbered slots, each holding one program or a program's data. Slot numbers start at 0, and commands use slot 0 if you leave the number out. With a memory card inserted (pin 9 high) all commands use the card, otherwise the chip's internal EEPROM.

If pin 9 says to use the card but no card answers, for example when it has been pulled out with the jumper still on, `MEM` says `NO MEMORY CARD`, and the commands that use the card stop with `NO MEMORY CARD`, as do WORDPRO and SHEET when they save. The card is checked every time, so it can be taken out and put back at any time. If it is pulled out during a save, the save stops with the same error, and the program in memory is kept.

#### `EPARTITION [n]`
Split the EEPROM into `n` equal slots (default 1). **Erases everything on it.**

#### `ESAVE [slot]`
Save the current program. The program must fit in the slot.

#### `ELOAD [slot]`
Load a program. An empty slot leaves the current program alone.

#### `ECHAIN [slot]`
Load a program and run it immediately.

#### `ELIST [slot]`
List all slots and their sizes, or print the program stored in one slot.

#### `EFORMAT [slot]`
Erase all slots, or just one. Progress dots are shown.

#### `EWRITE slot, item [, item ...]`
Save a program's data in a slot: numbers (`A`), strings (`A$`) and whole arrays (`A()`), in any mix. Only the bytes that changed are written, so saving again is quick. `ELIST` shows the slot as `DATA`.
```basic
10 DIM S(10)
20 EWRITE 1, S(), N, N$
```

#### `EREAD slot, item [, item ...]`
Read them back. The list must match the one given to `EWRITE` (same arrays, same sizes), or it fails with `DATA DOES NOT MATCH` and nothing changes.
```basic
10 DIM S(10)
20 IF ELEN(1) = 55 THEN EREAD 1, S(), N, N$
```

#### `ESLOT(slot)` / `ESIZE()` / `ELEN(slot)`
`ESLOT` says what a slot holds: 0 empty, 1 a program, 2 data, or -1 if there is no such slot. `ESIZE()` is the size of each slot in bytes. `ELEN` is the number of bytes of data in a slot (0 if it holds no data), so a program can check a slot is its own before reading it: a number takes 2 bytes, a string 33, an array 2 per element, and a slot needs 3 more for itself.

---

### SD Card Storage  *(requires `ENABLE_FILEIO`)*

The SD card is off by default: it takes 1,100 bytes of BASIC memory. To use it, uncomment `#define ENABLE_FILEIO` in `AVR_BASIC_COMPUTER.ino` and rebuild; without it these commands say `NOT AVAILABLE`.

#### `SAVE "filename"`
Save the current program to an SD card file, replacing any file with that name. Names use the 8.3 format (`LANDER.BAS`).

#### `LOAD "filename"`
Load a program from an SD card file. If the file is missing, the current program is kept.

#### `CHAIN "filename"`
Load a program from SD and run it immediately.

#### `FILES`
List all files on the SD card.

---

## Error Messages

If a program was running, the message includes the line, as in `DIVISION BY ZERO IN 40`. `EDIT 40` then brings up that line.

| Message | Meaning |
|---|---|
| `SYNTAX ERROR` | The line isn't valid BASIC. `^` marks the place where it went wrong |
| `UNKNOWN COMMAND` / `UNKNOWN FUNCTION` | Misspelled word |
| `NUMBER EXPECTED` / `STRING EXPECTED` | Text used where a number belongs, or the other way round |
| `DIVISION BY ZERO` | `/` or `%` by zero |
| `VALUE OUT OF RANGE` | The command or function doesn't accept this value |
| `NUMBER TOO BIG` | Number above 65535 (above 32767 for `INPUT`) |
| `LINE NOT FOUND` | `GOTO`, `GOSUB`, `RUN` or `EDIT` to a line that doesn't exist |
| `BAD LINE NUMBER` | Line numbers go from 1 to 65534 |
| `OUT OF MEMORY` | No room for the line, array or sprite |
| `NESTED TOO DEEP` | More than about 5 active `FOR`, `GOSUB` or `WHILE`, or too many parentheses |
| `NEXT WITHOUT FOR`, `RETURN WITHOUT GOSUB`, `WHILE WITHOUT WEND`, `WEND WITHOUT WHILE` | The matching statement is missing |
| `OUT OF DATA` / `BAD DATA` | `READ` found no more values, or text where a number belongs |
| `ARRAY NOT DIMENSIONED` / `ARRAY ALREADY DIMENSIONED` | `DIM` is missing, or repeated with another size |
| `INDEX OUT OF RANGE` | Array index below 0 or beyond the size |
| `TOO MANY ARRAYS` / `TOO MANY SPRITES` | The limits are 8 arrays and 16 sprites |
| `SPRITE NOT DEFINED` | Use `SDEF` or `SEDIT` first |
| `NO SUCH SLOT`, `SLOT IS EMPTY`, `TOO BIG FOR SLOT` | EEPROM slot problems |
| `SLOT HOLDS DATA` | `ELOAD`, `ECHAIN` or `ELIST n` on a slot saved with `EWRITE` |
| `DATA DOES NOT MATCH` | `EREAD` on a slot holding a program, or data of another size |
| `NO MEMORY CARD` | Pin 9 selects the memory card, but no card answers (or it was pulled out while saving) |
| `SD CARD NOT READY`, `FILE NOT FOUND`, `BAD FILE NAME`, `CANNOT WRITE FILE` | SD card problems |
| `NOT AVAILABLE` | The feature was turned off when the firmware was built |
| `BREAK` | ESC stopped the program |

---

## Example Programs

The built-in `DEMOS` menu contains ready-to-run programs (Lunar Lander, Space Invaders, Game of Life, and more). [`programs/`](programs/README.md) has larger ones to load: a word processor, a spreadsheet, a calculator, a graph plotter and an orbit simulator, as well as games. The examples below are shorter programs you can type in to explore specific features.

---

### String variables
*Demonstrates `INPUT`, string variables, and `LEN`.*
```basic
10 INPUT "YOUR NAME: "; N$
20 PRINT "HELLO, "; N$; "!"
30 PRINT "THAT IS "; LEN(N$); " LETTERS."
```

---

### DATA and READ
*Loads a lookup table at startup, then prints it. `RESTORE` lets you re-read the same data.*
```basic
10 DIM F(8)
20 FOR I=0 TO 7: READ F(I): NEXT I
30 DATA 1,1,2,3,5,8,13,21
40 FOR I=0 TO 7
50   PRINT "F("; I; ") = "; F(I)
60 NEXT I
```

---

### Sine wave graph
*Plots one full period of a sine wave across the screen using `PLOT` and `SIN`.*
```basic
10 CLS
20 PLOT SIN(X*4), -45, 45, -100, 100
30 WHILE INKEY()=0: WEND
40 CLS
```

---

### Orbiting circle
*Animates a circle orbiting the screen centre using `SIN` and `COS` for X/Y coordinates.*
```basic
10 CLS: A=0
20 X=SIN(A)*80/100+104: Y=COS(A)*80/100+112
30 CIRCLE X,Y,5,1
40 DELAY 30
50 CIRCLE X,Y,5,0
60 A=(A+5)%360
70 IF INKEY()=0 THEN 20
80 CLS
```

---

### Reaction timer
*Measures key-press reaction time in milliseconds using `MILLIS()` and a random delay.*
```basic
10 CLS: RSEED MILLIS()
20 LOCATE 4,3: PRINT "PRESS KEY WHEN..."
30 DELAY RND(3000)+1000
40 LOCATE 4,3: PRINT "...GO!            "
50 T=MILLIS()
60 IF INKEY()=0 THEN 60
70 LOCATE 6,2: PRINT "REACTION: "; MILLIS()-T; "MS"
80 WHILE INKEY()=0: WEND
90 GOTO 10
```

---

### LED blink  *(AVR hardware)*
*Toggles a digital output pin — connect an LED with a resistor to pin 13.*
```basic
10 DWRITE 13, HIGH
20 DELAY 500
30 DWRITE 13, LOW
40 DELAY 500
50 GOTO 10
```
