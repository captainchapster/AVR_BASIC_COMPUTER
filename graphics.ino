// Drawing that is clipped to the screen, for PSET, LINE and CIRCLE.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.

// ---- Drawing straight into the framebuffer ----------------------------------
// TVout's interrupt draws the picture and takes about three quarters of the
// processor, so every cycle spent on a pixel counts. TV.set_pixel works out the
// address of each pixel from scratch: here a byte pointer and a bit mask move
// with the pen, horizontal lines are done a byte at a time and a sprite a row
// at a time. SPRITE went from 2.3 ms to about 0.1 ms on the chip.
// The colour c: 1 sets the pixels, 0 clears them, anything else flips them.
// The screen is the 208 x 224 that setup() starts TVout with (26 bytes a row).
#define FB_W  208
#define FB_H  224
#define FB_BW (FB_W / 8)
static inline void fb_op(uint8_t *p, uint8_t m, char c)
{
  if(c == 1) *p |= m;
  else if(c == 0) *p &= ~m;
  else *p ^= m;
}

// The bit of pixel x in its byte: a shift by a variable amount is a loop on the AVR.
static const uint8_t fb_bit[8] PROGMEM = { 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 };
#define FB_BIT(x) pgm_read_byte(&fb_bit[(x) & 7])

// A pixel known to be on the screen.
static inline void fb_px(uint8_t x, uint8_t y, char c)
{
  fb_op(TV.screen + y * FB_BW + (x >> 3), FB_BIT(x), c);
}

static void gfx_pixel(int x, int y, char c)
{
  if((unsigned)x < FB_W && (unsigned)y < FB_H)
    fb_px(x, y, c);
}

// A horizontal line from x0 to x1 (x0 <= x1), on the screen.
static void fb_hline(uint8_t x0, uint8_t x1, uint8_t y, char c)
{
  uint8_t *p = TV.screen + y * FB_BW + (x0 >> 3);
  uint8_t *e = TV.screen + y * FB_BW + (x1 >> 3);
  uint8_t m0 = 0xFF >> (x0 & 7), m1 = 0xFF << (7 - (x1 & 7));
  if(p == e) { fb_op(p, m0 & m1, c); return; }
  fb_op(p++, m0, c);
  while(p < e) fb_op(p++, 0xFF, c);
  fb_op(p, m1, c);
}

// A line with both ends on the screen. Bresenham, plotting each pixel once.
static void fb_line(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, char c)
{
  if(y0 == y1) { if(x0 <= x1) fb_hline(x0, x1, y0, c); else fb_hline(x1, x0, y0, c); return; }
  const uint8_t bw = FB_BW;
  uint8_t *p = TV.screen + y0 * bw + (x0 >> 3);
  uint8_t m = FB_BIT(x0);
  int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;   // dy <= 0
  bool right = x1 > x0;
  int sy = y1 > y0 ? bw : -bw;
  int err = dx + dy, n = dx > -dy ? dx : -dy;
  for(;;) {
    fb_op(p, m, c);
    if(n-- == 0) return;
    int e2 = 2 * err;
    if(e2 >= dy) {
      err += dy;
      if(right) { m >>= 1; if(!m) { m = 0x80; p++; } }
      else      { m <<= 1; if(!m) { m = 0x01; p--; } }
    }
    if(e2 <= dx) { err += dx; p += sy; }
  }
}

// An 8x8 sprite, one row of 8 pixels at a time: each row covers at most two
// bytes of the screen. Clipped at every edge.
static void gfx_sprite(const unsigned char *d, int x, int y, char c)
{
  const uint8_t bw = FB_BW;
  int bx = x >> 3;                 // the byte the sprite starts in (x may be negative)
  uint8_t sh = x & 7;
  for(uint8_t i = 0; i < SPRITE_SIZE; i++) {
    int py = y + i;
    if(py < 0 || py >= FB_H || !d[i]) continue;
    uint16_t v = ((uint16_t)d[i] << 8) >> sh;
    uint8_t *row = TV.screen + py * bw;
    if(bx >= 0 && bx < bw) fb_op(row + bx, v >> 8, c);
    if(bx + 1 >= 0 && bx + 1 < bw && (v & 0xFF)) fb_op(row + bx + 1, v & 0xFF, c);
  }
}

// ---- Clipped drawing -------------------------------------------------------
// Lines with an end off the screen, and circles, are drawn a pixel at a time
// with a bounds check on each, so nothing is written outside the framebuffer.
static void gfx_line(long x0, long y0, long x1, long y1, char c)
{
  long w = FB_W, h = FB_H;
  if(x0 >= 0 && x1 >= 0 && y0 >= 0 && y1 >= 0 && x0 < w && x1 < w && y0 < h && y1 < h) {
    fb_line(x0, y0, x1, y1, c);
    return;
  }
  if((x0 < 0 && x1 < 0) || (y0 < 0 && y1 < 0) || (x0 >= w && x1 >= w) || (y0 >= h && y1 >= h))
    return;
  long dx = labs(x1 - x0), dy = -labs(y1 - y0), err = dx + dy;
  int8_t sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
  while(1) {
    gfx_pixel(x0, y0, c);
    if(x0 == x1 && y0 == y1) return;
    long e2 = 2 * err;
    if(e2 >= dy) { err += dy; x0 += sx; }
    if(e2 <= dx) { err += dx; y0 += sy; }
  }
}

static void gfx_circle(int x0, int y0, int r, char c)
{
  if(r < 0) return;
  int f = 1 - r, x = 0, y = r;
  if(x0 - r >= 0 && y0 - r >= 0 && x0 + r < FB_W && y0 + r < FB_H) {   // all on the screen: no checks
    fb_px(x0, y0 + r, c); fb_px(x0, y0 - r, c);
    fb_px(x0 + r, y0, c); fb_px(x0 - r, y0, c);
    while(x < y) {
      if(f >= 0) { y--; f -= 2 * y; }
      x++;
      f += 2 * x + 1;
      fb_px(x0 + x, y0 + y, c); fb_px(x0 - x, y0 + y, c);
      fb_px(x0 + x, y0 - y, c); fb_px(x0 - x, y0 - y, c);
      fb_px(x0 + y, y0 + x, c); fb_px(x0 - y, y0 + x, c);
      fb_px(x0 + y, y0 - x, c); fb_px(x0 - y, y0 - x, c);
    }
    return;
  }
  gfx_pixel(x0, y0 + r, c); gfx_pixel(x0, y0 - r, c);
  gfx_pixel(x0 + r, y0, c); gfx_pixel(x0 - r, y0, c);
  while(x < y) {
    if(f >= 0) { y--; f -= 2 * y; }
    x++;
    f += 2 * x + 1;
    gfx_pixel(x0 + x, y0 + y, c); gfx_pixel(x0 - x, y0 + y, c);
    gfx_pixel(x0 + x, y0 - y, c); gfx_pixel(x0 - x, y0 - y, c);
    gfx_pixel(x0 + y, y0 + x, c); gfx_pixel(x0 - y, y0 + x, c);
    gfx_pixel(x0 + y, y0 - x, c); gfx_pixel(x0 - y, y0 - x, c);
  }
}
