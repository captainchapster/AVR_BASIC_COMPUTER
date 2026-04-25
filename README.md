# AVR BASIC Computer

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
| SD card module *(optional)* | Requires `ENABLE_FILEIO` |
| Piezo buzzer on pin 15 *(optional)* | Requires `ENABLE_TONES` |

Schematics and PCB files are included in the repository.

---

## Building & Flashing

**Arduino IDE:** Open `AVR_BASIC_COMPUTER.ino`, select the ATmega 1284p board, compile and upload.

**Arduino CLI:**
```sh
arduino-cli compile --fqbn arduino:avr:mega AVR_BASIC_COMPUTER.ino
arduino-cli upload -p <PORT> --fqbn arduino:avr:mega AVR_BASIC_COMPUTER.ino
```

**PC build** (Windows console, for quick testing — hardware features not available):
```sh
g++ -DPC_BUILD -x c++ -std=c++17 -Wno-write-strings AVR_BASIC_COMPUTER.ino -o AVR_BASIC_PC.exe
```

---

## Compile-time Features

Edit the `#define` block near the top of `AVR_BASIC_COMPUTER.ino`:

| Define | Default | What it adds |
|---|---|---|
| `ENABLE_EEPROM` | **on** | `ESAVE` / `ELOAD` / `ELIST` / `EFORMAT` / `ECHAIN` |
| `ENABLE_EAUTORUN` | off | Auto-run EEPROM program on boot |
| `ENABLE_FILEIO` | off | `LOAD` / `SAVE` / `FILES` / `CHAIN` via SD card (+9 KB flash) |
| `ENABLE_AUTORUN` | off | Auto-run `autorun.bas` from SD on boot |
| `ENABLE_TONES` | off | `TONE` / `TONEW` / `NOTONE` via piezo (+1.5 KB flash) |

Font can be changed by editing `DISPLAY_FONT`, `FONT_W`, `FONT_H` together. Two additional optional defines let you tune the position of the image on your composite monitor — uncomment them in the `#define` block to use:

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

## BASIC Language Reference

### The Basics

Programs are stored by typing numbered lines. Direct commands (no line number) execute immediately.

```basic
10 PRINT "HELLO"       <- stored as line 10
20 GOTO 10             <- stored as line 20
RUN                    <- direct command, starts the program
```

**Variables:** Single letters `A` to `Z`. All are 16-bit signed integers (−32768 to 32767). No arrays, no strings.

**Line numbers:** 1 to 65535. Lines are stored sorted; entering an existing number replaces it. Entering a number with no statement deletes that line.

**Operators:**

| Type | Symbols |
|---|---|
| Arithmetic | `+`  `-`  `*`  `/` |
| Relational | `=`  `>`  `<`  `>=`  `<=`  `<>`  `!=` |
| Logical | `AND`  `OR` |

Operator precedence (high to low): unary minus → `*` `/` → `+` `-` → relational → `AND` / `OR`.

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

#### `RUN`
Execute the stored program from the first line.

#### `NEW`
Erase the stored program from memory.

#### `MEM`
Display free program memory (and EEPROM status if enabled).

#### `BYE`
Exit the BASIC interpreter (returns to the boot splash on AVR).

---

### Program Flow

#### `GOTO linenum`
Jump unconditionally to a line number.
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

#### `FOR var = start TO end [STEP n]` / `NEXT var`
Count-controlled loop. `STEP` defaults to 1 if omitted. Negative step counts down.
```basic
10 FOR I = 1 TO 5
20   PRINT I
30 NEXT I

10 FOR I = 10 TO 1 STEP -2
20   PRINT I
30 NEXT I
```

#### `WHILE expr` / `WEND`
Loop while `expr` is non-zero. Checks the condition at the top of each iteration.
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
Declare a 1-D integer array of `size` elements, indexed `0` to `size-1`. Maximum 255 elements per array, 8 arrays total. Array data is carved out of free program memory (shown by `MEM`).

Read an element with `name(index)` anywhere an expression is expected. Write with `name(index) = expr`.

Re-running `DIM` on an already-declared array of the same size zeroes it in place (safe to put at the top of a program). Changing size requires `NEW` first.

