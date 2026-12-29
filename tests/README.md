# Interpreter tests

These tests run the real sketch on a PC. `host/join.py` joins its `.ino` files into one with prototypes, as the Arduino tools do; the other files in `host/` stand in for the hardware: screen, keyboard, EEPROM and SD card.

You need Python 3 and `g++` (on Windows, MSYS2 mingw64; it is found automatically in `C:\msys64`).

```sh
python tests/run.py                # build and run all tests (a few seconds)
python tests/run.py string         # only tests with "string" in the name
python tests/run.py --fuzz 25      # also run random programs for 25 seconds
```

A failing test prints the end of the simulated screen. The fuzzer looks for hangs, crashes and drawing outside the screen, and saves an example of each to `tests/build/`.

## Adding a test

Add a line to `cases.py`:

```python
t('name', 'what is typed', 'text that must appear', 'text that must not appear')
```

Lines are typed one at a time, each followed by Enter. Special lines:

| Line | Effect |
|---|---|
| `@esc` | press ESC |
| `@up`, `@down`, `@enter`, `@tab`, `@pgup`, `@pgdn` | press that key |
| `@left 3`, `@right 3`, `@bs 3` | press an arrow or Backspace 3 times |
| `@key x` | press keys without Enter |
| `@wait` | type nothing for a while (on the emulator, `@wait 500` waits 500 ms) |
| `@sd NAME text` | put a file on the SD card (`\n` for a new line) |

With `env=SCREEN` as the last argument, the final screen contents are added after `<SCREEN>`, for checking layout. With `env={'RTC': '2026-12-29T10:00:00'}` (`CLK` in `cases.py`) the rig has the Rev 2 clock chip, starting at that time; without it there is none. The rig's time moves on a millisecond each time the sketch asks for it, so it runs fast: check the date and the hour, not the seconds.

## What this does not test

The PC uses 32-bit `int` and has plenty of memory, so 16-bit overflow and low stack space can behave differently on the ATmega. Video timing, the keyboard, sound and real SD cards can only be checked on the machine itself.
