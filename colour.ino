// The colour video card (hardware/rev2/cards/colour_video) on the system bus: SCREEN 1
// moves the console to it (what is typed, the line editor, PRINT, LIST, errors, CLS and
// LOCATE), with PIXEL, LINE, BOX, CIRCLE and PLOT, and INK, PAPER and BORDER set its colours.
// The full-screen tools (WORDPRO, SHEET, HELP, SETTINGS, DEMOS, the sprite editor) and
// sprites stay on the TV.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.
//
// The card listens on SPI while BUS_CS1 (PB1) is low, and never answers. It may take a
// byte only while BUS_GPIO1 (PD6) is high: it drops it while it draws the picture (12 ms of
// each 20 ms frame) and when its buffer is nearly full. It pulls BUS_IRQ (PB2) low for two
// lines at the start of every frame, which is how it is found. What it does with the
// bytes is listed at the top of its firmware (colour_video.ino): characters and line
// endings are drawn at its own text cursor, and commands are 0x10 to 0x1C.
// Its state is kept in GPIOR0 (COL_FITTED, COL_SCREEN), so it takes no RAM. On SCREEN 1,
// g_cur_x and g_cur_y hold the card's cursor as a column (0-32; at 32 the next character
// wraps) and a row (0-23), where on the TV they are pixels.

// Look for the card: BUS_IRQ goes low once a frame, so within 25 ms if it is there.
static bool col_find(void)
{
  DDRB &= ~_BV(PB2); PORTB |= _BV(PB2);   // BUS_IRQ: an input, pulled up
  unsigned long t0 = millis();
  bool seen = false;
  while (millis() - t0 < 25)
    if (!(PINB & _BV(PB2))) { seen = true; break; }
  if (!seen) return false;
  PORTB |= _BV(PB1); DDRB |= _BV(PB1);    // BUS_CS1: high, an output
  DDRD &= ~_BV(PD6);                      // BUS_GPIO1: an input
  SPI.begin();
  SPI.setClockDivider(SPI_CLOCK_DIV8);    // 2 MHz, as for the memory card (the card takes up to 5)
  GPIOR0 |= COL_FITTED;
  return true;
}

static bool col_fitted(void)
{
  return (GPIOR0 & COL_FITTED) || col_find();
}

// Send a byte, when the card is ready for it. If it isn't for 30 ms (it never waits more
// than 13), it has gone: forget it, and go back to the TV.
static void col_byte(uint8_t b)
{
  if (!(GPIOR0 & COL_FITTED)) return;
  if (!(PIND & _BV(PD6))) {
    unsigned long t0 = millis();
    while (!(PIND & _BV(PD6)))
      if (millis() - t0 > 30) {
        if (GPIOR0 & COL_SCREEN) { TV.clear_screen(); g_cur_x = 0; g_cur_y = 0; }   // the console is back on the TV
        GPIOR0 &= ~(COL_FITTED | COL_SCREEN);
        return;
      }
  }
  PORTB &= ~_BV(PB1);
  SPI.transfer(b);
  PORTB |= _BV(PB1);
}

static void col_word(int v)   // a coordinate: low byte first
{
  col_byte((uint8_t)v);
  col_byte((uint8_t)(v >> 8));
}

static void col_pen(char c)   // 0 clears, 1 sets, anything else flips, as on the TV
{
  col_byte(0x13);
  col_byte(c == 0 ? 0 : c == 1 ? 1 : 2);
}

static int col_clip(long v)   // a coordinate for the card: 16 bits, and far enough off the screen
{
  return (int)constrain(v, -4096L, 4096L);
}

// The drawing statements come through these: to the card on SCREEN 1, else to the TV
static void scr_pixel(int x, int y, char c)
{
  if (!(GPIOR0 & COL_SCREEN)) { gfx_pixel(x, y, c); return; }
  col_pen(c);
  col_byte(0x14); col_word(x); col_word(y);
}

static void scr_line(long x0, long y0, long x1, long y1, char c)
{
  if (!(GPIOR0 & COL_SCREEN)) { gfx_line(x0, y0, x1, y1, c); return; }
  col_pen(c);
  col_byte(0x15); col_word(col_clip(x0)); col_word(col_clip(y0)); col_word(col_clip(x1)); col_word(col_clip(y1));
}

static void scr_circle(int x, int y, int r, char c)
{
  if (!(GPIOR0 & COL_SCREEN)) { gfx_circle(x, y, r, c); return; }
  if (r < 0) return;
  col_pen(c);
  col_byte(0x16); col_word(col_clip(x)); col_word(col_clip(y)); col_word(col_clip(r));
}

// ---- The console on the card -------------------------------------------------
// A character for the console on SCREEN 1. The card keeps its own cursor; this follows it.
static void con_card_char(uint8_t c)
{
  if (c != NL && c != CR && c != '\b' && (c < 32 || c >= 128)) return;
  col_byte(c);
  if (!(GPIOR0 & COL_SCREEN)) return;   // it has gone
  if (c == CR) g_cur_x = 0;
  else if (c == '\b') { if (g_cur_x) g_cur_x--; }
  else {
    if (c == NL || g_cur_x > 31) { g_cur_x = 0; if (g_cur_y < 23) g_cur_y++; }
    if (c != NL) g_cur_x++;
  }
}

// How many characters fit on a line of the console
static uint8_t con_cols(void)
{
  return (GPIOR0 & COL_SCREEN) ? 32 : (uint8_t)(TV.hres() - 1) / FONT_W;
}

// SCREEN 1 (card) or SCREEN 0: move the console. The screen it moves to starts clear.
static void con_screen(bool card)
{
  if (card == !!(GPIOR0 & COL_SCREEN)) return;
  if (card) {
    GPIOR0 |= COL_SCREEN;
    col_byte(0x0C);   // clear, in its colours
  }
  else GPIOR0 &= ~COL_SCREEN;
  tv_home();
  g_cur_x = 0; g_cur_y = 0;
}

// At power-on and BYE: on the colour screen if SETTINGS says so and the card is there.
// The card may still be starting up, so it is given a quarter of a second.
static void con_start(void)
{
  if (!(g_settings.flags & SETTINGS_FLAG_COLOUR)) return;
  for (uint8_t n = 0; n < 10; n++)
    if (col_fitted()) {
      col_byte(0x12); col_byte(1);    // a blue border
      col_byte(0x11); col_byte(1);    // white on blue
      col_byte(0x10); col_byte(15);
      con_screen(true);
      return;
    }
}

// Clear the TV, for a full-screen tool. On SCREEN 1 the console's cursor is the card's,
// and is kept.
static void tv_clear(void)
{
  TV.clear_screen();
  if (!(GPIOR0 & COL_SCREEN)) { g_cur_x = 0; g_cur_y = 0; }
}

// Clear the TV after a full-screen tool. On SCREEN 1 it says where the console is.
static void tv_home(void)
{
  tv_clear();
  if (GPIOR0 & COL_SCREEN) {
    TV.set_cursor(0, 0);
    tv_print_pgm_upper(PSTR("SCREEN 1: THE CONSOLE IS\nON THE COLOUR SCREEN.\n\nSCREEN 0 BRINGS IT BACK."));
  }
}
