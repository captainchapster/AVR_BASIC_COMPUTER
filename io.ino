// Keyboard and screen: the PS/2 keyboard, the key queue, and inchar()/outchar(),
// which read and write whichever stream is selected.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.

/***************************************************************************/
static void line_terminator(void)
{
  outchar(NL);
  outchar(CR);
}

/***********************************************************/

static void shadow_advance(uint8_t c) {
    uint8_t fw = FONT_W;
    uint8_t fh = FONT_H;
    uint8_t sw = TV.hres();   // pixel width
    uint8_t sh = TV.vres();   // pixel height
    switch(c) {
        case '\0': break;
        case '\n':
            g_cur_x = 0;
            g_cur_y = (g_cur_y + fh < sh) ? g_cur_y + fh : sh - fh;
            break;
        case '\r':
            g_cur_x = 0;
            break;
        case '\b':
            if(g_cur_x >= fw) g_cur_x -= fw;
            break;
        default:
            if(g_cur_x >= sw - fw) {
                g_cur_x = fw;   // wraps: char printed at 0, cursor advances to fw
                g_cur_y = (g_cur_y + fh < sh) ? g_cur_y + fh : sh - fh;
            } else {
                g_cur_x += fw;
            }
            break;
    }
}

// Translate raw PS/2 library keycodes to values the interpreter expects.
// Unrecognised control characters (e.g. Tab, PgUp/PgDn) are
// returned as 0 so callers can silently discard them.
static int kb_read() {
    int k = keyboard.read();
    if (k == PS2_LEFTARROW)  return KEY_LEFT;   // before backspace: they'd share a code
    if (k == PS2_RIGHTARROW) return KEY_RIGHT;
    if (k == 0x7F) k = 0x08;  // PS2 library sends DEL for backspace; interpreter wants CTRLH
    // Keep only: printable ASCII (0x20-0x7E), backspace (0x08), TAB (0x09), NL (0x0A), CR (0x0D),
    // ESC (0x1B), the arrows, and PgUp/PgDn (25/26), which programs can read with INKEY().
    if (k > 0 && k < 0x20 && k != 0x08 && k != TAB && k != 0x0A && k != 0x0D && k != 0x1B && k != KEY_UP
        && k != PS2_PAGEUP && k != PS2_PAGEDOWN)
        k = 0;
    return k;
}

// Bit-bang one byte from host to PS/2 keyboard.
// Must be called before keyboard.begin() hands the pins to the UART.
// PS/2 CLK = PB0 (XCK0), PS/2 DATA = PD0 (RXD0).
static bool ps2_host_send(uint8_t data) {
    uint8_t parity = 1;
    uint16_t t;
    for (uint8_t i = 0; i < 8; i++) if (data & (1 << i)) parity ^= 1;

    cli();

    // Pull CLK low >100 µs to inhibit the keyboard
    DDRB  |=  (1 << PB0); PORTB &= ~(1 << PB0);
    delayMicroseconds(150);

    // Pull DATA low (start bit)
    DDRD  |=  (1 << PD0); PORTD &= ~(1 << PD0);

    // Release CLK — keyboard now drives CLK; weak pull-up keeps line high at idle
    DDRB  &= ~(1 << PB0); PORTB |=  (1 << PB0);

    // Clock out 8 data bits then the parity bit on each falling CLK edge
    for (uint8_t i = 0; i < 9; i++) {
        for (t = 60000; t && !(PINB & (1 << PB0)); t--);  // wait CLK high
        if (!t) goto ps2_abort;
        for (t = 60000; t &&  (PINB & (1 << PB0)); t--);  // wait CLK falling edge
        if (!t) goto ps2_abort;
        uint8_t bit = (i < 8) ? ((data >> i) & 1) : parity;
        if (bit) PORTD |=  (1 << PD0);
        else     PORTD &= ~(1 << PD0);
    }

    // Release DATA for stop bit
    for (t = 60000; t && !(PINB & (1 << PB0)); t--); if (!t) goto ps2_abort;
    for (t = 60000; t &&  (PINB & (1 << PB0)); t--); if (!t) goto ps2_abort;
    DDRD  &= ~(1 << PD0); PORTD |= (1 << PD0);

    // Wait for keyboard ACK (DATA pulled low then released)
    for (t = 60000; t &&  (PIND & (1 << PD0)); t--); if (!t) goto ps2_abort;
    for (t = 60000; t && !(PIND & (1 << PD0)); t--);

    sei();
    return true;

ps2_abort:
    // No keyboard detected — restore pins to inputs with pull-ups and continue booting
    DDRB &= ~(1 << PB0); PORTB |= (1 << PB0);
    DDRD &= ~(1 << PD0); PORTD |= (1 << PD0);
    sei();
    return false;
}

