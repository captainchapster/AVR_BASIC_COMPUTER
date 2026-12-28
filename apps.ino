// apps.ino - the apps built into the firmware: WORDPRO and SHEET.
//
// The Arduino tools join this file onto the end of AVR_BASIC_COMPUTER.ino, so
// it uses the interpreter's screen, keyboard and EEPROM routines directly.
// The apps keep all their text in flash and add no global variables, so
// they cost no RAM. While one runs, its document fills the free BASIC memory
// (between the program and the arrays); the BASIC program itself is kept.
// Documents are saved in EEPROM slots in the EWRITE format (EE_DATA_MARK, a
// 2-byte length, then the data), so ELIST, ESLOT() and ELEN() see them as data.

#define APP_COLS   (TV.hres() / FONT_W)
#define APP_ROWS   (TV.vres() / FONT_H)
#define APP_NONE   0xFFFF
#define APP_ENTER  0x0D
#define APP_DOWN   0x0A
#define APP_BS     0x08

// ---- Screen and keyboard ---------------------------------------------------

static void app_putc(uint8_t col, uint8_t row, unsigned char c)
{
  if(c >= 'a' && c <= 'z') c -= 32;
  if(c < 32 || c > 126) c = ' ';
  TV.print_char(col * FONT_W, row * FONT_H, c);   // draws the whole cell, background too
}

// Fill w character cells from col,row with colour c (BLACK, or INVERT to swap
// black and white), a row of pixels at a time: much faster than characters.
static void app_fill(uint8_t col, uint8_t row, uint8_t w, uint8_t c)
{
  uint16_t x0 = col * FONT_W, x1 = x0 + w * FONT_W;
  for(uint8_t y = row * FONT_H; y < (row + 1) * FONT_H; y++) TV.draw_row(y, x0, x1, c);
}

// Print PROGMEM text at col,row and return the column after it.
static uint8_t app_text(uint8_t col, uint8_t row, const char *p)
{
  char c;
  while((c = pgm_read_byte(p++))) app_putc(col++, row, c);
  return col;
}

static uint8_t app_num(uint8_t col, uint8_t row, long n)
{
  char b[12];
  uint8_t i = 0;
  if(n < 0) { app_putc(col++, row, '-'); n = -n; }
  do { b[i++] = '0' + n % 10; n /= 10; } while(n);
  while(i) app_putc(col++, row, b[--i]);
  return col;
}

// Clear the rest of the row from col.
static void app_blank(uint8_t col, uint8_t row)
{
  if(col < APP_COLS) app_fill(col, row, APP_COLS - col, BLACK);
}

// Invert w character cells from col,row: a bar, or the cursor.
static void app_invert(uint8_t col, uint8_t row, uint8_t w)
{
  app_fill(col, row, w, INVERT);
}

static bool app_key_waiting(void)
{
  return kq_count || esc_pending || keyboard.available();
}

// The next key: from the queue BASIC fills while it runs, or the keyboard.
static int app_key(void)
{
  int k;
  do {
    while(!app_key_waiting()) snd_check();
    if(esc_pending) { esc_pending = false; return KEY_ESC; }
    k = kq_count ? kq_pop() : kb_read();
  } while(k <= 0);
  return k;
}

// The title bar on row 0, inverted.
static void app_title(const char *name)
{
  app_putc(0, 0, ' ');
  app_blank(app_text(1, 0, name), 0);
  app_invert(0, 0, APP_COLS);
}

// A message on the bottom row; waits for a key and returns it in capitals.
static int app_ask(const char *msg)
{
  uint8_t r = APP_ROWS - 1;
  app_blank(app_text(0, r, msg), r);
  int k = app_key();
  if(k >= 'a' && k <= 'z') k -= 32;
  return k;
}

static bool app_yes(const char *msg)
{
  return app_ask(msg) == 'Y';
}

#ifdef ENABLE_EEPROM
// Which slot to use: asked only when the EEPROM is split into several.
// Returns -1 if Esc or a slot that doesn't exist was pressed.
static int app_slot(void)
{
  if(!refresh_ecard()) { app_ask(PSTR("NO MEMORY CARD")); return -1; }
  uint8_t sc = ee_slot_count();
  if(sc == 1) return 0;
  uint8_t r = APP_ROWS - 1;
  uint8_t c = app_text(0, r, PSTR("SLOT 0-"));
  c = app_num(c, r, sc - 1);
  app_blank(app_text(c, r, PSTR("? ")), r);
  int k = app_key();
  if(k < '0' || k >= '0' + sc) return -1;
  return k - '0';
}

// Base address of the slot, and the room in it for data after the 6-byte header.
static long app_slot_base(int slot, int *room)
{
  int ss = ee_slot_size(ee_slot_count());
  *room = ss - 6;
  return (long)slot * ss;
}

// True if the slot holds this app's data: the EWRITE header, then the 3-byte magic.
static bool app_slot_is(long base, const char *magic, uint16_t *len)
{
  if(ee_read(base) != EE_DATA_MARK) return false;
  for(uint8_t i = 0; i < 3; i++)
    if(ee_read(base + 3 + i) != pgm_read_byte(magic + i)) return false;
  *len = ee_read(base + 1) + 256 * ee_read(base + 2) - 3;
  return true;
}

