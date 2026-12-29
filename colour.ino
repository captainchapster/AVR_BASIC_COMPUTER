// The colour video card (hardware/rev2/cards/colour_video) on the system bus: SCREEN 1
// moves the console to it (what is typed, the line editor, PRINT, LIST, errors, CLS and
// LOCATE), with PIXEL, LINE, BOX, CIRCLE, PLOT, SPRITE and POINT, and INK, PAPER and BORDER
// set its colours. display.ino sends each to the screen in use. The full-screen tools
// (WORDPRO, SHEET, HELP, SETTINGS, DEMOS, the sprite editor) stay on the TV.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.
//
// The card listens on SPI while BUS_CS1 (PB1) is low, and answers only READ. It may take a
// byte only while BUS_GPIO1 (PD6) is high: it drops it while it draws the picture (12 ms of
// each 20 ms frame) and when its buffer is nearly full. It pulls BUS_IRQ (PB2) low for two
// lines at the start of every frame, which is how it is found. What it does with the
// bytes is listed at the top of its firmware (colour_video.ino): characters and line
// endings are drawn at its own text cursor, and commands are 0x10 to 0x1E.
// Its state is kept in GPIOR0 (COL_FITTED, COL_SCREEN), so it takes no RAM.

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

// Send a byte, when the card is ready for it, and return the one it sent back: that means
// something only while waiting for the answer to a READ. If the card isn't ready for 30 ms
// (it never waits more than 13), it has gone: forget it, and go back to the TV.
static uint8_t col_byte(uint8_t b)
{
  if (!(GPIOR0 & COL_FITTED)) return 0;
  if (!(PIND & _BV(PD6))) {
    unsigned long t0 = millis();
    while (!(PIND & _BV(PD6)))
      if (millis() - t0 > 30) {
        if (GPIOR0 & COL_SCREEN) { TV.clear_screen(); g_cur_x = 0; g_cur_y = 0; }   // the console is back on the TV
        GPIOR0 &= ~(COL_FITTED | COL_SCREEN);
        return 0;
      }
  }
  PORTB &= ~_BV(PB1);
  b = SPI.transfer(b);
  PORTB |= _BV(PB1);
  return b;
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

// Is the pixel at x, y (on the screen) set? The card answers a READ when it gets to it,
// behind what it still has to draw, at the start of a line: 0xA1 for set, 0xA0 not. Ask for
// it with 0 bytes, which it ignores, one a line (64 us); what comes back with any other byte
// means nothing. A quarter of a second is far longer than it can take, even behind a full
// buffer of circles.
static bool col_read(int x, int y)
{
  col_byte(0x1D); col_word(x); col_word(y);
  unsigned long t0 = millis();
  while ((GPIOR0 & COL_FITTED) && millis() - t0 < 250) {
    delayMicroseconds(64);
    uint8_t b = col_byte(0);
    if ((b & 0xFE) == 0xA0) return b & 1;
  }
  return false;
}

// SCREEN 1 (card) or SCREEN 0: move the console. The screen it moves to starts clear.
static void con_screen(bool card)
{
  if (card == !!(GPIOR0 & COL_SCREEN)) return;
  if (card) {
    GPIOR0 |= COL_SCREEN;
    disp_clear();   // in its colours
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
