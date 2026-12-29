// The colour video card (hardware/rev2/cards/colour_video) on the system bus. If it is
// there at power-on it is the display, and TVout is never started: the console, the
// drawing and the full-screen tools all go to it (display.ino sends each to the screen in
// use), and INK, PAPER and BORDER set its colours. A key held down at power-on starts on
// the TV instead. If the card stops answering, the TV takes over.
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
        GPIOR0 &= ~COL_FITTED;
        if (GPIOR0 & COL_SCREEN) {   // the console carries on on the TV, under a line that says why
          tv_start();
          disp_text(0, 0, PSTR("COLOUR CARD LOST"));
          g_cur_y = 1;
        }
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

// At power-on: the card is the display if it is there. It may still be starting up, so
// it is given a quarter of a second. Without it, the TV.
static bool disp_start(void)
{
  for (uint8_t n = 0; n < 10; n++)
    if (col_fitted()) {
      GPIOR0 |= COL_SCREEN;
      col_byte(0x12); col_byte(1);    // a blue border
      col_byte(0x11); col_byte(1);    // white on blue
      col_ink(15);
      disp_clear();
      return true;
    }
  tv_start();
  return false;
}

// Start the TV as the display: at power-on, or when the card stops answering. The
// keyboard's bytes are then taken in TVout's line interrupt, between its picture lines.
static void tv_start(void)
{
  GPIOR0 &= ~COL_SCREEN;
  g_cur_x = 0; g_cur_y = 0;
  if (TV.screen) return;   // it is running already
  TV.begin(PAL, 208, 224);
  // TVout's scroll clears one byte past the framebuffer. Park a dummy block there
  // so it can't damage the heap header of an open SD file.
  malloc(2);
  UCSR0B &= ~_BV(RXCIE0);   // the keyboard first: settings_apply() waits for frames
  TV.set_hbi_hook(USART_recieve);
  settings_apply();         // the font and the picture's position
}

// With the card as the display: was a key held down at power-on, or pressed as the
// banner came up? Then the TV is to be the display. Its repeats are let go by, so they
// don't end up at the prompt.
static bool key_held(void)
{
  bool seen = false;
  unsigned long t0 = millis();
  while (millis() - t0 < (seen ? 300 : 600))
    if (keyboard.available()) { keyboard.read(); seen = true; t0 = millis(); }
  return seen;
}

static void col_ink(uint8_t c)   // the card's ink colour, 0-15
{
  col_byte(0x10); col_byte(c);
}