// Start a save of n bytes of data: asks before replacing something else.
// Returns the address to write the data at, or -1 if it is not saved.
static long app_save_begin(const char *magic, uint16_t n)
{
  int slot = app_slot();
  if(slot < 0) return -1;
  int room;
  long base = app_slot_base(slot, &room);
  uint16_t len;
  if(n > (uint16_t)room) {
    uint8_t r = APP_ROWS - 1, c = app_text(0, r, PSTR("TOO BIG: "));
    c = app_num(c, r, n);
    c = app_text(c, r, PSTR(" OF "));
    c = app_num(c, r, room);
    app_blank(app_text(c, r, PSTR(" BYTES")), r);
    app_key();
    return -1;
  }
  uint8_t first = ee_read(base);
  if(first != 0x00 && first != 0xFF && !app_slot_is(base, magic, &len)) {
    if(!app_yes(first == EE_DATA_MARK ? PSTR("SLOT HOLDS OTHER DATA. REPLACE? Y/N")
                                      : PSTR("SLOT HOLDS A PROGRAM. REPLACE? Y/N")))
      return -1;
  }
  unsigned char head[6] = { EE_DATA_MARK, (unsigned char)((n + 3) & 0xFF), (unsigned char)((n + 3) >> 8),
                            pgm_read_byte(magic), pgm_read_byte(magic + 1), pgm_read_byte(magic + 2) };
  ee_write_block(base, head, 6);
  return base + 6;
}

// After saving: false, with a message, if the card was pulled out on the way.
static bool app_save_ok(void)
{
  if(!ee_failed()) return true;
  app_ask(PSTR("NO MEMORY CARD. NOT SAVED"));
  return false;
}

// Find this app's data in a slot the user picks. Returns its address, or -1.
static long app_load_begin(const char *magic, const char *none, uint16_t *len)
{
  int slot = app_slot();
  if(slot < 0) return -1;
  int room;
  long base = app_slot_base(slot, &room);
  if(!app_slot_is(base, magic, len)) { app_ask(none); return -1; }
  return base + 6;
}
#endif

// The free BASIC memory, for the app's document. Leaves the program and arrays alone.
static unsigned char *app_memory(uint16_t *cap)
{
  *cap = arrays_top - program_end - 2;
  return program_end;
}

// ---- WORDPRO ---------------------------------------------------------------
// The document is plain text with '\n' at the end of each paragraph. Lines are
// wrapped to the screen as it is drawn, so wrapping never changes the text.

struct wp_t {
  unsigned char *buf;
  uint16_t len, cap;     // characters in the document, and the most it can hold
  uint16_t cur;          // the cursor, as an offset into buf
  uint16_t top;          // where the top line of the screen starts
  uint8_t cols, rows;    // the text area: rows 1 to rows of the screen
  bool dirty;            // changed since it was saved or loaded
  uint8_t cur_r, cur_c;  // where the cursor is drawn; cur_r 0xFF if it isn't
  uint16_t start[40];    // where each row on screen starts; APP_NONE below the end
};

static const char wp_magic[] PROGMEM = "WP1";

// Lay out the screen line that starts at s. *n characters of it are shown, and
// *soft says it was wrapped (rather than ended by Enter or the end of the text).
// Returns where the next line starts, or APP_NONE if this is the last line.
static uint16_t wp_line(const wp_t *w, uint16_t s, uint8_t *n, bool *soft)
{
  uint16_t i = s, sp = APP_NONE;
  *soft = false;
  while(1) {
    if(i < w->len && w->buf[i] == '\n') { *n = i - s; return i + 1; }
    if(i - s == w->cols) break;
    if(i == w->len) { *n = i - s; return APP_NONE; }
    if(w->buf[i] == ' ') sp = i;
    i++;
  }
  *soft = true;                                                      // the line is full
  if(i < w->len && w->buf[i] == ' ') { *n = w->cols; return i + 1; } // the space is hidden
  if(sp != APP_NONE) { *n = sp + 1 - s; return sp + 1; }            // break after the last space
  *n = w->cols;                                                      // one long word: cut it
  return i;
}

// The start of the screen line that holds offset pos.
static uint16_t wp_line_of(const wp_t *w, uint16_t pos)
{
  uint16_t s = pos;
  while(s > 0 && w->buf[s - 1] != '\n') s--;
  while(1) {
    uint8_t n; bool soft;
    uint16_t next = wp_line(w, s, &n, &soft);
    if(next == APP_NONE || next > pos) return s;
    s = next;
  }
}

static void wp_layout(wp_t *w)
{
  uint16_t s = w->top;
  for(uint8_t r = 0; r <= w->rows; r++) {
    w->start[r] = s;
    if(s != APP_NONE) { uint8_t n; bool soft; s = wp_line(w, s, &n, &soft); }
  }
}

// The cursor's row and column on screen; false if it is not on the screen.
static bool wp_where(const wp_t *w, uint8_t *row, uint8_t *col)
{
  for(uint8_t r = 0; r < w->rows; r++) {
    uint16_t s = w->start[r], next = w->start[r + 1];
    if(s == APP_NONE) return false;
    if(w->cur >= s && (next == APP_NONE || w->cur < next)) {
      uint16_t c = w->cur - s;
      *row = r;
      *col = c < w->cols ? c : w->cols - 1;
      return true;
    }
  }
  return false;
}

static void wp_cursor_show(wp_t *w)
{
  if(wp_where(w, &w->cur_r, &w->cur_c)) app_invert(w->cur_c, w->cur_r + 1, 1);
  else w->cur_r = 0xFF;
}

static void wp_cursor_hide(wp_t *w)
{
  if(w->cur_r != 0xFF) app_invert(w->cur_c, w->cur_r + 1, 1);
  w->cur_r = 0xFF;
}

