// The display: one set of calls for the screen in use, the TV or the colour card,
// so the console, the line editor and the drawing statements don't need to know which.
// Text is on a grid of character cells on both: g_cur_x and g_cur_y are the console's
// column and row. The column may equal disp_cols(): then the next character goes at the
// start of the next row, so a full row doesn't leave an empty one under it.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.

static bool disp_card(void)
{
  return GPIOR0 & COL_SCREEN;
}

// The card is the display but has stopped answering: what is drawn goes nowhere until
// BASIC is back at its prompt, where tv_takeover() makes room for the TV's picture.
static bool disp_lost(void)
{
  return (GPIOR0 & (COL_SCREEN | COL_FITTED)) == COL_SCREEN;
}

// The bytes free for BASIC at power-on: on the TV its picture takes TV_FB_SIZE of them.
static uint16_t basic_free(void)
{
  return kRamSize - (disp_card() ? 0 : TV_FB_SIZE) - STACK_SIZE - 27u*VAR_SIZE - 26u*STRING_SIZE;
}

// How far PEEK, POKE and DUMP reach: from the program's first byte to the top of memory.
static uint16_t mem_size(void)
{
  return program + sizeof(program) - program_start;
}

// The text grid. On the TV a row is as wide as TVout lets it be: it wraps once a
// character would start in the last FONT_W pixels.
static uint8_t disp_cols(void)
{
  return disp_card() ? 32 : (uint8_t)(TV.hres() - 1) / FONT_W;
}

static uint8_t disp_rows(void)
{
  return disp_card() ? 24 : TV.vres() / FONT_H;
}

// The pixels
static int disp_w(void)
{
  return disp_card() ? 256 : TV.hres();
}

static int disp_h(void)
{
  return disp_card() ? 192 : TV.vres();
}

// Move the console's cursor to a cell.
static void disp_at(uint8_t col, uint8_t row)
{
  g_cur_x = col; g_cur_y = row;
  if (disp_card()) { col_byte(0x17); col_byte(col); col_byte(row); }
  else TV.set_cursor(col * FONT_W, row * FONT_H);
}

// Everything up one row; the bottom row comes in clear.
static void disp_scroll(void)
{
  if (disp_card()) col_byte(0x19);
  else TV.shift(FONT_H, UP);
}

// Clear the screen, cursor to the top left. The card clears to its colours.
static void disp_clear(void)
{
  if (disp_card()) col_byte(0x0C);
  else TV.clear_screen();
  g_cur_x = 0; g_cur_y = 0;
}

// The cursor's shape, inverted on the cell at g_cur_x, g_cur_y: 0 a line under it, 1 a
// block, 2 a bar down its left. The same again puts the cell back as it was.
static void disp_flip(uint8_t shape)
{
  if (disp_card()) { col_byte(0x1C); col_byte(g_cur_x); col_byte(g_cur_y); col_byte(shape); return; }
  uint8_t x0 = g_cur_x * FONT_W, x1 = x0 + FONT_W - 1;
  uint8_t y0 = g_cur_y * FONT_H, y1 = y0 + FONT_H - 1;
  if (shape == 0) y0 = y1;
  else if (shape == 2) x1 = x0;
  for (uint8_t y = y0; y <= y1; y++)
    for (uint8_t x = x0; x <= x1; x++)
      TV.set_pixel(x, y, 2);
}

// A character for the console: drawn at the cursor, which moves on, wrapping at the
// right edge and scrolling at the bottom. CR goes to the start of the row, NL to the
// start of the next, and backspace back a column. Nothing else below 32, and nothing
// from 128 up, has a picture: they are left out.
// The card keeps a cursor of its own, with the same rules, so on it this only follows.
static void con_putc(uint8_t c)
{
  if (c != NL && c != CR && c != '\b' && (c < 32 || c >= 128)) return;
  bool card = disp_card();
  if (card) {
    col_byte(c);
    if (!disp_card()) return;   // it has gone: the console is back on a clear TV
  }
  if (c == CR || c == '\b') {
    if (c == '\b') { if (!g_cur_x) return; g_cur_x--; }
    else g_cur_x = 0;
    if (!card) { TV.set_cursor((g_cur_x + (c == '\b')) * FONT_W, g_cur_y * FONT_H); TV.print((char)c); }   // TVout's backspace rubs out
    return;
  }
  bool last = g_cur_y + 1 >= disp_rows();
  if (c == NL) {
    g_cur_x = 0;
    if (card) { if (!last) g_cur_y++; return; }
    // TVout moves down a row, or scrolls when the cursor is a row from the bottom
    TV.set_cursor(0, last ? TV.vres() - FONT_H : g_cur_y * FONT_H);
    TV.print('\n');
    if (!last) g_cur_y++;
    return;
  }
  if (g_cur_x >= disp_cols()) {   // the row is full: on to the next
    g_cur_x = 0;
    if (!last) g_cur_y++;
    else if (!card) TV.shift(FONT_H, UP);
  }
  if (!card) { TV.set_cursor(g_cur_x * FONT_W, g_cur_y * FONT_H); TV.print((char)c); }
  g_cur_x++;
}