```basic
10 DIM A(10)
20 FOR I = 0 TO 9
30   A(I) = I * I
40 NEXT I
50 FOR I = 0 TO 9
60   PRINT A(I)
70 NEXT I
```

```basic
' Bubble sort
10 DIM D(8)
20 D(0)=5 : D(1)=3 : D(2)=8 : D(3)=1
30 D(4)=9 : D(5)=2 : D(6)=7 : D(7)=4
40 FOR I=0 TO 6
50   FOR J=0 TO 6-I
60     IF D(J) <= D(J+1) GOTO 90
70     T=D(J) : D(J)=D(J+1) : D(J+1)=T
90   NEXT J
100 NEXT I
110 FOR I=0 TO 7 : PRINT D(I) : NEXT I
```

---

### Input & Output

#### `PRINT expr [, expr ...] [;]`  or  `? expr`
Print values to the screen. Items separated by `,` print with a space between them. A trailing `;` suppresses the newline. `?` is shorthand for `PRINT`.
```basic
10 PRINT "HELLO", "WORLD"    ' space between
20 PRINT "X="; X             ' no space, no newline after X value
30 ? 1+2
```

To print a character by code use `CHR(n)` inside `PRINT`:
```basic
10 PRINT CHR(65)             ' prints A
```

#### `INPUT [prompt] var`
Prompt the user to enter a number and store it in `var`. The prompt can be a quoted string followed by `;` or `,`.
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
Read one byte from memory address `addr`.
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
Return the ASCII code of the next key in the keyboard buffer, or 0 if no key is waiting. Does not block.
```basic
10 K = INKEY()
20 IF K = 0 GOTO 10
30 PRINT CHR(K)
```

#### `SCRW()` / `SCRH()`
Return the screen width (columns) and height (rows) in characters, calculated from the current font and display resolution. Useful for centering output or adapting layouts to the active font. The boot message also prints these as `WxH` on the version line.
```basic
10 PRINT "SCREEN IS"; SCRW(); "x"; SCRH()
20 LOCATE 0, (SCRW() - 5) / 2
30 PRINT "HELLO"
```

---

### Memory

#### `POKE addr, val`
Write `val` (0–255) to memory address `addr`. Use with care.
```basic
POKE 100, 255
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
Read an analogue pin (returns 0–1023).
```basic
10 PRINT AREAD(0)
```

#### `DELAY ms`
Pause execution for `ms` milliseconds.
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

The display size depends on the active font — use `SCRW()` and `SCRH()` to query columns and rows at runtime. With the default 6×8 font: 34 columns × 28 rows. Pixel coordinates run from (0,0) top-left to (207,223) bottom-right.

**Resolution limit:** 208px wide (26 bytes/row) is the maximum for correct timing at 16 MHz. `render_line3c` at 28+ bytes/row overruns the 1024-cycle Timer1 period, locking out the Timer0 ISR and breaking `millis()`/`delay()`.

Color values: `0` = black (erase), `1` = white (draw), `2` = invert.

#### `CLS`
Clear the screen.

#### `LOCATE row, col`
Move the text cursor to a character position (0-indexed).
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
Graph a mathematical function across the full screen width (208 pixels). The expression is evaluated once per pixel column with variable `X` set to the current domain value; the result is used as the Y coordinate.

All arithmetic is integer — scale expressions to avoid losing precision.

| Form | X range | Y interpretation |
|---|---|---|
| `PLOT expr` | 0 to 207 (pixel columns) | result is a pixel row directly |
| `PLOT expr, xmin, xmax` | xmin to xmax | result is a pixel row directly |
| `PLOT expr, xmin, xmax, ymin, ymax` | xmin to xmax | result mapped: ymax=screen top, ymin=screen bottom |

`PLOT` does not clear the screen first — use `CLS` beforehand if needed, and `LOCATE` / `PRINT` afterwards to add labels.

```basic
' Straight line (direct pixel mode)
CLS
PLOT 112 - X / 2

' Parabola mapped to a math domain
CLS
PLOT X * X, -100, 100, 0, 10000