static void wp_draw_row(const wp_t *w, uint8_t r)
{
  uint8_t c = 0;
  uint16_t s = w->start[r];
  if(s != APP_NONE) {
    uint8_t n; bool soft;
    wp_line(w, s, &n, &soft);
    for(; c < n && c < w->cols; c++) app_putc(c, r + 1, w->buf[s + c]);
  }
  app_blank(c, r + 1);
}

// Scroll so the cursor is on screen, and redraw the rows that have changed.
// Nothing before offset lo has changed; the text from offset same on is the
// text that was there before, moved by delta (same is APP_NONE if unknown).
static void wp_show(wp_t *w, uint16_t lo, uint16_t same, int delta)
{
  uint16_t old[40];
  memcpy(old, w->start, sizeof(old));
  if(w->cur < w->top) w->top = wp_line_of(w, w->cur);
  wp_layout(w);
  uint8_t r, c;
  while(!wp_where(w, &r, &c) && w->start[1] != APP_NONE) {
    w->top = w->start[1];
    wp_layout(w);
  }
  // Scrolled by one line: move the whole screen rather than drawing every row
  // again, then draw the title and the one new row.
  if(old[0] != APP_NONE - 1 && w->rows > 1) {
    if(w->start[0] == old[1] && old[1] < lo) {           // down: the screen moves up
      TV.shift(FONT_H, UP);
      memmove(old, old + 1, w->rows * sizeof(old[0]));
      old[w->rows - 1] = APP_NONE - 1;                     // where the status line was
      app_title(PSTR("WORDPRO"));
    } else if(w->start[1] == old[0] && old[0] < lo) {    // up: the screen moves down
      TV.shift(FONT_H, DOWN);
      memmove(old + 1, old, (w->rows - 1) * sizeof(old[0]));
      old[0] = APP_NONE - 1;                               // where the title was
      app_title(PSTR("WORDPRO"));
    }
  }
  for(r = 0; r < w->rows; r++) {
    uint16_t s = w->start[r], o = old[r];
    // Each row depends only on the text from its start to at most cols+1 after.
    // A row above the change is untouched...
    if(s == o && s != APP_NONE && (uint32_t)s + w->cols + 1 < lo) continue;
    // ...and a row that starts at the same text as before, below the change,
    // is unchanged, and so is everything below it.
    if(s == APP_NONE && o == APP_NONE) break;
    if(s != APP_NONE && o != APP_NONE && same != APP_NONE && s >= same && (uint16_t)(o + delta) == s) break;
    wp_draw_row(w, r);
  }
  // Status line: free bytes, and * if not saved
  uint8_t sr = w->rows + 1;
  c = app_text(0, sr, PSTR("ESC:MENU  "));
  c = app_num(c, sr, w->cap - w->len);
  c = app_text(c, sr, PSTR(" FREE "));
  app_putc(c++, sr, w->dirty ? '*' : ' ');
  app_blank(c, sr);
}

static void wp_redraw_all(wp_t *w)
{
  for(uint8_t r = 0; r <= w->rows; r++) w->start[r] = APP_NONE - 1;   // matches nothing
  wp_show(w, 0, APP_NONE, 0);
}

// Move the cursor up or down a line, keeping its column where it can.
static void wp_updown(wp_t *w, bool down)
{
  uint16_t s = wp_line_of(w, w->cur), col = w->cur - s;
  uint8_t n; bool soft;
  if(down) {
    s = wp_line(w, s, &n, &soft);
    if(s == APP_NONE) { w->cur = w->len; return; }
  } else {
    if(s == 0) { w->cur = 0; return; }
    s = wp_line_of(w, s - 1);
  }
  wp_line(w, s, &n, &soft);
  uint8_t most = (soft && n) ? n - 1 : n;
  w->cur = s + (col < most ? col : most);
}

static void wp_insert(wp_t *w, unsigned char c)
{
  if(w->len >= w->cap) {
#ifdef ENABLE_TONES
    snd_on(220, 80);
#endif
    return;
  }
  memmove(w->buf + w->cur + 1, w->buf + w->cur, w->len - w->cur);
  w->buf[w->cur++] = c;
  w->len++;
  w->dirty = true;
}

static void wp_words(wp_t *w)
{
  uint16_t words = 0;
  bool in = false;
  for(uint16_t i = 0; i < w->len; i++) {
    bool letter = w->buf[i] != ' ' && w->buf[i] != '\n';
    if(letter && !in) words++;
    in = letter;
  }
  uint8_t r = APP_ROWS - 1, c = app_num(0, r, words);
  c = app_text(c, r, PSTR(" WORDS, "));
  c = app_num(c, r, w->len);
  app_blank(app_text(c, r, PSTR(" CHARACTERS")), r);
  app_key();
}