/***********************************************************/
// Move every key from the keyboard into the queue, so ESC is never buried
// behind other keys. ESC empties the queue: the keys typed before it are dropped.
static void kq_drain(void)
{
  while (keyboard.available()) {
    int k = kb_read();
    if (k == KEY_ESC) { esc_pending = true; kq_count = 0; }
    else if (k != 0 && kq_count < KQ_SIZE) { kq[(kq_head + kq_count) % KQ_SIZE] = k; kq_count++; }
  }
}
// The next key from the queue, or -1.
static int kq_pop(void)
{
  if (!kq_count) return -1;
  int k = kq[kq_head];
  kq_head = (kq_head + 1) % KQ_SIZE;
  kq_count--;
  return k;
}
static unsigned char breakcheck(void)
{
  snd_check();
  kq_drain();
  if (esc_pending) { esc_pending = false; return 1; }
  return 0;
}
// Pause for ms milliseconds. Returns true if ESC was pressed.
static bool wait_ms(uint16_t ms)
{
  unsigned long t0 = millis();
  while (millis() - t0 < ms)
    if (breakcheck()) return true;
  return false;
}
/***********************************************************/
#ifdef ENABLE_TONES
// TVout times a tone in TV frames, counted at 60 a second and rounded down: a
// TONE under 17 ms got 0 frames and stopped at the next frame, anywhere from
// 0 to 20 ms later, so short clicks and ticks came out clipped or not at all,
// and long tones played a fifth too long on PAL's 50 frames a second.
// Here the end time is kept and snd_check() stops the tone at it, between
// statements and while waiting for keys. TVout's frame count, now for 50 a
// second and rounded up, stays as a backstop that never ends a tone early.
// The end time is kept in GPIOR1/GPIOR2, the chip's spare registers, so it takes no RAM.
static void snd_on(unsigned int freq, unsigned int ms)
{
  cli();
  remainingToneVsyncs = -1;    // "until stopped", so a frame can't stop the tone as it starts
  sei();
  TV.tone(freq, 0);
  // the time is read once the tone plays: TV.tone works out the timer settings
  // with long divisions, which take milliseconds while the screen is being drawn
  uint16_t end = (uint16_t)millis() + ms;
  cli();
  remainingToneVsyncs = (ms + 19) / 20;   // stops at the frame after that many more
  GPIOR1 = end & 0xFF;
  GPIOR2 = end >> 8;
  sei();
}
// Stop the tone if its time is up (TCCR2B is 0 when no tone plays).
static void snd_check(void)
{
  if(TCCR2B && (int16_t)((uint16_t)millis() - (GPIOR1 | (GPIOR2 << 8))) >= 0)
    TV.noTone();
}
#endif
/***********************************************************/
static int inchar()
{
  int v;

  switch(inStream) {
#ifdef ENABLE_FILEIO
  case kStreamFile:
    if(!fp.available()) {   // check first, or the last character is lost
      fp.close();
      goto inchar_loadfinish;
    }
    v = fp.read();
    if(v == NL) v = CR;
    return v;
#endif

#ifdef ENABLE_EEPROM
  case kStreamEEProm:
    if (eepos >= eepos_end) goto inchar_loadfinish;
    v = ee_read(eepos++);
    if (v == '\0' || v == 0xFF) goto inchar_loadfinish;  // 0xFF: never written
    return v;
#endif

  case kStreamMemory:
    v = pgm_read_byte(memPtr++);
    if(v == '\0')
      goto inchar_loadfinish;
    return v;

  case kStreamSerial:
  default:
    while(!kq_count && !esc_pending && !keyboard.available()) snd_check();
    if(esc_pending) { esc_pending = false; return KEY_ESC; }
    if(kq_count) return kq_pop();
    return kb_read();
  }

inchar_loadfinish:
  inStream = kStreamSerial;
  inhibitOutput = false;
  if(runAfterLoad && !load_overflow) {
    runAfterLoad = false;
    triggerRun = true;
  } else {
    uint16_t n = 0;
    unsigned char *p = program_start;
    while (p < program_end) { n++; p += p[sizeof(LINENUM)]; }
    runAfterLoad = false;
    g_load_line_count = (int16_t)n;
  }
  return NL;
}

/***********************************************************/
static void outchar(unsigned char c)
{
  if(inhibitOutput) return;

#ifdef ENABLE_FILEIO
  if(outStream == kStreamFile) {
    fp.write(c);
    return;
  }
#endif
#ifdef ENABLE_EEPROM
  if(outStream == kStreamEEProm) {
    ee_write(eepos, c); eepos++;
    return;
  }
#endif
  if (c == BELL) {   // no glyph for this one
#ifdef ENABLE_TONES
    snd_on(880, 60);
#endif
    return;
  }
  if (c >= 'a' && c <= 'z') c -= 32;
  if (GPIOR0 & COL_SCREEN) {   // SCREEN 1: the colour card draws it at its own cursor
    con_card_char(c);
    return;
  }

  // On the last row, do the scrolling here. TVout only scrolls correctly if the
  // screen height is a multiple of the font height; with font4x6 it would first
  // print a row that is partly past the end of the framebuffer.
  bool wraps = c != NL && c != CR && c != '\b' && c != 0 && g_cur_x >= TV.hres() - FONT_W;
  if ((c == NL || wraps) && g_cur_y + 2 * FONT_H > TV.vres()) {
    if (c == NL) {
      TV.set_cursor(0, TV.vres() - FONT_H);  // the position from which TVout scrolls
      TV.print('\n');
      g_cur_x = 0;
    } else {
      TV.shift(FONT_H, UP);
      TV.set_cursor(0, g_cur_y);
      TV.print((char)c);
      g_cur_x = FONT_W;
    }
    TV.set_cursor(g_cur_x, g_cur_y);
    return;
  }
  TV.print((char)c);
  shadow_advance(c);
}

// Print a PROGMEM string to TVout, converting lowercase to uppercase.
// Used for menus and help pages that call TV.print/TV.printPGM directly.
static void tv_print_pgm_upper(const char *p) {
    char c;
    while ((c = pgm_read_byte(p++))) {
        if (c >= 'a' && c <= 'z') c -= 32;
        TV.print(c);
    }
}
