# Changelog

## v1.12 — 2026-12-30

- **The sound chip** (hardware/rev2/sound), on the Rev 2 main board: U5, an ATmega328P in a socket, on the CPU's crystal (the CPU's XTAL2, at full swing, drives its XTAL1). Each of its four voices plays square, triangle, sawtooth or noise, with an ADSR envelope and a queue of 32 notes, mixed 19536 times a second into PWM, which goes through an RC filter (R25, C23) and R26 into the amplifier's mixer with PD7 and BUS_AUDIO. It plays tunes from text on its own (the music macro language), so the main computer only sends them. It's an SPI slave on BUS_CS2 with its ready line on BUS_GPIO2, so those two bus pins are now the sound chip's. It started as a card stacked on the colour card, and moved onto the board: every machine should have it, and the stack needed a taller case.
- **The CPU programs the sound chip.** The main firmware carries its firmware (`sound_fw.h`, which `emulator/build.py` writes) and, at power-on, asks the chip for the CRC of its flash (its new command `0x07`). If the chip is new or holds another version, the CPU holds its reset low on PD4 and writes it in over the SPI, fuses too, showing `WRITING THE SOUND CHIP`: about 1.5 s for a new chip, a third of a second for an update. So the board has one ISP header, the CPU's, and `flash.py` updates both chips. A diode that held the CPU in reset while the sound chip's own header was used is gone: a CPU held in reset listens to the SPI too, so it would have been programmed along with the sound chip, or broken the programming.
- **Rev 2's video fixed:** the pixels are on PA7 (TVout's fast output), as on rev 1, not PD4. The draft had the video resistor on PD4, which would have given a picture with sync and no pixels. PD4 is now the sound chip's reset, and the user port is +5 V, PC4-PC7 and GND.
- **The CPU sends the sound chip a byte every 14 µs** (10 µs after each, from 4): the chip spends about 8 µs on each one, and long bursts closer together held up its sample interrupt.
- **The colour card's D1 is gone**, and the card no longer connects to the bus RESET. D1 held the main CPU in reset while the card was programmed, but a CPU in reset listens to the programmer too, and as both chips are ATmega1284Ps it would have taken the card's firmware and lost BASIC. The card is now programmed out of the computer, powered by the USBasp.
- **BASIC's sound commands:** `SOUND v,f,ms[,vol]` queues a note, `ENVELOPE v,wave,a,d,s,r` sets a voice's sound, `PLAY v,text$` plays a tune, `QUIET` stops everything, and `PLAYING(v)` says whether a voice is busy. `TONE`, `TONEW`, `NOTONE` and the start-up chirp go to the sound chip when it's there. Without the chip, `SOUND` plays on the buzzer, `ENVELOPE` does nothing, and `PLAY` says `NO SOUND CHIP`. Esc and errors stop the sound. HELP has a sound page (7 pages now). A new program, `programs/TRIO.BAS`, plays a minuet on all four voices.
- **The Rev 2 board's layout, reviewed:** every part re-placed in groups that follow the signals: power, keyboard and video along the back; the CPU across the middle with its crystal over the XTAL pins; the sound chip above the CPU, its clock pin by the CPU's crystal; the joystick's pull-ups in a row by port A; the mixer, the amplifier and its capacitors at the front left; the clock under the speaker; the front panel along the front edge. References sit on each part's body, the silkscreen labels every socket and group, and the design rules check has no silkscreen overlaps. The case is unchanged in size.
- **The emulator has the sound chip:** a third chip, an ATmega328P (2 KB RAM, its own interrupt vectors, pin-change interrupts), with its PWM mixed into the PC's sound. F4 takes it out or puts it in; `--sound`, `EMU_WAV=file.wav`, and `@sound in` / `@sound out` in scripts. `emulator/check.py` has 15 sound tests, which measure the pitch of what comes out. `emulator/soundemu.cpp` is a bench for the card alone.
- **VGA on the colour card.** The card now makes a VGA monitor's 640 × 480 at 60 Hz, as well as the TV's 15 kHz RGB: a slide switch on the card (SW1, on PC3) picks one, and the card changes over within three frames when it is flicked, keeping its screen. On VGA the 256 × 192 picture fills the monitor's width, each line drawn twice, with a border above and below; the pixels go out at 10 MHz, 16 cycles a cell, and the 384 picture lines are drawn with interrupts off, timed to the cycle like the TV's. The main computer is unchanged: sending to the card runs at about 72% of the TV's speed. The card's DE-9 is now a DE-15 HD VGA socket in the same place (the same shell, so the case's cover only gets a new label), with 100 Ω syncs and RGB select on pin 9 for a VGA to SCART lead (wiring in the card's README). None of it is tested on real parts.
- **The emulator** shows the card at VGA by default: F5 flicks its switch, `--card-tv` starts it at TV, and `@card vga` / `@card tv` flick it in a script. Its timer 2 now has fast PWM with OC2B, GTCCR starts timers together, and timer 1 sets ICF1 at TOP. `emulator/check.py` runs the colour tests at VGA, and three more at TV and flicking the switch.
- **The start-up chirp** is 120 ms on the colour card. Nothing stopped it during the two seconds the computer waits for the keyboard, and on the TV only TVout's frame count did, so on the card it went on until `READY.`.
- **`PIXW()` and `PIXH()`**: the screen's size in pixels, 208 × 224 on the TV and 256 × 192 on the colour card.
- **Every demo and program at both screen sizes.** The 25 built-in demos and the programs in `programs/` read the screen's size and fit themselves to it, where they had the TV's numbers built in: on the card they fill its wider, shorter screen, and their text keeps to its 32 columns. On the TV they look as they did, except a few lines of text cut to fit 32 columns (LUNAR LANDER's status line, MANDELBROT's last line, the adventure's word list and ORBIT's keys). `emulator/check.py` runs every demo and program on the card and fails on any error. MANDELBROT draws in about a quarter of the time on the card, as the main chip has no TV picture to make.
- HELP page 3 lists `PIXW()` and `PIXH()`, with `DATA` and `READ` on one line.
- **12624 bytes free with the colour card**, where the TV has 6799. The TV's picture is now the bottom 5825 bytes of BASIC's memory, under the program, instead of a block TVout takes from the heap; with the card as the display TVout never runs, and BASIC has them. When the card is lost the program stops, and at the prompt it moves up to make room for the TV's picture, with the line being typed. Arrays are cleared if they are in the way, and a program too big for the TV is lost (`TOO BIG FOR THE TV: PROGRAM LOST`). The C stack check now works with nothing on the heap. `emulator/check.py` has two more colour tests.
- **The colour card is the display when it is fitted.** At power-on the computer looks for the card; if it answers, its screen is the display, white on blue, and TVout is never started, so the main chip spends no time drawing a picture nobody watches. Hold a key down while switching on to use the TV instead: the card's screen says `THE TV IS THE DISPLAY`. If the card stops answering, the TV starts and takes over, saying `COLOUR CARD LOST`, and the line being typed comes across. `SCREEN` and the `COLOUR` item in `SETTINGS` are gone. With no TVout to poll it, the keyboard is read by the USART's receive interrupt.
- **The emulator's `--hold-key`** holds Space down at power-on, and `@colour out` / `@colour in` take the colour card out or put it in during a script. `emulator/check.py` has two new colour tests, for both; a sixth field of a colour test gives more emulator options.
- RAINBOW no longer needs `SCREEN`, and waits for a key at the end.
- **The clock chip** (the Rev 2 board's DS1307): `TIME h,m[,s]` and `DATE d,m,y` set it, `TIME$` gives `12:34:56` and `DATE$` `TUE 29 DEC 2026`, and `HOUR()`, `MINUTE()`, `SECOND()`, `DAY()`, `MONTH()` and `YEAR()` give the parts. Without the chip (the Rev 1 board) `TIME$` and `DATE$` are empty and the numbers -1, and `TIME` and `DATE` say `NO CLOCK`. The chip's I2C unit is driven directly, with no buffers, so it takes no RAM (Arduino's Wire library would take about 130 bytes), and 2 KB of flash with the HELP lines and the demo. The HELP display page lists the clock and colour commands.
- **The CLOCK demo** reads the time from the chip instead of asking for it, when there is one.
- **The full-screen tools on the colour screen.** With the card as the display, `WORDPRO`, `SHEET`, `HELP`, `SETTINGS`, `DEMOS` and the sprite editor (`SEDIT`) come up there, sized to its 32 × 24: they draw through the display layer, on a grid of cells, instead of on the TV. The `DEMOS` list scrolls when it doesn't fit, and redraws only the marker as it moves. The logo screen at power-on has a colour version of its own. HELP page 4 and the apps' messages are cut to fit 32 columns, and the apps' menus read `S)AVE L)OAD N)EW Q)UIT`. SETTINGS and DEMOS kept their text in RAM, and now keep it in flash. The card has two more commands: 0x1F BLOCK blanks or inverts a run of cells, and 0x0E scrolls the screen down.
- **The sprite editor** shows a cell for each of the sprite's pixels, and the sprite itself at full size beside them.
- **The emulator's `@reset`** switches it off and on again in a script, keeping the EEPROM: `emulator/check.py` uses it for the logo screen.
- **`SPRITE` and `POINT` work on the colour screen.** The card has two new commands: 0x1D READ asks whether a pixel is set, and the card answers over MISO at the start of a line, and 0x1E SPRITE draws an 8 × 8 picture.
- **One display layer** (`display.ino`): the console, the line editor, `CLS`, `LOCATE`, `SCRW()` and `SCRH()` and the drawing statements go through one set of calls for the TV or the card. The console's cursor is a column and a row on both, where it was pixels on the TV.
- **The card's timing**: it drops BUS_GPIO1 168 cycles before a line ends, not 100, and its blanking wait allows for entries up to 79 cycles late. With the main computer sending as fast as it can, the SPI interrupt held it off by up to 50 cycles, more than the 31 it allowed, and 260 border lines in a test were blanked late. The ready-drop interrupt now also takes in a byte already waiting, so a second one can't land on top of it.
- **The emulator's SPI master** now takes 8 SPI clocks a byte, as the chip does. A transfer used to finish at once, so the emulated computer sent to the card faster than a real one can. With the card in, the headless typist types a key every 25 ms, as a fast person would: on the colour screen a key can wait 12 ms for the card's picture.
- **The emulator has the clock chip**, on the chip's I2C unit, which it now models. In the window it starts at the PC's time, F7 takes it out, and a time it is set to is kept in `emulator/saves/clock.bin`, as its coin cell would. Headless runs have it only with `--rtc now` or `--rtc 2026-12-29T10:00:00`. The PC rig has one too, with `RTC=` set, and `tests/cases.py` and `emulator/check.py` have nine clock tests.

## v1.11 — 2026-12-29

- **Colour, from the colour video card** (hardware/rev2/cards/colour_video): `SCREEN 1` moves the console to the card's screen, 32 × 24 characters: typing and the line editor, `PRINT`, `INPUT`, `LIST`, errors and `READY.`, with `CLS`, `LOCATE`, `PIXEL`, `LINE`, `BOX`, `CIRCLE` and `PLOT`. `INK`, `PAPER` and `BORDER` set its colours (0-15). `SCREEN 0` goes back to the TV. Without the card they stop with `NO COLOUR CARD`, and if the card stops answering the console comes back to the TV. `SETTINGS` has a new `COLOUR` item, to start on the colour screen when the card is there. The full-screen tools and sprites stay on the TV. It takes no RAM (the state is in GPIOR0) and 1.5 KB of flash. A new program, `programs/RAINBOW.BAS`, shows it off.
- **The card's firmware** is in `hardware/rev2/cards/colour_video/firmware`. Its bytes work like a terminal's: characters and line endings are drawn at its own text cursor, and the commands are 0x10-0x1C, with 16-bit coordinates. 0x1C flips a cell for the cursor.
- **The emulator has the card** on its system bus: a second chip at 20 MHz, run in step with the main one, with its RGB output drawn beside the TV. F6 puts it in or takes it out; `--colour` and `--colour-shot` for headless runs. Headless runs print the card's screen as text after the TV's, under `<COLOUR SCREEN>`. `emulator/check.py` has nine colour card tests, which read the colours off the card's picture and the text off its screen.
- The emulator's timers 0 and 1 no longer count prescaler cycles left over from an earlier clock setting all at once when the clock changes.

## v1.10 — 2026-12-24

- **The older demos are redone** to look and play like the new ones, most of them with sound:
  - LUNAR LANDER: rough ground with a landing pad, stars, a flame and an engine rumble, sideways thrust on the arrows, a crash with debris, and levels with less fuel each time.
  - BOUNCING BALLS (was BOUNCE BALL): five balls under gravity, each ringing its own note when it lands; Space kicks them up.
  - RAINDROPS (was RANDOM CIRCLES): ripples spreading over the screen, with a plink for each drop.
  - KALEIDOSCOPE (was RANDOM LINES): a bouncing line mirrored four ways, with a trail.
  - FRACTALS (was SIERPINSKI): the triangle, a ring of pentagons and a fern; a key goes on to the next.
  - ALIEN RAID (was SPACE INVADERS): rows of marching aliens with their thump, bombs, waves, lives and a score.
  - GAME OF LIFE: a 30×24 grid (16×14 before) at about 1.5 s a generation (7 s before), with a tick that tells how much changed. Space or a pattern that has settled starts a new one.
  - ODE TO JOY: the theme drawn as sheet music, with the note playing marked.
  - PIANO: R records what you play and P plays it back with the same timing.
  - SOUND EFFECTS: 0 plays all nine. SIMON keeps your best score.
- **Graphics are faster.** `SPRITE` takes 0.8 ms (it was 2.3), a long `LINE` half the time it did, and `CIRCLE` a little less: they draw into the screen memory a byte at a time.
- **Every statement is faster:** `A=B` takes 0.18 ms (it was 0.37). Expressions looked up the comparison and `AND`/`OR` tables after every value, even with nothing there to find.
- `TONE`, `TONEW` and `NOTONE` are always there. Without `ENABLE_TONES` they make no sound, and `TONEW` still waits, so programs with sound run on a board without a buzzer.

- **A missing memory card is noticed.** With pin 9 (MEM_SELECT) high and the card pulled out, `MEM` showed made-up slot figures and `ESAVE` waited for ever for the card to finish writing. Now the card has to answer before it is used: `MEM` says `NO MEMORY CARD`, and `ESAVE`, `ELOAD`, `ECHAIN`, `ELIST`, `EFORMAT`, `EPARTITION`, `EWRITE`, `EREAD`, `ESLOT`, `ESIZE`, `ELEN` and the WORDPRO and SHEET saves stop with that error. A card pulled out during a save stops it with the same error at the next write (within 20 ms) and the program in memory is kept. It takes no RAM. The emulator can model it: `--jumper` holds pin 9 high with no card in, and scripts can pull the card out with `@card out` (or `@card out N`, N ms into the line before) and put it back with `@card in`. `emulator/check.py` has four memory card tests.
- **Short sounds always play, and for as long as asked.** `TONE` was timed by the video library in TV frames, counted at 60 a second and rounded down, so anything under 17 ms (the clock's tick, bounce and hit clicks) stopped at the next frame, anywhere from 0 to 20 ms later, and often wasn't heard, and long tones played a fifth too long. Now BASIC stops each tone at its time, to about a millisecond: a 4 ms tick measures 3 to 6 ms on the emulated chip (it was 0.4 to 18 ms) and a 200 ms tone 200 ms (it was 242). It takes no RAM: the end time is kept in the chip's spare GPIOR registers.
- The emulator can list every tone it plays, with its length and frequency: `EMU_TONES=1`.

## v1.9 — 2026-12-23

- **Twelve new DEMOS**, 25 in all:
  - graphics: WIREFRAME CUBE, MANDELBROT and SPIROGRAPH;
  - games: TEXT ADVENTURE (*The Dark Lighthouse*), HANGMAN, HI-LO, WORD RAIN (a typing game), BRICK BASH, WORM and ARTILLERY (two players);
  - and CLOCK and MORSE CODE.
  The ones with sound need `ENABLE_TONES`. They are BASIC programs in flash, as before, so `LIST` shows how they work.
- **`POINT(x, y)`** gives 1 if a pixel is lit, 0 if not. Games use it to see what is in the way.
- **Assignments are about 4 times faster** (`A=I` takes 0.5 ms, from 2 ms). A line such as `A=5` was compared to every keyword's spelling before it was run as an assignment.
- The tests check that each demo loads and runs without an error, on the PC and on the emulated chip.

## v1.8 — 2026-12-23

- **Six more tunes in the JUKEBOX**, nine in all: Für Elise (Beethoven), the Turkish March (Mozart), the Can-can (Offenbach), Morning Mood (Grieg), the Toccata in D minor (Bach) and The Blue Danube (Strauss), as well as In the Hall of the Mountain King, The Entertainer and Greensleeves. Press 1 to 9.

## v1.7 — 2026-12-23

- **1,100 more bytes for BASIC: 6,799 free** (was 5,699). The SD card is now off by default, since the board doesn't need one: the EEPROM slots and the memory card do the saving. It also frees 11 KB of flash. To have it back, uncomment `#define ENABLE_FILEIO`; HELP lists the SD commands only when it is on. WORDPRO and SHEET get the room too: a document can now be about 6,700 characters.
- **SHEET: long labels run on** into the empty cells to their right, as in a real spreadsheet, up to the next cell that holds something. Before, they were cut off at the column edge.
- The sketch is split into files by subject (`boot.ino`, `editor.ino`, `expr.ino`, `graphics.ino`, `io.ino`, `storage.ino`, `tokens.ino`), so it is easier to find your way round; the main file keeps the interpreter loop. The firmware is unchanged: every function is the same size as before.
- The PC tests join the files the way the Arduino tools do, so they no longer need a hand-kept list of function prototypes.

## v1.6 — 2026-12-23

- **A word processor and a spreadsheet are built into the firmware:** type `WORDPRO` or `SHEET`. They are written in C (in the new `apps.ino`), so the whole free memory holds the document, and the program in memory is kept.
  - WORDPRO: about 5,600 characters with nothing else loaded (the BASIC version held 1,400), word wrap, paragraphs, Page Up/Down, word count.
  - SHEET: cells A1 to Z99, numbers with two decimal places (money adds up exactly), labels, and formulas with `+ - * /`, brackets, `SUM`, `AVG`, `MIN` and `MAX`. It recalculates after every entry and shows `ERROR` for division by zero and formulas that use each other.
  - Both save in an EEPROM slot or on the memory card, in the `EWRITE` format, and ask before replacing a program or other data, or losing unsaved work.
  - They cost about 13 KB of flash and no RAM. The BASIC WORDPRO and SHEET stay in `programs/` as examples.

## v1.5 — 2026-12-23

- **Programs take about a fifth less memory.** Keywords are now stored as one-byte tokens, as on a C64 or BBC Micro. The BASIC WORDPRO takes 850 bytes less and SHEET 1029. `LIST`, `EDIT`, `SAVE` and `ESAVE` spell the keywords out again, so listings look the same and saved programs stay plain text: programs saved before this version load as they are. A filename typed without quotes, such as `LOAD ORBIT.BAS`, still works even though it contains a keyword (OR).

## v1.4 — 2026-12-23

- **Apps to load, in `programs/`:** WORDPRO (a word processor), SHEET (a spreadsheet), CALC (a 12-digit calculator), GRAPH (plots up to four curves, finds where they cross zero and traces them) and ORBIT (fire a cannonball round the Earth). `programs/README.md` lists them all, with how to load them.
- **Programs can save their data**, in an EEPROM slot or on the memory card: `EWRITE slot, A(), B, C$` saves numbers, strings and whole arrays, and `EREAD` reads them back. `ESLOT(n)` says whether a slot is empty or holds a program or data, `ESIZE()` gives the slot size and `ELEN(n)` the length of the data in one. `ELIST` marks data slots `DATA`. New errors `SLOT HOLDS DATA` and `DATA DOES NOT MATCH`; `PROGRAM TOO BIG FOR SLOT` is now `TOO BIG FOR SLOT`.
- **Keys aren't lost while a program is busy.** They wait in a queue of 8 for `INKEY()`; before, only the last one was kept.
- `INKEY()` now returns Tab (9), Page Up (25) and Page Down (26).
- `DIM` arrays can be bigger than 255 elements: the limit is free memory.
- **`flash.py`** (or double-click `flash.bat`): builds the firmware and flashes it through a USBasp in one step, with a progress bar, with the board settings fixed so nothing has to be picked in the Arduino IDE. It checks the chip first, and asks before a flash that would erase the saved programs and SETTINGS. `--fuses` sets up a new chip.
- `emulator/build.py` uses the same fixed board settings, so the emulator always runs exactly the firmware that gets flashed.

## v1.3 — 2026-12-22

The prompt now works like a Commodore 64's.

- **`READY.` is the prompt.** The `>` before each line has gone: `READY.` and then the cursor on the next line, as on the C64. Lines now have one more character on their first row. `INPUT` still asks with `?`.
- **`READY.` after every command**, including direct ones such as `PRINT 2+3`, which used to come back with no message. Typing a program line still gives no message, as on the C64.
- **`READY.` always starts a new line.** A program that ended with `PRINT X;` used to leave it on the same line (`123READY.`).

---

## v1.2 — 2026-12-22

Sound demos, and an emulator to run the real firmware on a Windows PC.

- **Five new sound demos** in `DEMOS`: PIANO, SOUND EFFECTS, SIMON, JUKEBOX (Grieg, Joplin and Greensleeves) and MUSIC MACHINE. BOUNCE BALL now clicks when it hits a wall. They live in Flash, so the free memory is unchanged (5699 bytes).
- **Esc always stops a program.** A program waiting on `INKEY()` could get the Esc as a key instead (SIMON's "any key to play again" restarted rather than stopping); `INKEY()` now leaves Esc for the break check.
- **Emulator** (`emulator/`): a Windows program that runs the real firmware on an emulated ATmega1284p at the real machine's speed, with the screen in a window, the PC keyboard as the PS/2 keyboard, sound, and the EEPROM and memory card saved between runs. `python emulator/build.py --run` builds and starts it.
- `emulator/check.py` runs the test scripts on the emulated chip and compares the screens with the PC test rig. It covers what the PC rig can't, such as the chip's real stack limit.

---

## v1.1 — 2026-12-22

The computer now starts like an 80s home computer: the banner appears straight away and it is ready to type on in about 2 seconds, down from as much as 13.

- **New start-up banner**, in the style of the Commodore 64:

  ```
  **** AVR BASIC COMPUTER V1.1 ****

   16K RAM SYSTEM  5699 BYTES FREE

        (C) 2026 ALEX HIGGINS
       BASED ON TINYBASIC PLUS
  ```

  Every line is centred and fits the narrowest font. With font8x8 the memory line splits over two lines. The EEPROM size has moved off the banner; `MEM` still shows it.
- **Video comes on first.** The banner is on screen while the keyboard gets its 2 seconds to start up, instead of a blank screen. The keyboard handshake briefly turns interrupts off, so the picture may jump once at power-on.
- **The logo screen is now a setting**, `LOGO` in `SETTINGS`, off by default. With it on, the computer starts as before: the chip picture, then "PRESS ANY KEY" for up to 10 seconds.
- **One short beep** at power-on instead of the five-note jingle, like the BBC Micro. `BEEP` in `SETTINGS` still turns it off.
- **`BYE` is a quick restart:** it clears the screen and shows the banner instead of the logo screen.
- `MEM` prints `BYTES FREE` without a full stop, to match the banner.

---

## v1.0 — 2026-12-22

First complete release: everything from v0.37 to v0.40, which has been flashed and run on the real machine.

- The keyboard gets 2 seconds to start up at power-on instead of 750 ms, to give slow keyboards time to start.

---

## v0.40 — 2026-12-21

### New Features

- **Clear error messages** replace `What?`, `How?` and `Sorry!`, for example `DIVISION BY ZERO IN 40` or `NEXT WITHOUT FOR IN 120`. For syntax errors the line is shown with `^` in front of the problem. The README lists them all.
- **`INPUT` asks again** after an answer that isn't a number or doesn't fit, instead of stopping the program. Pressing Enter on its own also asks again.
- **ESC reports the line**: `BREAK IN 40`.

### Behaviour Changes

- Numbers above 65535 are an error. They used to wrap silently.
- `READY.` now appears after every error.

### Bug Fixes

- An error was forgotten if an array was read later in the same expression, so `X=1/0+A(1)` gave a wrong result without a message.
- `INPUT` ignored anything after the number, so `7 8` was read as 7.
- Errors and breaks no longer continue on the same row as unfinished `PRINT …;` output.

---

## v0.39 — 2026-12-21

### New Features

- **`EDIT line`** puts a stored line back at the prompt to be changed.
- **Line editing everywhere**: the left and right arrows move through the line, typing inserts, and Backspace removes the character before the cursor. This also works in `INPUT` and on lines recalled with Up.
- **ESC clears the line** at the prompt.
- **`INKEY()` returns the arrow keys**: up 11, down 10, left 29, right 28. Left used to return 8, the same as Backspace, and right returned 0.

### Improvements

- The cursor inverts what is under it instead of erasing it, and shows as soon as the prompt appears. With `BLINK: OFF` it is now steady rather than invisible.
- Up no longer brings back a shortened copy of lines over 80 characters.

### Bug Fixes

- With the 4x6 font, text on the last row was written past the end of the framebuffer.
- The cursor could erase the first character of the last row.

---

## v0.38 — 2026-12-21

### New Features

- **String expressions**: join strings with `+`, and use `LEFT$`, `RIGHT$`, `MID$`, `CHR$` and `STR$` in assignments, `PRINT` and comparisons.
- **`ASC` and `VAL`**, and `LEN` now accepts any string expression.
- **String comparisons work anywhere a condition does**, so `IF A$="Y" OR A$="N"` and `WHILE A$<>""` are possible.
- **Tests**: `python tests/run.py` runs the interpreter on a PC against simulated hardware.

### Bug Fixes

- Very deeply nested parentheses could overflow the stack and crash the machine. They now give an error.

---

## v0.37 — 2026-12-21

A full review of the interpreter. Checked by building the firmware and by running the interpreter on a PC with simulated hardware.

### Behaviour Changes

- **`AND` / `OR` are now bitwise**, as in most BASICs. Conditions built from comparisons work as before. `IF A AND B` on plain numbers now tests shared bits. Space Invaders already relied on this: its `I AND P` alien mask never worked, so shot aliens stayed on screen.
- **`GOTO`, `GOSUB`, `ON` and `IF … THEN` to a missing line stop with `How?`** as documented, instead of silently using the next line.
- **`POKE` uses the same addresses as `PEEK` and `DUMP`** and rejects offsets outside program memory. It used to write to raw chip addresses, so the documented `POKE 100, 255` hit a hardware control register.
- **`RUN` clears arrays**, so a `DIM` size can be edited without `NEW`. `RUN line` is new.
- **`PRINT` on its own prints a blank line.**

### Bug Fixes: crashes and lost programs

- `SAVE`, `LOAD`, `CHAIN` and `FILES` never worked, because the SD card was never initialised. The card is now initialised on every command, so it can be swapped. `FILES` also printed garbage names and cut off sizes over 64 KB.
- `LOAD` and `ELOAD` erased the current program even when there was nothing to load.
- `CIRCLE` near a screen edge, `LINE` at y=224 and off-screen `LOCATE` wrote outside the framebuffer. All shapes are now clipped.
- Lines over 250 characters hung the machine.
- Filling program memory left no room to type any command, including `NEW`. The last 48 bytes are now reserved.
- A second `DIM` of an array with 128 or more elements never finished.
- `SAVE` or `ESAVE` inside a program could save only part of it, and `SAVE` damaged its own line. `SAVE` without a name read past the end of the line.
- Line numbers above 32767 were listed and saved as negative numbers.
- `AREAD(0)`–`AREAD(7)` changed the pins used by the keyboard, SD card and SPI.
- Scrolling cleared one byte after the framebuffer, which could damage an open SD file.

### Bug Fixes: language

- `IF A$="X" THEN …` failed with `What?` whenever there was a space before `THEN`.
- `2 * 3 + 1` failed when there was a space after the second number. `007` was rejected.
- Statements after `DELAY`, `INPUT A$`, `WHILE`, `WEND` or `ON … GOSUB` on the same line were skipped. `WHILE INKEY()=0: WEND` now waits, so the Sierpinski demo stays on screen.
- After a program error, the next direct command carried on running the program.
- `RETURN` from inside a `FOR` or `WHILE` loop corrupted the stack. Leaving a loop with `GOTO` leaked stack space until `Sorry!`.
- `FOR` loops ending near 32767 never finished.
- `NEXT` without a variable, `NEXT I :`, `END` before `:` or `ELSE`, and `PRINT …; ELSE` failed.
- String literals over 32 characters caused an error, or shifted later `READ` values. They are now cut to 32.
- An apostrophe inside a double-quoted string stopped the rest of the line from being converted to upper case.
- `INPUT` in direct mode could overwrite the command being run.
- A failed `CHAIN` made the next `LOAD` start running.
- The last character of an SD file without a final newline was lost.
- `-32768` printed incorrectly.

### Improvements

- ESC now interrupts `INPUT`, `DELAY`, `TONEW`, `LIST` and `FILES`.
- `TONEW 0,ms` is a rest. A full input line beeps instead of printing a stray character.
- The down arrow no longer acts as Enter at the prompt, and the arrow keys work in the demo menu.
- A program too big to load reports `Sorry!` after the line count and does not auto-run.
- EEPROM writes skip unchanged bytes, which is faster and reduces wear.
- `ENABLE_EEPROM`, `ENABLE_FILEIO` and `ENABLE_TONES` can each be turned off and still build.
- Corrected the help pages and README (`BOX`, `CHAIN`, `LIST`, `PLOT`, EEPROM slots, build commands).

---

## v0.36 — 2026-04-29

### Bug Fix

- **Sierpinski demo rendered a diagonal line instead of a triangle** — `R=RND(3)` returns 0–2, but the three `IF` branches checked `R=1`, `R=2`, `R=3`. `R=3` never fired (the bottom-right vertex was never used) and `R=0` silently did nothing. With only two active vertices the chaos game converges to a line segment between them, which is exactly the upward-sloping line that appeared. Fixed to `R=RND(3)+1` so R is 1, 2, or 3. Iteration count also bumped from 5000 to 6000 for better density now that all three regions are correctly sampled.

---

## v0.35 — 2026-04-29

### New Features

- **Game of Life demo** — Conway's Game of Life added to the built-in demo library (`DEMOS` → `GAME OF LIFE`). Implementation details:
  - 16×14 toroidal grid (224 cells, wraps at all edges) rendered as 8×8 pixel sprites. Display is 128×112 pixels, centred horizontally with a border, generation counter at the bottom.
  - Initial state is randomised with `RSEED MILLIS()` so each run is different.
  - Survival rules encoded in a `DIM V(18)` lookup table loaded via `DATA`/`READ` (showcases v0.34's new DATA feature). `N(I) = V(G(I)*9+A)` evaluates next-gen state in one expression.
  - Wrapping coordinates computed inline: `L=(X+15)%16`, `M=(X+1)%16`, `P=(Y+13)%14*16`, `Q=(Y+1)%14*16` so all 8 neighbours are summed in a single BASIC statement.
  - Only changed cells are redrawn (`IF N(I)<>G(I) THEN SPRITE ...`), keeping display updates minimal.
  - Any key exits; `RSEED MILLIS()` ensures a different random seed on each run.
- `NUM_DEMOS` incremented to 7 (without `ENABLE_TONES`) / 8 (with).

---

## v0.34 — 2026-04-29

### New Features

- **`DATA` / `READ` / `RESTORE`** — classic BASIC data embedding:
  - `DATA v[, v, ...]` — embeds constant values in the program. DATA lines are skipped during normal execution and only consumed when `READ` is called. Values support the full expression syntax (integer literals, hex `$FF`, negative numbers, arithmetic).
  - `READ var [, var, ...]` — reads the next value(s) from the DATA stream in program order. Supports integer variables (`READ A`), array elements (`READ A(I)`), and string variables (`READ A$`). Out-of-data raises `How?`.
  - `RESTORE` — resets the read pointer to the first DATA line so the sequence can be replayed. The pointer also resets automatically on `RUN`, `NEW`, `LOAD`, `ELOAD`, and program reset.
  - Implemented via `data_advance()`, a helper that walks line headers using the length byte (O(1) per line) and positions `data_ptr` at the next unread value character.

---

## v0.33 — 2026-04-29

### Bug Fixes

- **`arrays_top` wrong after LOAD / ELOAD / DEMOS** — all three load paths set `arrays_top = variables_begin` instead of `arrays_top = string_begin`. This allowed `DIM` after any load to allocate array storage inside the string variable region (`A$`–`Z$`), silently corrupting string variables. Fixed to `arrays_top = string_begin`.
- **`num_sprites` not reset on LOAD / ELOAD** — the sprite lookup table retained entries pointing into memory that had been overwritten by the newly loaded program. Added `num_sprites = 0` to both load paths (consistent with `demos_menu` and `KW_NEW` which already reset it).

### Dead Code Removal

- Removed `#define ARDUINO 1` — leftover from the removed PC build; no `#ifdef ARDUINO` guards remain in the code.
- Removed `#define kPiezoPin 15` — explicitly noted as unused in its own comment.
- Removed `#define kAutorunFilename "autorun.bas"` and the commented-out `ENABLE_AUTORUN` / `ENABLE_EAUTORUN` defines — no `#ifdef` blocks reference either; autorun is now a runtime SETTINGS flag.
- Removed stale comment above the keyword enum about "selectively obliterate functionality".
- Removed inline Jurg Wullschleger attribution comment wrapping the unary-minus fix in `expr4()`.
- Removed `// copied from "List"` note in `esave:`.
- Removed SDL personal note from `filenameWord()`.
- Removed stale "pin 10 / change this to 53 on a mega" comments from `initSD()` — wrong for the 1284p and not useful.

### Comment / Typo Fixes

- Fixed `// Output the line */` in `printline()` — orphaned `*/` with no opening `/*`.
- Fixed `// Fnd the variable name` typo in `next:`.
- Removed wrong `// Get the pin number` comment from `rseed:` (it reads a seed value, not a pin).

### Help Page Corrections

- Removed `ASC("x")` — function is not implemented.
- Removed `PRINT TAB(n)` — `TAB()` is not implemented.
- Fixed `COLS / ROWS` → `SCRW() / SCRH()` — the correct function names.
- Fixed `PLOT` description from "8x8 pixel bitmap" to the actual range-based function-graphing syntax.

### Documentation

- **README.md**: removed PC build section; corrected `ENABLE_FILEIO` and `ENABLE_TONES` defaults to **on**; removed dead `ENABLE_AUTORUN` / `ENABLE_EAUTORUN` rows; fixed font note (runtime SETTINGS, not macro editing); fixed PRINT comma description; corrected error table (`ESC`, not `Ctrl+C`); added string variable reference and `DUMP` command.
- **CLAUDE.md**: updated version, feature defaults table, memory layout description (now includes `string_begin` / `arrays_top`), and free-bytes figure.

---

## v0.32 — 2026-04-28

### New Features

- **String variables `A$`–`Z$`** — 26 fixed-length string variables (32 chars each). Supports:
  - `LET A$ = "literal"` or `LET A$ = B$` (bare assignment also works: `A$ = ...`)
  - `PRINT A$` and mixed print lists: `PRINT "NAME: "; A$`
  - `INPUT A$` — reads a line of text, stored uppercase
  - `IF A$ = "YES" THEN ...` — all six relational operators (`=  <>  <  >  <=  >=`)
  - `LEN(A$)` — returns string length as integer
  - Strings persist across runs; `NEW` clears them. ~858 bytes carved from program space.
- **`SIN(d)` / `COS(d)`** — integer trigonometry. Argument in degrees (0–359), returns –127..127. Backed by a 91-entry quarter-wave PROGMEM lookup table.
- **SD card enabled** — `ENABLE_FILEIO` now on by default. `SAVE "name"` / `LOAD "name"` / `FILES` available when an SD card is present on pin 4.
- **Boot jingle** — the boot-beep setting now plays a C-major arpeggio (C4–E4–G4–C5–E5, ~630 ms) instead of a single tone.

---

## v0.31 — 2026-04-28

### New Features

- **`DUMP addr, count`** — hex dump of `count` bytes from program memory starting at byte offset `addr` (same addressing as `PEEK`). Output is 8 bytes per line in the format `AAAA: BB BB BB BB BB BB BB BB`. ESC aborts a long dump. Documented on the VARIABLES & I/O help page alongside PEEK/POKE.

---

## v0.30 — 2026-04-28

### New Features

- **Four new built-in demos** — demo library grows from 2 to 6 entries:
  - `RANDOM CIRCLES` — infinite random circles via `CIRCLE`; press any key to exit.
  - `RANDOM LINES` — infinite random lines filling the screen.
  - `SIERPINSKI` — Sierpinski triangle via the chaos game (5000 iterations, integer IFS).
  - `ODE TO JOY` — Beethoven's theme played with `TONEW`; loops until a key is pressed. Only compiled when `ENABLE_TONES` is defined; `NUM_DEMOS` adjusts automatically.

---

## v0.29 — 2026-04-28

### Bug Fixes

- **Block cursor row-wrap artefact** — `draw_rect` was writing to pixel x=208 which aliases byte 0 of the next framebuffer row, splitting the block across both edges of the screen. `cursor_draw` now wraps the visual position to `(0, next_line)` when `g_cur_x >= sw − FONT_W`, matching `shadow_advance` semantics — the cursor shows exactly where the next character will land. Applies to all three cursor styles.

### Improvements

- **All-uppercase output** — a single `if (c >= 'a' && c <= 'z') c -= 32` guard in `outchar()` enforces uppercase on every interpreter output path. Direct `TV.print` / `TV.printPGM` calls in menus, help pages, and the boot splash are uppercased via a new `tv_print_pgm_upper()` helper or by fixing string literals.
- **Splash subtitle centred** — `"1284 BASIC vX.XX"` (16 chars × 6 px = 96 px) was incorrectly inheriting the old 20-char cursor offset; corrected to x = 56.
- **Blank line before READY.** — `print_welcome_setup()` now emits a trailing `line_terminator()` so there is a visible gap between the info block and the `READY.` prompt.
- **Block cursor dimensions** — restored to `FONT_W − 1` × `FONT_H − 1` (exact character cell) now that the wrap fix eliminates the need for the earlier workaround width.

---

## v0.28 — 2026-04-27

### New Features

- **Cursor Style Setting** — `SETTINGS` menu now includes a Cursor option (UNDER / BLOCK / BAR). BLOCK renders a filled character-cell rectangle; BAR renders a left-edge vertical line; UNDER is the classic underscore (default). Persisted to EEPROM.

### Improvements

- **C64-style welcome screen** — boot text redesigned: title banner `**** AVR BASIC COMPUTER vX.XX ****`, author credits (Mike Field & Scott Lawrence), and memory/EEPROM totals. "READY." replaces "OK" at the interpreter prompt.
- **SETTINGS_MAGIC bumped to 0xBD** — cursor field added; existing EEPROM settings reset to defaults on first boot.
- **Load confirmation** — `ELOAD` and `LOAD` now print `N LINES LOADED` followed by `READY.` on success instead of silently returning to the prompt.
- **`NEW` now shows READY.** — clearing the program goes through `warmstart` so `READY.` is printed, consistent with all other state-changing commands.

---

## v0.27 — 2026-04-27

### New Features

- **Interactive Sprite System** — added a complete sprite engine:
  - `SDEF id, b0..b7` — define 8x8 bitmaps in RAM (up to 16 sprites).
  - `SPRITE id, x, y [, color]` — draw sprites with optional color/mode.
  - `SEDIT id` — interactive full-screen bitmap editor for rapid prototyping.
- **Runtime Settings Menu** — `SETTINGS` command opens a menu to adjust font, blink rate, auto-run, and display timing (H/V start) without re-flashing. Settings are persisted to internal EEPROM.
- **Built-in Demo Library** — `DEMOS` command allows loading and running pre-installed example programs (Lunar Lander, Bouncing Ball) from Flash.
- **On-device Help System** — `HELP` command provides a 6-page command reference and quick-start guide.
- **Keyboard Detection** — The system now reports whether a PS/2 keyboard was successfully detected during boot.

### Improvements

- **`DIM` array limits** — formalised support for up to 8 integer arrays, max 255 elements each.
- **`PLOT` command** — documented and refined integer-based function graphing.

## v0.26 — 2026-04-22

### Bug Fixes

- **Backspace guard was off by `sizeof(LINENUM)`** — `getln()` checked
  `txtpos == program_end` as the stop condition, but `txtpos` is initialised to
  `program_end + sizeof(LINENUM)`. This allowed two extra backspaces that visually
  erased the prompt character. Fixed to `program_end + sizeof(LINENUM)`.

### New Features

- **Modern PS/2 keyboard support** — added `ps2_host_send()`, a bit-bang host-to-
  keyboard transmitter that runs on the existing PB0 (CLK) / PD0 (DATA) pins before
  the UART library takes control. Called once in `setup()` with `0xF4` (Enable
  Scanning). Modern keyboards with a native PS/2 connector require this host command
  before they will transmit scan codes; vintage keyboards that send immediately are
  unaffected.

- **Backspace key translation** — added `kb_read()` wrapper around `keyboard.read()`.
  The PS2uartKeyboard library returns `0x7F` (DEL) for the backspace key; the
  interpreter expects `0x08` (CTRLH). `kb_read()` maps `0x7F → 0x08` and is used
  at all three `keyboard.read()` call sites.

- **Blinking cursor in `getln()`** — a `_` cursor blinks at 500 ms intervals while
  waiting for keyboard input. Implementation details:
  - `g_cur_x` / `g_cur_y` — file-scope shadow variables that mirror TVout's private
    `cursor_x` / `cursor_y`. Updated by `shadow_advance()` on every `outchar()` call,
    replicating TVout's `write()` logic (newline, carriage return, backspace, wrap).
  - `shadow_advance()` is also called explicitly after direct `TV.set_cursor()` uses
    in `CLS` and `LOCATE`, and seeded to `(0, FONT_H)` in `setup()` after the initial
    `TV.println(sentinel)` which bypasses `outchar()`.
  - The blink loop calls `TV.set_cursor(g_cur_x, g_cur_y)` + `TV.print('_'/'  ')` +
    `TV.set_cursor(g_cur_x, g_cur_y)` to draw and erase in place. Using `TV.set_cursor()`
    to reposition avoids TVout's `\b` side-effect (which moves left *and* erases),
    which would have immediately destroyed the cursor character.
  - Cursor position is read directly from `g_cur_x`/`g_cur_y` rather than computed
    from a linear formula, so it remains accurate across line wraps.

---

## v0.25 — 2026-04-21

### New Features

- **`WHILE expr` / `WEND`** — loop while the expression is non-zero.

  **How it works**: when `WHILE` evaluates true it pushes a `stack_while_frame`
  storing `current_line` and a pointer to the condition expression (saved *before*
  `expression()` advances `txtpos`). `WEND` walks the software stack, finds the
  frame, restores those pointers, re-evaluates the condition, and either re-enters
  the body (via `execnextline` from the WHILE line) or pops the frame and falls
  through past `WEND`. When `WHILE` evaluates false on first entry it scans forward
  line-by-line for the matching `WEND`, respecting nesting depth.

  ```basic
  10 X = 5
  20 WHILE X > 0
  30   PRINT X
  40   X = X - 1
  50 WEND
  ```

  Nested `WHILE`/`WEND` pairs are supported. `WEND` without a matching `WHILE`
  prints `How?`; an unmatched `WHILE` (no `WEND` found) also prints `How?`.

---

## v0.24 — 2026-04-21

### New Features

- **`ON x GOTO line1 [, line2 ...]`** — computed jump. Evaluates `x` and jumps to
  the nth line number in the list (1-based). Index 0 or greater than the list length
  falls through to the next program line.
- **`ON x GOSUB line1 [, line2 ...]`** — same but pushes a return address first,
  so `RETURN` comes back to the line after the `ON` statement.

  Example: `ON M GOTO 100, 200, 300` jumps to 100 if M=1, 200 if M=2, 300 if M=3.
  Replaces chains of `IF M=1 GOTO 100 : IF M=2 GOTO 200 ...`.

---

## v0.23 — 2026-04-21

### New Features

- **`CHR(n)`** — works in two contexts:
  - *In `PRINT`*: `PRINT CHR(65)` outputs the character `A` rather than the number 65.
    `PRINT "Hi";CHR(33)` outputs `Hi!`. The PRINT loop detects `CHR(` before the
    general expression path and routes through `outchar` instead of `printnum`.
  - *In expressions*: `CHR(n)` simply returns `n`, making code more readable —
    `IF INKEY() = CHR(32) THEN` is clearer than `IF INKEY() = 32 THEN`.

  `ASC()` is omitted — without string variables it would be a no-op, and `INKEY()`
  already returns character codes directly.

---

## v0.22 — 2026-04-21

### Robustness

- **`CTRLC` renamed to `KEY_ESC`** — the break-interrupt key has always been ESC
  (0x1B), not Ctrl+C (0x03). The define name now matches reality.

- **`LIST n1, n2` range** — `LIST 100, 200` lists only lines 100–200. `LIST 100`
  still lists from line 100 to the end. `LIST` alone lists everything. The optional
  end line number uses the same `testnum()` path as the start number; omitting it
  (or writing 0) lists to the end of the program.

- **`How?` now shows the line number** — when a `How?` error occurs during a running
  program, the offending line number is printed after the message (e.g. `How? 150`).
  `What?` already showed the full line via `printline()`; this brings `How?` to parity.

---

## v0.21 — 2026-04-21

### New Features

- **`PIXEL x, y [, c]`** — set a single pixel. Color: 0=off, 1=on (default), 2=invert.
- **`LINE x0, y0, x1, y1 [, c]`** — draw a line between two pixel coordinates.
- **`BOX x, y, w, h [, c]`** — draw a rectangle outline. `w`/`h` are width and height
  (not a second corner). Matches TVout's `draw_rect` convention.
- **`CIRCLE x, y, r [, c]`** — draw a circle by centre and radius.

  All four commands route to TVout's existing drawing methods (`set_pixel`,
  `draw_line`, `draw_rect`, `draw_circle`). The optional color argument defaults
  to 1 (white/on) when omitted. Color values follow TVout: 0=black, 1=white, 2=invert.

---

## v0.20 — 2026-04-21

### New Features

- **`IF … THEN … ELSE`** — THEN and ELSE are now fully supported on a single line.
  - `THEN` is optional but accepted: `IF A>0 THEN PRINT "Y"` and `IF A>0 PRINT "Y"` both work.
  - `THEN` followed by a line number is a conditional GOTO: `IF A>0 THEN 100`.
  - `ELSE` with a statement: `IF A>0 THEN PRINT "Y" ELSE PRINT "N"`.
  - `ELSE` with a line number: `IF A>0 THEN 100 ELSE 200`.
  - `ELSE` is a proper keyword; when the true branch runs, hitting `ELSE` during
    `run_next_statement` automatically skips to the next program line.
  - The false-branch scanner skips quoted strings so `"ELSE"` inside a string is safe.

---

## v0.19 — 2026-04-21

### New Features

- **`AND` / `OR` logical operators** — `IF A>0 AND B<10 THEN ...` now works.
  Added `logop_tab` (PROGMEM) and a new `expression()` top-level that wraps the
  renamed `expr_relop()`. Precedence: OR/AND < relational < arithmetic.
  Both operands are always evaluated (no short-circuit).

- **`INKEY()` function** — non-blocking keyboard read. Returns the ASCII code of
  the next pending key, or 0 if no key is waiting. Accepts optional empty parens:
  `K = INKEY()` or `K = INKEY`. Enables game-style polling loops.

- **`MILLIS()` function** — returns the lower 16 bits of `millis()` as a signed
  integer (rolls over every ~32 s when positive). Use differences for timing:
  `IF MILLIS()-T > 500 THEN ...`. Also accepts optional empty parens.

### Internal

- **`pending_key` lookahead buffer** — a single `static int` (−1 = empty) now
  mediates all keyboard reads. `breakcheck()`, `INKEY()`, and `inchar()` all route
  through it, so a keypress is never silently consumed by the break-check loop
  before `INKEY` can see it.

---

## v0.18 — 2026-04-20

### Bug Fixes

- **Stack overflow check was backwards** — both `forloop:` and `gosub:` used
  `sp1 + sizeof(frame) < stack_limit` to guard against overflow. Because the software
  stack grows *downward*, this condition can never be true while the stack is valid,
  meaning `Sorry!` was never printed and overflows silently corrupted program memory.
  Fixed to `sp1 - sizeof(frame) < stack_limit`.

### Improvements

- **`printnum`/`printUnum` no longer use the BASIC runtime stack** — digit reversal
  previously used `pushb`/`popb` on `sp1`, coupling I/O to interpreter state. Replaced
  with a small local `char` buffer. `pushb` and `popb` were then unused and removed.

- **`kRamSize` magic number documented** — the hardcoded `8803` is now named
  `kRamStaticUsage` with a comment explaining what it represents, how it was measured,
  and how to re-measure it after adding a library.

- **Removed dead desktop/DUE portability scaffolding** — `FORCE_DESKTOP`, the
  `#ifndef RAMEND` DUE hack, the `#ifndef ARDUINO` desktop code paths (stdio, srand,
  putchar, getchar, `__CONIO__`), and the `#ifndef boolean`/`byte`/`PROGMEM`/
  `pgm_read_byte` fallback stubs were all dead code for this dedicated AVR hardware
  project. Removed entirely.

- **All `#ifdef ARDUINO` guards removed** — every occurrence was either wrapping
  `#ifdef ENABLE_EEPROM` (making the outer guard redundant) or guarding an `#else`
  branch with dead desktop stub code. All 16 occurrences removed; the `#else` stubs
  (putchar, srand, rand, goto unimplemented, conio) were deleted with them.

- **Feature flags simplified** — replaced the confusing `#undef`/commented-`#define`
  pairs with single commented `#define` lines. To enable a feature, uncomment one line.

- **`inchar()` and `outchar()` cleaned up** — removed nested `#ifdef ARDUINO` inside
  `#ifdef ENABLE_EEPROM`, collapsed the busy-wait loop in the serial case to a cleaner
  `while(!keyboard.available()) {}` form, and restructured `outchar` with early returns
  instead of chained if/else.

---

## v0.17 — 2026-04-20

### Dead Code Removal

- Removed `char eliminateCompileErrors = 1` — declared but never referenced.
- Removed `//include "stdafx.h"` — stale Windows/Visual C++ comment.
- Removed `ECHO_CHARS` define — defined but never referenced anywhere in the file.
- Removed `SQUOTE` and `DQUOTE` defines — only appeared in a commented-out line
  in `filenameWord()`; removed that comment too.
- Removed `CTRLS` and `CTRLX` defines — never referenced.
- Removed `kConsoleBaud` define — Serial is not used in this TVout+PS2 configuration.
- Removed `LF` define — identical to `NL` (`'\n'` = 0x0a); two uses replaced with `NL`.
- Removed three commented-out `Serial1` blocks in `breakcheck()`, `inchar()`, and
  `outchar()` — stale remnant of an older dual-serial design.

### Bug Fix

- `BELL` was defined as `'\b'` (backspace, 0x08) instead of `'\a'` (bell, 0x07).
  As-is, buffer-full events in `getln()` sent a backspace to TVout, which could
  visibly corrupt the display. Fixed to `'\a'`.

---

## v0.16 — 2026-04-20

### Bug Fixes

- **`INPUT` was a stub** — the command always assigned `99` to the variable regardless of
  what the user typed. It now shows a `?` prompt, reads a line from the keyboard, parses
  it as an expression, and assigns the result. Also supports an optional prompt string:
  `INPUT "Value: "; A` or `INPUT "Value: ", A`.

- **`POKE` never wrote to memory** — the address and value were both parsed correctly but
  `*address = value` was never executed. The write is now performed.

- **`getln` backspace added a spurious newline** — the backspace handler called
  `printmsg(backspacemsg)` which appends a newline. Changed to `printmsgNoNL`.

- **`FOR` loop rejected multi-statement lines** — the frame was only pushed when `txtpos`
  pointed at `NL`. A `FOR` on a line with further statements separated by `:` would fall
  through to `qhow`. Fixed by also accepting `:` in that check.

### New Features

- **`CLS`** — clears the TV screen (`TV.clear_screen()`).

- **`LOCATE row, col`** — positions the text cursor at a character-grid position
  (0-indexed). Coordinates are multiplied by the font dimensions (6×8) before being
  passed to `TV.set_cursor()`. Example: `LOCATE 0, 0` homes the cursor.

- **`PRINT` semicolon separator** — `;` now works between items to concatenate output
  with no separator, in addition to its existing role suppressing the trailing newline at
  end of line. Example: `PRINT A; " and "; B`.

- **`%` MOD operator** — integer modulo in expressions. Example: `LET A = 17 % 5`.
  Division-by-zero sets `expression_error` consistently with `/`.

- **`SQR(n)`** — integer square root. Returns `How?` if `n` is negative.

- **`SGN(n)`** — sign function. Returns `-1`, `0`, or `1`.

### Code Quality

- All `use_ecard == true` / `use_ecard == false` comparisons replaced with idiomatic
  `use_ecard` / `!use_ecard` throughout.

- `elist:` and `eformat:` rewritten to eliminate duplicated internal/external EEPROM
  branches; each now has a single loop driven by a computed `max` value.

- `mem:` EEPROM reporting section similarly deduplicated.

- `setup()` EEPROM card detection simplified from an if/else if chain to a single
  assignment: `use_ecard = (digitalRead(9) == HIGH)`.

- Fixed comment typo on the EEPROM enable block ("1keyboardyte" → "1KB").

---

## v0.15 — 2014-08-13

- Support for external EEPROM (25LC640) added — used for storing programs.
  Requires the SPIEEPROM library. SPI pins may not be usable for GPIO while
  the library is active.

---

## v0.14 — 2014-04-19

- TVout and PS2uartKeyboard libraries added.

---

## v0.13 — 2013-03-04

- Support for Arduino 1.5 (`SPI.h` included, additional changes for DUE support).

---

## v0.12 — 2013-03-01

- EEPROM load and save routines added: `EFORMAT`, `ELIST`, `ELOAD`, `ESAVE`, `ECHAIN`.
- Added `EAUTORUN` option — chains to EEPROM-saved program on startup.
- Bugfixes to build on non-Arduino systems (`PROGMEM` `#define` workaround).
- Cleaned up `#define` options for `TONE`.

---

## v0.11 — 2013-02-20

- All display strings and tables moved to `PROGMEM` to save flash.
- Removed second serial input.
- Removed explicit `pinMode` calls — `DWRITE`/`AWRITE`/`DREAD`/`AREAD` autoconfigure pins.
- Beginnings of EEPROM functionality (NEW, LOAD, SAVE, LIST).

---

## v0.10 — 2012-10-15

- Added `kAutoConf` — eliminates the `PINMODE` statement.
  `DWRITE`, `DREAD`, `AWRITE`, `AREAD` now set pin mode automatically.

---

## v0.09 — 2012-10-12

- Fixed directory listings — `FILES` now always works (bug in the SD library).
- Fixed file size printouts (`printUnum` added for unsigned numbers).
- Definable baud rate for slow-connection throttling (`kConsoleBaud`).

---

## v0.08 — 2012-10-02

- Tone generation through piezo added: `TONE`, `TONEW`, `NOTONE`.

---

## v0.07 — 2012-09-30

- Autorun build-time configuration feature added.

---

## v0.06 — 2012-09-27

- Added optional second serial input for an external keyboard.

---

## v0.05 — 2012-09-21

- `CHAIN` — load and run a second file.
- `RND`, `RSEED` — random number support.
- Added `!=` as synonym for `<>`.
- Added `END` as synonym for `STOP`.

---

## v0.04 — 2012-09-20

- `DELAY ms` command.
- `PINMODE <pin>, INPUT|OUTPUT` command.
- `DWRITE <pin>, HIGH|LOW` and `AWRITE <pin>, [0..255]` commands.
- Fixed SAVE appending to existing files instead of overwriting.
- Beginnings of desktop command-line build (incomplete).

---

## v0.03 — 2012-09-19

- Integrated Jurg Wullschleger whitespace and unary-minus fix.
- Project renamed from "Tiny Basic in C" to "TinyBasic Plus".
- Now available on GitHub.

---

## v0.02b — 2012-09-17  *(Scott Lawrence)*

- Improved `FILES` listings.

---

## v0.02a — 2012-09-17  *(Scott Lawrence)*

- Support for SD library.
- Added `SAVE`, `FILES`, `LOAD` (redirects I/O).
- Added `MEM`, `?` as alias for `PRINT`.