// The menu. Returns true to leave WORDPRO.
static bool wp_menu(wp_t *w)
{
  int k = app_ask(PSTR("S:SAVE L:LOAD N:NEW W:WORDS Q:QUIT"));
  if((k == 'Q' || k == 'N' || k == 'L') && w->dirty && !app_yes(PSTR("NOT SAVED. ARE YOU SURE? Y/N")))
    return false;
  if(k == 'Q') return true;
  if(k == 'N') { w->len = w->cur = w->top = 0; w->dirty = false; }
  if(k == 'W') wp_words(w);
#ifdef ENABLE_EEPROM
  if(k == 'S') {
    long a = app_save_begin(wp_magic, w->len);
    if(a >= 0) {
      ee_write_block(a, w->buf, w->len);
      if(app_save_ok()) w->dirty = false;
    }
  }
  if(k == 'L') {
    uint16_t n;
    long a = app_load_begin(wp_magic, PSTR("NO DOCUMENT THERE"), &n);
    if(a >= 0) {
      if(n > w->cap) app_ask(PSTR("TOO BIG FOR THE FREE MEMORY"));
      else {
        for(uint16_t i = 0; i < n; i++) w->buf[i] = ee_read(a + i);
        w->len = n; w->cur = w->top = 0; w->dirty = false;
      }
    }
  }
#endif
  return false;
}

// Returns false if there isn't enough free memory to start.
static bool app_wordpro(void)
{
  wp_t w;
  w.buf = app_memory(&w.cap);
  if(w.cap < 256) return false;
  w.len = w.cur = w.top = 0;
  w.dirty = false;
  w.cols = APP_COLS;
  w.rows = APP_ROWS - 2;
  if(w.rows > 39) w.rows = 39;

  w.cur_r = 0xFF;

  TV.clear_screen();
  app_title(PSTR("WORDPRO"));
  wp_redraw_all(&w);
  wp_cursor_show(&w);
  // What changed since the screen was last drawn: see wp_show
  uint16_t lo = APP_NONE, same = APP_NONE;
  int delta = 0;
  uint8_t edits = 0;
  while(1) {
    int k = app_key();
    wp_cursor_hide(&w);
    uint16_t at = w.cur, before = w.len;
    if(k == KEY_ESC) {
      if(wp_menu(&w)) return true;
      app_title(PSTR("WORDPRO"));
      wp_redraw_all(&w);
      wp_cursor_show(&w);
      lo = same = APP_NONE; delta = 0; edits = 0;
      continue;
    }
    else if(k == KEY_LEFT)  { if(w.cur) w.cur--; }
    else if(k == KEY_RIGHT) { if(w.cur < w.len) w.cur++; }
    else if(k == KEY_UP)    wp_updown(&w, false);
    else if(k == APP_DOWN)  wp_updown(&w, true);
    else if(k == PS2_PAGEUP || k == PS2_PAGEDOWN)
      for(uint8_t i = 1; i < w.rows; i++) wp_updown(&w, k == PS2_PAGEDOWN);
    else if(k == APP_BS) {
      if(w.cur) {
        w.cur--;
        memmove(w.buf + w.cur, w.buf + w.cur + 1, w.len - w.cur - 1);
        w.len--;
        w.dirty = true;
      }
    }
    else if(k == APP_ENTER) wp_insert(&w, '\n');
    else if(k == TAB) {
      for(uint8_t i = 4 - (w.cur - wp_line_of(&w, w.cur)) % 4; i; i--) wp_insert(&w, ' ');
    }
    else if(k >= 32 && k < 127) wp_insert(&w, k);

    if(w.len != before) {                 // the text changed at offset w.cur or at
      uint16_t p = w.cur < at ? w.cur : at;
      if(p < lo) lo = p;
      same = w.cur; delta = (int)w.len - (int)before;
      edits++;
    }
    // Typing faster than the screen is drawn: deal with the next key first
    if(app_key_waiting()) continue;
    wp_show(&w, lo, edits > 1 ? APP_NONE : same, delta);
    wp_cursor_show(&w);
    lo = same = APP_NONE; delta = 0; edits = 0;
  }
}

// ---- SHEET -----------------------------------------------------------------
// Cells A1 to Z99. Each cell that isn't empty is a record in the free memory,
// sorted by row and then column, so empty cells take no room:
//   [column 0-25] [row 0-98] [kind] [text length] [value, 4 bytes] [text as typed]
// Values are fixed point in hundredths (1.5 is held as 150), so sums of money
// come out exact. Formulas are worked out in passes over the sheet, rather
// than by following references recursively, so they need little stack.

#define SH_NUM     0
#define SH_LABEL   1
#define SH_FORMULA 2
#define SH_ERR     0x80      // added to the kind when a formula can't be worked out
#define SH_BAD     0xFF      // starts with = but isn't a formula
#define SH_HEAD    8
#define SH_W       7         // characters per column on screen
#define SH_NCOLS   26
#define SH_NROWS   99
#define SH_TEXT    30        // the longest entry
#define SH_BIG     2147483647LL

struct sh_t {
  unsigned char *buf;
  uint16_t len, cap;
  uint8_t cx, cy;            // the selected cell
  uint8_t vx, vy;            // the cell at the top left of the screen
  uint8_t vcols, vrows;      // how many columns and rows fit on screen
  bool dirty;
  bool lit;                  // the selected cell is shown inverted
};

// A formula being worked out. err: 0 fine, 1 no value (divide by zero, too big,
// or it uses a cell with an error), 2 not a formula.
struct sh_expr {
  sh_t *sh;
  const unsigned char *p, *end;
  uint8_t err, depth;
};

static const char sh_magic[] PROGMEM = "SH1";
static const char sh_funcs[] PROGMEM = "SUMAVGMINMAX";

static long sh_get(const unsigned char *rec)
{
  int32_t v;   // the 4 bytes stored; a long is 8 bytes on 64-bit Linux
  memcpy(&v, rec + 4, 4);
  return v;
}

static unsigned char *sh_find(sh_t *s, uint8_t c, uint8_t r)
{
  for(unsigned char *p = s->buf; p < s->buf + s->len; p += SH_HEAD + p[3])
    if(p[0] == c && p[1] == r) return p;
  return NULL;
}