' Triangle wave
CLS
PLOT 112 - ABS(X - 104), 0, 207

' Draw axes then overlay a sine approximation (integer: sin≈x - x^3/6)
10 CLS
20 LINE 0, 112, 207, 112    ' x-axis
30 LINE 104, 0, 104, 223    ' y-axis
40 PLOT (X - X*X*X/600)*112/100, -100, 100, -112, 112
```

---

### Sound  *(requires `ENABLE_TONES`)*

#### `TONE freq, duration`
Play a tone at `freq` Hz for `duration` ms. Returns immediately (non-blocking).

#### `TONEW freq, duration`
Same as `TONE` but blocks until the tone finishes.

#### `NOTONE`
Stop any currently playing tone.

```basic
10 TONEW 440, 250     ' A4, quarter second
20 TONEW 494, 250     ' B4
30 TONEW 523, 500     ' C5, half second
40 NOTONE
```

---

### EEPROM Storage  *(requires `ENABLE_EEPROM`)*

Supports both internal AVR EEPROM and an external 25LC640 SPI EEPROM (select via pin 9: HIGH = external).

#### `ESAVE`
Save the current program to EEPROM.

#### `ELOAD`
Load a program from EEPROM into memory.

#### `ECHAIN`
Load a program from EEPROM and run it immediately.

#### `ELIST`
Print the raw contents of EEPROM to the screen.

#### `EFORMAT`
Erase all EEPROM contents (writes zeros). Progress dots are shown.

```basic
' Save and reload workflow:
RUN             ' test your program first
ESAVE           ' write to EEPROM
NEW             ' clear RAM
ELOAD           ' read back from EEPROM
LIST            ' verify it loaded correctly
```

---

### SD Card Storage  *(requires `ENABLE_FILEIO`)*

#### `SAVE "filename"`
Save the current program to an SD card file.

#### `LOAD "filename"`
Load a program from an SD card file.

#### `CHAIN "filename"`
Load a program from SD and run it immediately.

#### `FILES`
List all files on the SD card.

```basic
SAVE "GAME.BAS"
FILES
LOAD "GAME.BAS"
RUN
```

---

## Error Messages

| Message | Meaning |
|---|---|
| `What?` | Unrecognised command or syntax error |
| `How?` | Command understood but the operation is impossible (e.g. GOTO missing line, stack overflow) |
| `Sorry!` | Out of memory |
| `break!` | Ctrl+C pressed during RUN |

---

## Example Programs

### Countdown
```basic
10 FOR I = 10 TO 1 STEP -1
20   PRINT I
30   DELAY 500
40 NEXT I
50 PRINT "BLASTOFF"
```

### Guess the Number
```basic
10 RSEED AREAD(0)
20 S = RND(100)+1
30 PRINT "GUESS 1-100"
40 INPUT "? "; G
50 IF G = S GOTO 90
60 IF G < S THEN PRINT "HIGHER" ELSE PRINT "LOWER"
70 GOTO 40
90 PRINT "CORRECT!"
```

### Bouncing Pixel
```basic
10 CLS
20 X = 10 : Y = 10
30 P = 1 : Q = 1
40 PIXEL X, Y, 0
50 X = X + P : Y = Y + Q
60 IF X <= 0 OR X >= 207 THEN P = -P
70 IF Y <= 0 OR Y >= 223 THEN Q = -Q
80 PIXEL X, Y
90 GOTO 40
```

### Sine-wave Plot (integer approximation)
```basic
10 CLS
20 FOR X = 0 TO 207
30   A = X * 2
40   IF A > 180 THEN A = A - 360
50   Y = 112 + A * 110 / 360
60   PIXEL X, Y
70 NEXT X
```

---

## Memory Layout

```
[ Program lines ] [ Stack ] [ Variables A–Z (26 × 2 bytes) ]
```

`MEM` reports the gap between the end of program storage and the start of the variable block — this is the usable program space. On boot with all optional features disabled: **7732 bytes free**.

The software stack (FOR / GOSUB / WHILE frames) grows down from the variable block. Each `FOR` or `WHILE` frame uses 9 bytes; each `GOSUB` frame uses 5 bytes.
