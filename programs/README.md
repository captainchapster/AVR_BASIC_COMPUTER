# Programs

Programs to load and run. The apps do something useful; the rest are games and small demos.

## Loading a program

- **From an SD card** (if the firmware is built with `ENABLE_FILEIO`): copy the `.BAS` file onto the card, then type `LOAD "CALC.BAS"` and `RUN`. Use `FILES` to see what is on the card. Names must be 8.3, so copy `ODE_TO_JOY.BAS` as something like `ODE.BAS`.
- **In the emulator:** `emulator\build\avremu.exe programs\CALC.BAS` types it in once the computer has started. You can also drop the file onto the window. Then type `RUN`.
- Once a program is in, `ESAVE` keeps it in the EEPROM, so `ELOAD` brings it back without the card.

Esc stops any program. They all work on the TV and on the colour card, sizing themselves to the screen with `SCRW()`, `SCRH()`, `PIXW()` and `PIXH()`, except RAINBOW, which is for the colour card, and TRIO, which is for the sound chip.

## Apps

A word processor and a spreadsheet are built into the firmware: type `WORDPRO` or `SHEET`. They are faster and hold far more than the BASIC versions below, and they save their work themselves. See the main README.

| Program | What it does | Keys |
|---|---|---|
| **WORDPRO** | The BASIC version of the built-in word processor, as an example of a bigger program: 44 lines of 32 letters, with words wrapping onto the next line as you type. Counts words and letters. | Type, arrows, Backspace, Enter, Page Up/Down. **Tab** for the menu: save, load, new, word count |
| **SHEET** | The BASIC version of the built-in spreadsheet: 5 columns (A–E) by 15 rows. A cell holds a number, a label, or a formula: `=B2+C2`, `=A1*3`, `=SUM(A1:A5)`, `AVG`, `MIN`, `MAX`. Whole numbers only, -32768 to 32767. | Arrows move. Typing fills the cell, Enter edits it, Backspace clears it. **/** for the menu: save, load, new |
| **CALC** | A calculator with 8 digits and 4 decimal places, a memory, and an on-screen keypad that clicks. | 0–9 . + - * / and Enter. C clears, N changes the sign, M adds to the memory, R recalls it, Q clears it |
| **GRAPH** | Plots up to 4 curves, either `Y=(AX³+BX²+CX+D)/E` or `Y=(A·SIN(BX+C)+D)/E`, and shows where each crosses zero. | F adds a curve, + and - zoom, T traces a curve with the arrows, C clears |
| **ORBIT** | Newton's cannon: launch a satellite sideways above the Earth and watch it fall round it, or escape. Shows the height, the speed, and each orbit's time and low and high points, using real gravity. | Arrows set the speed and height, A and Z the angle, Space launches. 1–4 are examples: a low orbit, an ellipse, a high orbit and an escape |

### Saving your work

The BASIC WORDPRO and SHEET save into an EEPROM slot, or onto the memory card if one is plugged in. They use `EWRITE` and `EREAD`, so any program can do the same (see the README).

With the EEPROM in one slot, saving a document replaces a program saved there, and the app asks first. To keep programs and documents apart, split the EEPROM first. `EPARTITION 2` gives two slots of about 2 KB on the chip; `EPARTITION 4` gives four on the card. **This erases everything on it.** The apps then ask which slot to use.

| BASIC app | Space needed |
|---|---|
| WORDPRO | 1501 bytes |
| SHEET | 603 bytes |

## Games and demos

| Program | What it is |
|---|---|
| **INVADERS** | Space Invaders with sprites |
| **RAINBOW** | For the colour video card: the 16 colours, a star of lines and rings of circles in changing inks. In the emulator its picture shows on the colour screen |
| **TRIO** | For the Rev 2 board's sound chip: the Minuet in G from the Anna Magdalena Bach notebook on all four voices (tune, bass, an inner part and a noise beat), each with its own wave and envelope, sent a bar ahead with `PLAY` while the screen counts the bars. Without the card it says `NO SOUND CARD` |
| **LANDER** | Lunar Lander: keys 0–5 set the thrust |
| **LANDER_S** | Lunar Lander with a sprite lander |
| **ODE_TO_JOY** | Plays Beethoven's tune on the buzzer, from arrays of notes |
| **CIRCLES** | Random circles |
| **MAZE** | The classic one-line maze, from `/` and `\` |

The `DEMOS` command has more, built into the firmware.