// Store a cell, replacing what was there; n = 0 empties it. False if out of memory.
static bool sh_set(sh_t *s, uint8_t c, uint8_t r, const unsigned char *text, uint8_t n, uint8_t kind, long v)
{
  unsigned char *old = sh_find(s, c, r);
  uint16_t old_size = old ? SH_HEAD + old[3] : 0;
  if(n && s->len - old_size + SH_HEAD + n > s->cap) return false;
  if(old) {
    memmove(old, old + old_size, s->buf + s->len - (old + old_size));
    s->len -= old_size;
  }
  if(!n) return true;
  unsigned char *p = s->buf;
  while(p < s->buf + s->len && (p[1] < r || (p[1] == r && p[0] < c))) p += SH_HEAD + p[3];
  memmove(p + SH_HEAD + n, p, s->buf + s->len - p);
  p[0] = c; p[1] = r; p[2] = kind; p[3] = n;
  memcpy(p + 4, &v, 4);
  memcpy(p + SH_HEAD, text, n);
  s->len += SH_HEAD + n;
  return true;
}

static uint8_t sh_peek(sh_expr *e)
{
  while(e->p < e->end && *e->p == ' ') e->p++;
  return e->p < e->end ? *e->p : 0;
}

static bool sh_digit(sh_expr *e)
{
  return e->p < e->end && *e->p >= '0' && *e->p <= '9';
}

// A number such as 12, 12.5 or .25, in hundredths
static long sh_number(sh_expr *e)
{
  long v = 0;
  uint8_t digits = 0;
  while(sh_digit(e)) {
    if(v > 2147483L) e->err = 1;
    else v = v * 10 + (*e->p - '0');
    e->p++; digits++;
  }
  if(v > 21474836L) { e->err = 1; v = 0; }
  v *= 100;
  if(e->p < e->end && *e->p == '.') {
    e->p++;
    for(uint8_t k = 0; sh_digit(e); k++, digits++, e->p++)
      if(k < 2) v += (*e->p - '0') * (k ? 1 : 10);
  }
  if(!digits) e->err = 2;
  return v;
}

// A cell name such as B12
static bool sh_ref(sh_expr *e, uint8_t *c, uint8_t *r)
{
  if(sh_peek(e) < 'A' || *e->p > 'Z') return false;
  *c = *e->p++ - 'A';
  uint8_t n = 0, d = 0;
  while(sh_digit(e) && d < 2) { n = n * 10 + (*e->p++ - '0'); d++; }
  if(!d || n == 0 || sh_digit(e)) return false;
  *r = n - 1;
  return true;
}

static long sh_expression(sh_expr *e);

// n / d, rounded to the nearest whole number
static long long sh_div(long long n, long long d)
{
  if(d < 0) { n = -n; d = -d; }
  return n >= 0 ? (n + d / 2) / d : -((-n + d / 2) / d);
}

// SUM, AVG, MIN or MAX of a range such as (A1:B5)
static long sh_range(sh_expr *e, uint8_t f)
{
  uint8_t c1, r1, c2, r2;
  if(sh_peek(e) != '(') { e->err = 2; return 0; }
  e->p++;
  if(!sh_ref(e, &c1, &r1) || sh_peek(e) != ':') { e->err = 2; return 0; }
  e->p++;
  if(!sh_ref(e, &c2, &r2) || sh_peek(e) != ')') { e->err = 2; return 0; }
  e->p++;
  if(c1 > c2) { uint8_t t = c1; c1 = c2; c2 = t; }
  if(r1 > r2) { uint8_t t = r1; r1 = r2; r2 = t; }
  long long sum = 0;
  long best = 0;
  uint16_t count = 0;
  sh_t *s = e->sh;
  for(unsigned char *p = s->buf; p < s->buf + s->len; p += SH_HEAD + p[3]) {
    if(p[0] < c1 || p[0] > c2 || p[1] < r1 || p[1] > r2 || p[2] == SH_LABEL) continue;
    if(p[2] & SH_ERR) e->err = 1;
    long v = sh_get(p);
    if(!count || (f == 2 && v < best) || (f == 3 && v > best)) best = v;
    sum += v;
    count++;
  }
  if(f >= 2) return best;
  if(f == 1) sum = count ? sh_div(sum, count) : 0;
  if(sum > SH_BIG || sum < -SH_BIG) { e->err = 1; return 0; }
  return (long)sum;
}

static long sh_factor(sh_expr *e)
{
  uint8_t c = sh_peek(e), r;
  if(c == '-') { e->p++; return -sh_factor(e); }
  if(c == '+') { e->p++; return sh_factor(e); }
  if(c == '(') {
    e->p++;
    long v = sh_expression(e);
    if(sh_peek(e) != ')') e->err = 2;
    else e->p++;
    return v;
  }
  if(c == '.' || (c >= '0' && c <= '9')) return sh_number(e);
  if(c >= 'A' && c <= 'Z' && e->p + 1 < e->end && e->p[1] >= 'A' && e->p[1] <= 'Z') {
    for(uint8_t f = 0; f < 4; f++)
      if(e->p + 3 <= e->end && !memcmp_P(e->p, sh_funcs + f * 3, 3)) {
        e->p += 3;
        return sh_range(e, f);
      }
    e->err = 2;
    return 0;
  }
  uint8_t cc;
  if(!sh_ref(e, &cc, &r)) { e->err = 2; return 0; }
  unsigned char *p = sh_find(e->sh, cc, r);
  if(!p || p[2] == SH_LABEL) return 0;
  if(p[2] & SH_ERR) e->err = 1;
  return sh_get(p);
}

