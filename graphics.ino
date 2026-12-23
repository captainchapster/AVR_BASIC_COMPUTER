// Drawing that is clipped to the screen, for PSET, LINE and CIRCLE.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.

// ---- Clipped drawing -------------------------------------------------------
// TVout takes 8-bit coordinates and draws circles (and lines at y=224) without
// bounds checks, which would write outside the framebuffer. Shapes that are
// fully on screen go straight to TVout; anything else is clipped here.
static void gfx_pixel(long x, long y, char c)
{
  if(x >= 0 && y >= 0 && x < TV.hres() && y < TV.vres())
    TV.set_pixel((uint8_t)x, (uint8_t)y, c);
}

static void gfx_line(long x0, long y0, long x1, long y1, char c)
{
  long w = TV.hres(), h = TV.vres();
  if(x0 >= 0 && x1 >= 0 && y0 >= 0 && y1 >= 0 && x0 < w && x1 < w && y0 < h && y1 < h) {
    TV.draw_line(x0, y0, x1, y1, c);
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

static void gfx_circle(long x0, long y0, long r, char c)
{
  if(r < 0) return;
  if(x0 - r >= 0 && y0 - r >= 0 && x0 + r < TV.hres() && y0 + r < TV.vres()) {
    TV.draw_circle(x0, y0, r, c);
    return;
  }
  long f = 1 - r, x = 0, y = r;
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