// ---- Drawing -------------------------------------------------------------------
// c: 0 clears, 1 sets, anything else flips. The card draws in its ink.
static void scr_pixel(int x, int y, char c)
{
  if (!disp_card()) { gfx_pixel(x, y, c); return; }
  col_pen(c);
  col_byte(0x14); col_word(x); col_word(y);
}

static void scr_line(long x0, long y0, long x1, long y1, char c)
{
  if (!disp_card()) { gfx_line(x0, y0, x1, y1, c); return; }
  col_pen(c);
  col_byte(0x15); col_word(col_clip(x0)); col_word(col_clip(y0)); col_word(col_clip(x1)); col_word(col_clip(y1));
}

static void scr_circle(int x, int y, int r, char c)
{
  if (!disp_card()) { gfx_circle(x, y, r, c); return; }
  if (r < 0) return;
  col_pen(c);
  col_byte(0x16); col_word(col_clip(x)); col_word(col_clip(y)); col_word(col_clip(r));
}

// An 8 x 8 sprite, a byte a row with the leftmost pixel in the top bit. Only its set
// bits are drawn; x and y may put some or all of it off the screen.
static void scr_sprite(const unsigned char *d, int x, int y, char c)
{
  if (!disp_card()) { gfx_sprite(d, x, y, c); return; }
  col_byte(0x1E); col_word(col_clip(x)); col_word(col_clip(y));
  col_byte(c == 0 ? 0 : c == 1 ? 1 : 2);
  for (uint8_t i = 0; i < SPRITE_SIZE; i++) col_byte(d[i]);
}

// Is the pixel set? Off the screen it isn't.
static bool scr_point(int x, int y)
{
  if (x < 0 || y < 0 || x >= disp_w() || y >= disp_h()) return false;
  if (!disp_card()) return TV.get_pixel(x, y);
  return col_read(x, y);
}

// ---- The full-screen tools ---------------------------------------------------------
// WORDPRO, SHEET, HELP, SETTINGS, DEMOS and the sprite editor draw on the console's
// screen, on a grid of disp_tcols() x disp_rows() cells. Each starts and ends with
// disp_clear(). On the card the console's cursor follows the card's while a tool draws, so
// characters along a row cost a byte each.

// The grid: as many whole characters as fit. (TVout's console wraps a column sooner
// when the width isn't a whole number of characters, as with font4x6.)
static uint8_t disp_tcols(void)
{
  return disp_card() ? 32 : TV.hres() / FONT_W;
}

// A character in a cell, drawn whole (its background too). Lower case comes out upper
// case, and anything without a picture as a space.
static void disp_put(uint8_t col, uint8_t row, unsigned char c)
{
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c < 32 || c > 126) c = ' ';
  if (!disp_card()) { TV.print_char(col * FONT_W, row * FONT_H, c); return; }
  if (col != g_cur_x || row != g_cur_y) { col_byte(0x17); col_byte(col); col_byte(row); }
  col_byte(c);
  g_cur_x = col + 1; g_cur_y = row;
}

// w cells along a row from col: blank (invert false), or inverted, for a bar or a
// cursor; inverting them again puts them back.
static void disp_block(uint8_t col, uint8_t row, uint8_t w, bool invert)
{
  if (disp_card()) { col_byte(0x1F); col_byte(col); col_byte(row); col_byte(w); col_byte(invert); return; }
  uint16_t x0 = col * FONT_W, x1 = x0 + w * FONT_W;
  if (x1 > TV.hres()) x1 = TV.hres();
  for (uint8_t y = row * FONT_H; y < (row + 1) * FONT_H; y++) TV.draw_row(y, x0, x1, invert ? INVERT : BLACK);
}

// Blank the rest of the row from col.
static void disp_blank(uint8_t col, uint8_t row)
{
  if (col < disp_tcols()) disp_block(col, row, disp_tcols() - col, false);
}

// Text from flash at col, row; returns the column after it.
static uint8_t disp_text(uint8_t col, uint8_t row, const char *p)
{
  char c;
  while ((c = pgm_read_byte(p++))) disp_put(col++, row, c);
  return col;
}

static uint8_t disp_num(uint8_t col, uint8_t row, long n)
{
  char b[12];
  uint8_t i = 0;
  if (n < 0) { disp_put(col++, row, '-'); n = -n; }
  do { b[i++] = '0' + n % 10; n /= 10; } while (n);
  while (i) disp_put(col++, row, b[--i]);
  return col;
}

// A page of text from flash, from the top: lines end at '\n', and one too long for the
// screen carries on on the next row. Returns the row after it.
static uint8_t disp_page(const char *p)
{
  uint8_t col = 0, row = 0, cols = disp_tcols();
  char c;
  while ((c = pgm_read_byte(p++))) {
    if (c == '\n' || col >= cols) { col = 0; row++; }
    if (c != '\n') disp_put(col++, row, c);
  }
  return row + 1;
}

// The whole screen up (true) or down a row; the row that comes in is clear.
static void disp_shift(bool up)
{
  if (disp_card()) col_byte(up ? 0x19 : 0x0E);
  else TV.shift(FONT_H, up ? UP : DOWN);
}