static long sh_term(sh_expr *e)
{
  long long v = sh_factor(e);
  while(e->err != 2) {        // after a value error, still check the rest is a formula
    uint8_t op = sh_peek(e);
    if(op != '*' && op != '/') break;
    e->p++;
    long long b = sh_factor(e);
    if(op == '*') v = sh_div(v * b, 100);
    else if(b == 0) e->err = 1;
    else v = sh_div(v * 100, b);
    if(v > SH_BIG || v < -SH_BIG) e->err = 1;
  }
  return e->err ? 0 : (long)v;
}

static long sh_expression(sh_expr *e)
{
  if(++e->depth > 8) { e->err = 2; return 0; }   // brackets nested too deep
  long long v = sh_term(e);
  while(e->err != 2) {        // after a value error, still check the rest is a formula
    uint8_t op = sh_peek(e);
    if(op != '+' && op != '-') break;
    e->p++;
    long long b = sh_term(e);
    v = op == '+' ? v + b : v - b;
    if(v > SH_BIG || v < -SH_BIG) e->err = 1;
  }
  e->depth--;
  return e->err ? 0 : (long)v;
}

// What kind of entry text is, and its value. SH_BAD: it starts with = but isn't
// a formula. A formula is upper-cased.
static uint8_t sh_kind(sh_t *s, unsigned char *t, uint8_t n, long *v)
{
  sh_expr e = { s, t, t + n, 0, 0 };
  *v = 0;
  if(t[0] == '=') {
    for(uint8_t i = 0; i < n; i++) if(t[i] >= 'a' && t[i] <= 'z') t[i] -= 32;
    e.p++;
    *v = sh_expression(&e);
    if(e.err == 2 || sh_peek(&e)) return SH_BAD;
    return e.err ? SH_FORMULA | SH_ERR : SH_FORMULA;
  }
  uint8_t c = sh_peek(&e);
  bool neg = c == '-';
  if(c == '-' || c == '+') e.p++;
  long x = sh_number(&e);
  if(e.err == 2 || sh_peek(&e)) return SH_LABEL;
  if(e.err) return SH_NUM | SH_ERR;          // a number too big to hold
  *v = neg ? -x : x;
  return SH_NUM;
}

// Work out every formula again, in passes until nothing changes. A formula
// that still changes after many passes uses itself, through other cells.
static void sh_recalc(sh_t *s)
{
  for(uint8_t pass = 0; pass < 16; pass++) {
    bool changed = false;
    for(unsigned char *p = s->buf; p < s->buf + s->len; p += SH_HEAD + p[3]) {
      if(!(p[2] & SH_FORMULA)) continue;
      sh_expr e = { s, p + SH_HEAD + 1, p + SH_HEAD + p[3], 0, 0 };
      long v = sh_expression(&e);
      uint8_t k = e.err ? SH_FORMULA | SH_ERR : SH_FORMULA;
      if(v != sh_get(p) || k != p[2]) {
        if(pass == 15) p[2] = SH_FORMULA | SH_ERR;
        else { memcpy(p + 4, &v, 4); p[2] = k; }
        changed = true;
      }
    }
    if(!changed) return;
  }
}

// A value as text: 12, -3.5, 1234.56. Returns its length.
static uint8_t sh_format(char *b, long v, bool cents)
{
  char t[14];
  uint8_t i = 0, n = 0;
  bool neg = v < 0;
  unsigned long u = neg ? -(unsigned long)v : (unsigned long)v;
  if(!cents) u = (u + 50) / 100 * 100;
  uint8_t frac = u % 100;
  if(frac) {                    // always two places, so the points line up: 450.50
    t[i++] = '0' + frac % 10;
    t[i++] = '0' + frac / 10;
    t[i++] = '.';
  }
  u /= 100;
  do { t[i++] = '0' + u % 10; u /= 10; } while(u);
  if(neg) t[i++] = '-';
  while(i) b[n++] = t[--i];
  return n;
}

// A label too long for its column runs on into the empty cells to its right,
// up to the next cell that holds something
#define SH_SPILL (SH_TEXT / SH_W)   // how many cells to the right a label can reach

static void sh_draw_cell(sh_t *s, uint8_t c, uint8_t r)
{
  if(c < s->vx || c >= s->vx + s->vcols || r < s->vy || r >= s->vy + s->vrows) return;
  uint8_t x = 3 + (c - s->vx) * SH_W, y = 2 + (r - s->vy);
  char b[SH_W + 1];
  memset(b, ' ', SH_W);
  // Find the cell and the nearest filled cell to its left: the records are
  // sorted by row, then column
  unsigned char *p = NULL, *left = NULL;
  for(unsigned char *q = s->buf; q < s->buf + s->len; q += SH_HEAD + q[3]) {
    if(q[1] > r || (q[1] == r && q[0] > c)) break;
    if(q[1] == r) { if(q[0] == c) p = q; else left = q; }
  }
  if(!p && left && left[2] == SH_LABEL) {
    uint16_t from = (uint16_t)(c - left[0]) * SH_W;
    for(uint8_t i = 0; i < SH_W && from + i < left[3]; i++) b[i] = left[SH_HEAD + from + i];
  } else if(p && p[2] == SH_LABEL) {
    for(uint8_t i = 0; i < p[3] && i < SH_W; i++) b[i] = p[SH_HEAD + i];
  } else if(p && (p[2] & SH_ERR)) {
    memcpy_P(b + SH_W - 5, PSTR("ERROR"), 5);
  } else if(p) {
    char t[14];
    uint8_t n = sh_format(t, sh_get(p), true);
    if(n > SH_W) n = sh_format(t, sh_get(p), false);   // drop the pence
    if(n > SH_W) { memset(b, '#', SH_W); n = 0; }
    memcpy(b + SH_W - n, t, n);
  }
  app_fill(x, y, SH_W, BLACK);
  for(uint8_t i = 0; i < SH_W; i++) if(b[i] != ' ') app_putc(x + i, y, b[i]);
}

