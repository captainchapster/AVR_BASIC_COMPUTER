# Changelog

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