// Draw again the cells whose value may have changed: formulas, and cell c,r
// with the cells a label in it could run on into.
static void sh_draw_formulas(sh_t *s, uint8_t c, uint8_t r)
{
  for(uint8_t i = 0; i <= SH_SPILL && c + i < SH_NCOLS; i++) sh_draw_cell(s, c + i, r);
  for(unsigned char *p = s->buf; p < s->buf + s->len; p += SH_HEAD + p[3])
    if(p[2] & SH_FORMULA) sh_draw_cell(s, p[0], p[1]);
}

static void sh_highlight(sh_t *s)
{
  app_invert(3 + (s->cx - s->vx) * SH_W, 2 + (s->cy - s->vy), SH_W);
  s->lit = !s->lit;
}

static void sh_status(sh_t *s)
{
  uint8_t r = APP_ROWS - 1;
  uint8_t c = app_text(0, r, PSTR("ESC:MENU  "));
  c = app_num(c, r, s->cap - s->len);
  c = app_text(c, r, PSTR(" FREE "));
  app_putc(c++, r, s->dirty ? '*' : ' ');
  app_blank(c, r);
}

// Row 0: the selected cell's name and what was typed into it.
static void sh_contents(sh_t *s)
{
  uint8_t c = 0;
  app_putc(c++, 0, 'A' + s->cx);
  c = app_num(c, 0, s->cy + 1);
  app_putc(c++, 0, ' ');
  unsigned char *p = sh_find(s, s->cx, s->cy);
  if(p) for(uint8_t i = 0; i < p[3] && c < APP_COLS; i++) app_putc(c++, 0, p[SH_HEAD + i]);
  app_blank(c, 0);
}

static void sh_draw_all(sh_t *s)
{
  uint8_t c = app_text(0, 1, PSTR("   "));
  for(uint8_t i = 0; i < s->vcols; i++) {
    for(uint8_t j = 0; j < SH_W; j++)
      app_putc(c++, 1, j == SH_W / 2 && s->vx + i < SH_NCOLS ? 'A' + s->vx + i : ' ');
  }
  app_blank(c, 1);
  app_invert(0, 1, APP_COLS);
  for(uint8_t r = 0; r < s->vrows; r++) {
    uint8_t row = s->vy + r + 1;
    app_putc(0, r + 2, row >= 10 ? '0' + row / 10 : ' ');
    app_putc(1, r + 2, '0' + row % 10);
    app_putc(2, r + 2, ' ');
    for(uint8_t i = 0; i < s->vcols; i++) sh_draw_cell(s, s->vx + i, s->vy + r);
  }
  s->lit = false;
}

// Move the selected cell, scrolling if it goes off the screen.
static void sh_move(sh_t *s, int dx, int dy)
{
  int x = s->cx + dx, y = s->cy + dy;
  if(x < 0) x = 0;
  if(x >= SH_NCOLS) x = SH_NCOLS - 1;
  if(y < 0) y = 0;
  if(y >= SH_NROWS) y = SH_NROWS - 1;
  s->cx = x; s->cy = y;
  bool scroll = false;
  if(s->cx < s->vx) { s->vx = s->cx; scroll = true; }
  if(s->cx >= s->vx + s->vcols) { s->vx = s->cx - s->vcols + 1; scroll = true; }
  if(s->cy < s->vy) { s->vy = s->cy; scroll = true; }
  if(s->cy >= s->vy + s->vrows) { s->vy = s->cy - s->vrows + 1; scroll = true; }
  if(scroll) sh_draw_all(s);
}

// Store an entry in the selected cell. False (with a message) if it can't be.
static bool sh_commit(sh_t *s, unsigned char *t, uint8_t n)
{
  long v = 0;
  uint8_t k = n ? sh_kind(s, t, n, &v) : 0;
  if(k == SH_BAD) { app_ask(PSTR("NOT A FORMULA. PRESS A KEY")); return false; }
  if(!sh_set(s, s->cx, s->cy, t, n, k, v)) { app_ask(PSTR("OUT OF MEMORY. PRESS A KEY")); return false; }
  s->dirty = true;
  sh_recalc(s);
  return true;
}

#ifdef ENABLE_EEPROM
static void sh_save(sh_t *s)
{
  uint16_t n = 0;
  for(unsigned char *p = s->buf; p < s->buf + s->len; p += SH_HEAD + p[3]) n += 3 + p[3];
  long a = app_save_begin(sh_magic, n);
  if(a < 0) return;
  for(unsigned char *p = s->buf; p < s->buf + s->len; p += SH_HEAD + p[3]) {
    unsigned char h[3] = { p[0], p[1], p[3] };
    ee_write_block(a, h, 3);
    ee_write_block(a + 3, p + SH_HEAD, p[3]);
    a += 3 + p[3];
  }
  if(app_save_ok()) s->dirty = false;
}

static void sh_load(sh_t *s)
{
  uint16_t n;
  long a = app_load_begin(sh_magic, PSTR("NO SHEET THERE"), &n);
  if(a < 0) return;
  s->len = 0;
  long end = a + n;
  while(a + 3 <= end) {
    unsigned char t[SH_TEXT];
    uint8_t c = ee_read(a), r = ee_read(a + 1), l = ee_read(a + 2);
    if(c >= SH_NCOLS || r >= SH_NROWS || l == 0 || l > SH_TEXT || a + 3 + l > end) break;
    for(uint8_t i = 0; i < l; i++) t[i] = ee_read(a + 3 + i);
    a += 3 + l;
    long v;
    uint8_t k = sh_kind(s, t, l, &v);
    if(k == SH_BAD) k = SH_LABEL;
    if(!sh_set(s, c, r, t, l, k, v)) { app_ask(PSTR("TOO BIG FOR THE FREE MEMORY")); break; }
  }
  sh_recalc(s);
  s->dirty = false;
}
#endif

// The menu. Returns true to leave SHEET.
static bool sh_menu(sh_t *s)
{
  int k = app_ask(PSTR("S:SAVE L:LOAD N:NEW Q:QUIT"));
  if((k == 'Q' || k == 'N' || k == 'L') && s->dirty && !app_yes(PSTR("NOT SAVED. ARE YOU SURE? Y/N")))
    return false;
  if(k == 'Q') return true;
  if(k == 'N') { s->len = 0; s->dirty = false; }
#ifdef ENABLE_EEPROM
  if(k == 'S') sh_save(s);
  if(k == 'L') sh_load(s);
#endif
  return false;
}

// Returns false if there isn't enough free memory to start.
static bool app_sheet(void)
{
  sh_t s;
  s.buf = app_memory(&s.cap);
  if(s.cap < 256) return false;
  s.len = 0;
  s.cx = s.cy = s.vx = s.vy = 0;
  s.vcols = (APP_COLS - 3) / SH_W;
  s.vrows = APP_ROWS - 3;
  if(s.vrows > SH_NROWS) s.vrows = SH_NROWS;
  s.dirty = false;

  unsigned char ed[SH_TEXT];   // the entry being typed
  uint8_t en = 0;
  bool editing = false;

  TV.clear_screen();
  sh_draw_all(&s);
  uint8_t br = APP_ROWS - 1;
  bool lines = true;           // the top and bottom lines need drawing
  while(1) {
    // Show the state: the selected cell, what it holds, and the bottom line
    if(!s.lit) sh_highlight(&s);
    if(lines) {
      sh_contents(&s);
      if(editing) {
        uint8_t c = app_text(0, br, PSTR("> "));
        for(uint8_t i = 0; i < en; i++) app_putc(c++, br, ed[i]);
        app_blank(c, br);
        app_invert(c, br, 1);
      } else
        sh_status(&s);
    }
    lines = true;

    int k = app_key();
    int dx = 0, dy = 0;
    if(k == KEY_LEFT) dx = -1;
    else if(k == KEY_RIGHT || k == TAB) dx = 1;
    else if(k == KEY_UP) dy = -1;
    else if(k == APP_DOWN) dy = 1;
    else if(k == PS2_PAGEUP) dy = -(int)s.vrows;
    else if(k == PS2_PAGEDOWN) dy = s.vrows;

    if(editing) {
      if(k == KEY_ESC) { editing = false; continue; }
      // Typing and Backspace change only the end of the entry line: draw just that,
      // so fast typing keeps up
      if(k == APP_BS) {
        if(en) { en--; app_fill(2 + en, br, 2, BLACK); app_invert(2 + en, br, 1); }
        lines = false;
        continue;
      }
      if(k >= 32 && k < 127) {
        if(en < SH_TEXT && en < APP_COLS - 3) {
          ed[en] = k;
          app_putc(2 + en++, br, k);       // over the cursor
          app_invert(2 + en, br, 1);
        }
        lines = false;
        continue;
      }
      if(k == APP_ENTER) dy = 1;
      else if(!dx && !dy) continue;
      // Enter, Tab or an arrow: store the entry, then move
      if(!sh_commit(&s, ed, en)) continue;
      editing = false;
      if(s.lit) sh_highlight(&s);
      sh_draw_formulas(&s, s.cx, s.cy);
      sh_move(&s, dx, dy);
      continue;
    }

    if(dx || dy) {
      if(s.lit) sh_highlight(&s);
      sh_move(&s, dx, dy);
    }
    else if(k == KEY_ESC) {
      if(sh_menu(&s)) return true;
      if(s.lit) sh_highlight(&s);
      sh_draw_all(&s);
    }
    else if(k == APP_BS) {
      if(sh_find(&s, s.cx, s.cy)) {
        if(s.lit) sh_highlight(&s);
        sh_commit(&s, ed, 0);
        sh_draw_formulas(&s, s.cx, s.cy);
      }
    }
    else if(k == APP_ENTER) {        // change what the cell holds
      unsigned char *p = sh_find(&s, s.cx, s.cy);
      en = p ? p[3] : 0;
      if(p) memcpy(ed, p + SH_HEAD, en);
      editing = true;
    }
    else if(k >= 32 && k < 127) {    // typing replaces it
      ed[0] = k; en = 1;
      editing = true;
    }
  }
}
